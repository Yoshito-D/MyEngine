#include "GameEngine/pch.h"
#include "GameEngine/Assets/Font/MsdfFont.h"
#include "GameEngine/Graphics/Device/GraphicsDevice.h"
#include "GameEngine/Graphics/Device/ResourceHelper.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <cmath>

namespace GameEngine {
namespace {
uint64_t BuildGlyphCacheKey(uint32_t pixelSize, uint32_t codePoint) {
   // サイズとUnicodeを1整数へ詰め、追加のキー構造体なしで高速にキャッシュ検索する。
   return (static_cast<uint64_t>(pixelSize) << 32u) | codePoint;
}

uint64_t BuildKerningKey(uint32_t leftGlyph, uint32_t rightGlyph) {
   // 左右の順序を上位・下位へ保持し、向きの異なるペアを同じキーにしない。
   return (static_cast<uint64_t>(leftGlyph) << 32u) | rightGlyph;
}

bool ReadBounds(const nlohmann::json& value, float& left, float& bottom, float& right, float& top) {
   if (!value.is_object() || !value.contains("left") || !value.at("left").is_number() || !value.contains("bottom") ||
       !value.at("bottom").is_number() || !value.contains("right") || !value.at("right").is_number() ||
       !value.contains("top") || !value.at("top").is_number()) {
      return false;
   }

   left = value.at("left").get<float>();
   bottom = value.at("bottom").get<float>();
   right = value.at("right").get<float>();
   top = value.at("top").get<float>();
   return true;
}
}

bool MsdfFont::Load(GraphicsDevice* device, const std::filesystem::path& jsonPath) try {
   if (!device || !device->GetDevice() || !device->GetCommandList() || !std::filesystem::is_regular_file(jsonPath)) {
      Logger::Error("[MsdfFont] Invalid load request: " + jsonPath.generic_string());
      return false;
   }

   std::ifstream stream(jsonPath);

   if (!stream) {
      Logger::Error("[MsdfFont] Failed to open JSON: " + jsonPath.generic_string());
      return false;
   }

   nlohmann::json root;
   stream >> root;

   if (!root.contains("atlas") || !root.at("atlas").is_object() || !root.contains("metrics") ||
       !root.at("metrics").is_object() || !root.contains("glyphs") || !root.at("glyphs").is_array()) {
      Logger::Error("[MsdfFont] Required atlas, metrics, or glyphs section is missing.");
      return false;
   }

   const auto& atlas = root.at("atlas");
   const std::string atlasTypeName = atlas.value("type", "");

   if (atlasTypeName != "msdf" && atlasTypeName != "mtsdf") {
      Logger::Error("[MsdfFont] Unsupported atlas type: " + atlasTypeName);
      return false;
   }

   const auto& width = atlas.at("width");
   const auto& height = atlas.at("height");

   if (!width.is_number_unsigned() || !height.is_number_unsigned() || width.get<uint64_t>() == 0 ||
       height.get<uint64_t>() == 0 || width.get<uint64_t>() > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
       height.get<uint64_t>() > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION) {
      Logger::Error("[MsdfFont] Invalid atlas dimensions: " + jsonPath.generic_string());
      return false;
   }

   const auto atlasWidth = width.get<uint32_t>();
   const auto atlasHeight = height.get<uint32_t>();
   // JSON本来の数値型で読み取り、真偽値が0または1へ暗黙に変換されることを防ぐ。
   const auto distanceRange = static_cast<float>(atlas.at("distanceRange").get<double>());
   const auto& metrics = root.at("metrics");
   const auto lineHeight = static_cast<float>(metrics.at("lineHeight").get<double>());
   const auto ascender = static_cast<float>(metrics.at("ascender").get<double>());
   const auto descender = static_cast<float>(metrics.at("descender").get<double>());
   const auto yOrigin = atlas.value("yOrigin", "bottom");

   if (!std::isfinite(lineHeight) || lineHeight <= 0.0f || !std::isfinite(ascender) || !std::isfinite(descender) ||
       ascender < descender || (yOrigin != "bottom" && yOrigin != "top")) {
      Logger::Error("[MsdfFont] Invalid line metrics or yOrigin: " + jsonPath.generic_string());
      return false;
   }

   if (!std::isfinite(distanceRange) || distanceRange <= 0.0f) {
      Logger::Error("[MsdfFont] Invalid distanceRange: " + jsonPath.generic_string());
      return false;
   }

   // GPU生成まで成功する前はローカル領域へ組み立て、途中失敗で半端なフォント状態を公開しない。
   std::unordered_map<uint32_t, SourceGlyph> sourceGlyphs;

   for (const auto& glyphData : root.at("glyphs")) {
      // 壊れた1グリフは読み飛ばし、残りの有効な文字までロード不能にしない。
      if (!glyphData.is_object() || !glyphData.contains("unicode") || !glyphData.at("unicode").is_number_unsigned()) {
         continue;
      }

      SourceGlyph glyph{};
      glyph.codePoint = glyphData.at("unicode").get<uint32_t>();
      glyph.advance = glyphData.value("advance", 0.0f);

      // 空白文字などは画像境界なしでもadvanceを保持し、レイアウト幅へ反映する。
      if (glyphData.contains("planeBounds") && glyphData.contains("atlasBounds")) {
         glyph.hasImage = ReadBounds(glyphData.at("planeBounds"), glyph.planeLeft, glyph.planeBottom, glyph.planeRight,
                             glyph.planeTop) &&
                          ReadBounds(glyphData.at("atlasBounds"), glyph.atlasLeft, glyph.atlasBottom, glyph.atlasRight,
                             glyph.atlasTop);
      }

      sourceGlyphs[glyph.codePoint] = glyph;
   }

   if (sourceGlyphs.empty()) {
      Logger::Error("[MsdfFont] No Unicode glyphs were found.");
      return false;
   }

   std::unordered_map<uint64_t, float> kerningPairs;

   if (root.contains("kerning") && root.at("kerning").is_array()) {
      // カーニングは任意節として扱い、未出力のアトラスでも等幅配置を継続できるようにする。
      for (const auto& kerningData : root.at("kerning")) {
         if (!kerningData.is_object() || !kerningData.contains("unicode1") ||
             !kerningData.at("unicode1").is_number_unsigned() || !kerningData.contains("unicode2") ||
             !kerningData.at("unicode2").is_number_unsigned() || !kerningData.contains("advance") ||
             !kerningData.at("advance").is_number()) {
            continue;
         }

         kerningPairs[BuildKerningKey(kerningData.at("unicode1").get<uint32_t>(),
            kerningData.at("unicode2").get<uint32_t>())] = kerningData.at("advance").get<float>();
      }
   }

   std::filesystem::path imagePath = jsonPath;
   imagePath.replace_extension(".png");
   DirectX::ScratchImage image;
   const DirectX::WIC_FLAGS wicFlags = static_cast<DirectX::WIC_FLAGS>(
      DirectX::WIC_FLAGS_FORCE_RGB | DirectX::WIC_FLAGS_IGNORE_SRGB | DirectX::WIC_FLAGS_FORCE_LINEAR);

   // 距離値を色としてガンマ補正すると輪郭位置がずれるため、アトラスは必ず線形値で読み込む。
   HRESULT result = DirectX::LoadFromWICFile(imagePath.wstring().c_str(), wicFlags, nullptr, image);

   if (FAILED(result)) {
      Logger::Error("[MsdfFont] Failed to load atlas PNG: " + imagePath.generic_string());
      return false;
   }

   if (image.GetMetadata().format != DXGI_FORMAT_R8G8B8A8_UNORM) {
      // シェーダーが想定する4チャンネル線形形式へ統一し、入力画像形式の差を描画側へ持ち込まない。
      DirectX::ScratchImage convertedImage;
      result = DirectX::Convert(image.GetImages(), image.GetImageCount(), image.GetMetadata(),
         DXGI_FORMAT_R8G8B8A8_UNORM, DirectX::TEX_FILTER_DEFAULT, DirectX::TEX_THRESHOLD_DEFAULT, convertedImage);

      if (FAILED(result)) {
         Logger::Error("[MsdfFont] Failed to convert atlas PNG to linear RGBA8.");
         return false;
      }

      image = std::move(convertedImage);
   }

   const auto& metadata = image.GetMetadata();

   if (metadata.width != atlasWidth || metadata.height != atlasHeight) {
      // JSONのピクセル座標と画像寸法が食い違う場合、誤ったUVで別グリフを読むためロードを中止する。
      Logger::Error("[MsdfFont] JSON and PNG atlas dimensions do not match.");
      return false;
   }

   // 空き不足やアップロード準備の失敗ではコマンドを残さず、予約したSRVも自動で返却する。
   auto descriptor = device->AllocateSrvDescriptor();
   auto atlasTexture = ResourceHelper::CreateTextureResource(device->GetDevice(), metadata);
   const UINT descriptorIndex = descriptor->GetIndex();
   const CD3DX12_CPU_DESCRIPTOR_HANDLE srvCpu(device->GetSrvHeap()->GetCPUDescriptorHandleForHeapStart(),
      descriptorIndex, device->GetCbvSrvUavDescriptorSize());
   const CD3DX12_GPU_DESCRIPTOR_HANDLE srvGpu(device->GetSrvHeap()->GetGPUDescriptorHandleForHeapStart(),
      descriptorIndex, device->GetCbvSrvUavDescriptorSize());
   D3D12_SHADER_RESOURCE_VIEW_DESC srvDescription{};
   srvDescription.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
   srvDescription.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
   srvDescription.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
   srvDescription.Texture2D.MipLevels = 1;
   device->GetDevice()->CreateShaderResourceView(atlasTexture.Get(), &srvDescription, srvCpu);
   device->RecordTextureUpload(atlasTexture.Get(), image);

   // ここまで成功してからメンバーへ一括反映し、利用側には完全なフォントだけを見せる。
   scaledGlyphs_.clear();
   atlasTexture_ = std::move(atlasTexture);
   atlasDescriptor_ = std::move(descriptor);
   atlasSrv_ = srvGpu;
   atlasWidth_ = atlasWidth;
   atlasHeight_ = atlasHeight;
   distanceRange_ = distanceRange;
   lineHeight_ = lineHeight;
   ascender_ = ascender;
   descender_ = descender;
   bottomOrigin_ = yOrigin == "bottom";
   atlasType_ = atlasTypeName == "mtsdf" ? TextAtlasType::Mtsdf : TextAtlasType::Msdf;
   sourceGlyphs_ = std::move(sourceGlyphs);
   kerningPairs_ = std::move(kerningPairs);
   Logger::Info("[MsdfFont] Loaded atlas: " + jsonPath.generic_string());
   return true;
} catch (const nlohmann::json::exception& error) {
   Logger::Error("[MsdfFont] Invalid font JSON " + jsonPath.generic_string() + ": " + error.what());
   return false;
} catch (const std::overflow_error& error) {
   Logger::Error("[MsdfFont] Could not allocate atlas SRV for " + jsonPath.generic_string() + ": " + error.what());
   return false;
}

const GlyphInfo* MsdfFont::GetGlyph(uint32_t pixelSize, char32_t codePoint) {
   if (pixelSize == 0 || atlasSrv_.ptr == 0) {
      return nullptr;
   }

   const SourceGlyph* source = FindSourceGlyph(codePoint);

   // 未収録文字は置換文字、次にASCIIの疑問符へフォールバックして文字列全体の描画を継続する。
   if (!source) {
      source = FindSourceGlyph(0xFFFD);
   }

   if (!source) {
      source = FindSourceGlyph(U'?');
   }

   if (!source) {
      return nullptr;
   }

   const uint64_t cacheKey = BuildGlyphCacheKey(pixelSize, source->codePoint);

   // 元データはem単位なので、同じサイズの繰り返しレイアウトでは拡大済み値を再利用する。
   if (const auto iterator = scaledGlyphs_.find(cacheKey); iterator != scaledGlyphs_.end()) {
      return &iterator->second;
   }

   const float scale = static_cast<float>(pixelSize);
   GlyphInfo glyph{};

   // msdf-atlas-genのplaneBoundsはem単位なので、要求ピクセルサイズを倍率として実寸へ変換する。
   glyph.advance = source->advance * scale;
   glyph.glyphIndex = source->codePoint;
   glyph.atlasSrv = atlasSrv_;
   glyph.atlasSize = {static_cast<float>(atlasWidth_), static_cast<float>(atlasHeight_)};
   glyph.distanceRange = distanceRange_;
   glyph.atlasType = atlasType_;

   if (source->hasImage) {
      glyph.bitmapSize = {
         (source->planeRight - source->planeLeft) * scale, (source->planeTop - source->planeBottom) * scale};
      glyph.bearing = {source->planeLeft * scale, source->planeTop * scale};
      glyph.uvMin.x = source->atlasLeft / static_cast<float>(atlasWidth_);
      glyph.uvMax.x = source->atlasRight / static_cast<float>(atlasWidth_);

      // msdf-atlas-genのyOrigin設定をDirectXの上原点UVへ揃える。
      if (bottomOrigin_) {
         glyph.uvMin.y = (static_cast<float>(atlasHeight_) - source->atlasTop) / static_cast<float>(atlasHeight_);
         glyph.uvMax.y = (static_cast<float>(atlasHeight_) - source->atlasBottom) / static_cast<float>(atlasHeight_);
      } else {
         glyph.uvMin.y = source->atlasTop / static_cast<float>(atlasHeight_);
         glyph.uvMax.y = source->atlasBottom / static_cast<float>(atlasHeight_);
      }
   }

   const auto [iterator, inserted] = scaledGlyphs_.emplace(cacheKey, glyph);
   (void)inserted;
   return &iterator->second;
}

FontMetrics MsdfFont::GetMetrics(uint32_t pixelSize) const {
   const float scale = static_cast<float>(pixelSize);
   return {ascender_ * scale, descender_ * scale, lineHeight_ * scale};
}

float MsdfFont::GetKerning(uint32_t leftGlyph, uint32_t rightGlyph, uint32_t pixelSize) const {
   if (leftGlyph == 0 || rightGlyph == 0 || pixelSize == 0) {
      return 0.0f;
   }

   const auto iterator = kerningPairs_.find(BuildKerningKey(leftGlyph, rightGlyph));
   return iterator != kerningPairs_.end() ? iterator->second * static_cast<float>(pixelSize) : 0.0f;
}

const MsdfFont::SourceGlyph* MsdfFont::FindSourceGlyph(char32_t codePoint) const {
   const auto iterator = sourceGlyphs_.find(static_cast<uint32_t>(codePoint));
   return iterator != sourceGlyphs_.end() ? &iterator->second : nullptr;
}

} // namespace GameEngine
