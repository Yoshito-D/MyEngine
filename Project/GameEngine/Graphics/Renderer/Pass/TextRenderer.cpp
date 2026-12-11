#include "GameEngine/pch.h"
#include "GameEngine/Graphics/Renderer/Pass/TextRenderer.h"
#include "GameEngine/Assets/Font/FontManager.h"
#include "GameEngine/Graphics/Device/GraphicsDevice.h"
#include "GameEngine/Graphics/Device/ResourceHelper.h"
#include "GameEngine/Graphics/Pipeline/PipelineManager.h"
#include <limits>
#include <unordered_map>
#include <utility>

namespace GameEngine {
namespace {
constexpr size_t kInitialVertexCapacity = 1024;
constexpr size_t kInitialIndexCapacity = 1536;
constexpr size_t kInitialKeycapMaskCapacity = 64;
constexpr float kKeycapBorderEm = 0.08f;
constexpr float kMinimumKeycapBorderPixels = 1.0f;

size_t GrowCapacity(size_t required, size_t minimum) {
   size_t capacity = minimum;

   // 2倍成長により文字数が徐々に増えるUIでGPUバッファの再生成回数を抑える。
   while (capacity < required) {
      capacity *= 2u;
   }

   return capacity;
}
}

bool TextRenderer::Initialize(
   GraphicsDevice* device, const PipelineManager* pipelineManager, FontManager* fontManager) {
   if (!device || !pipelineManager || !fontManager) {
      Logger::Error("[TextRenderer] Invalid initialization arguments.");
      return false;
   }

   device_ = device;
   pipelineManager_ = pipelineManager;
   fontManager_ = fontManager;
   viewportBuffer_ =
      ResourceHelper::CreateBufferResource(device_->GetDevice(), D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);
   return viewportBuffer_ != nullptr;
}

void TextRenderer::BeginFrame() {
   vertices_.clear();
   indices_.clear();
   keycapMask_.clear();
}

std::vector<TextDrawData> TextRenderer::QueueText(const TextLayoutResult& layout, const TextStyle& style,
   const Transform& transform, size_t visibleGlyphCount, uint32_t layoutWidth, uint32_t layoutHeight,
   float viewportWidth, float viewportHeight, const Matrix4x4* matrix, std::span<const float> keycapInversion) {
   std::vector<TextDrawData> drawDataList;

   if (layout.glyphs.empty() || layoutWidth == 0 || layoutHeight == 0 || viewportWidth <= 0.0f ||
       viewportHeight <= 0.0f) {
      return drawDataList;
   }

   viewportWidth_ = viewportWidth;
   viewportHeight_ = viewportHeight;

   Vector2 anchorPosition = CalculateAnchorPosition(style.screenAnchor, layoutWidth, layoutHeight);

   // 異なるアスペクト比では基準UI領域を中央に置き、サイズと縦横比を維持する。
   anchorPosition.x += (viewportWidth - static_cast<float>(layoutWidth)) * 0.5f;
   anchorPosition.y += (viewportHeight - static_cast<float>(layoutHeight)) * 0.5f;

   // アンカーは画面上の基準点、pivotはレイアウト矩形内の基準点として別々に扱う。
   // Transformの平行移動はアンカーからのオフセットになる。
   const Vector2 pivotOffset = {layout.size.x * style.pivot.x, layout.size.y * style.pivot.y};
   const Vector2 origin = {anchorPosition.x + transform.translation.x, anchorPosition.y + transform.translation.y};

   const auto place = [&](Vector2 point) {
      if (!matrix) {
         return TransformPoint(point, transform, origin);
      }
      const auto& m = matrix->m;
      return Vector2{point.x * m[0][0] + point.y * m[1][0] + m[3][0], point.x * m[0][1] + point.y * m[1][1] + m[3][1]};
   };
   std::vector<PageGeometry> pageGeometry;
   std::unordered_map<UINT64, size_t> pageLookup;
   const size_t glyphLimit = std::min(visibleGlyphCount, layout.glyphs.size());

   const auto appendQuad = [&](PageGeometry& geometry, Vector2 position, Vector2 size, Vector2 uvMin, Vector2 uvMax,
                              Vector4 atlasParameters, std::array<std::uint32_t, 2> maskRange = {}) {
      // レイアウト原点からpivotを引いてから画面アンカー基準のTransformを適用する。
      const Vector2 topLeft = position - pivotOffset;
      const Vector2 topRight{topLeft.x + size.x, topLeft.y};
      const Vector2 bottomLeft{topLeft.x, topLeft.y + size.y};
      const Vector2 bottomRight = topLeft + size;
      const auto firstVertex = static_cast<uint32_t>(geometry.vertices.size());
      geometry.vertices.push_back({place(topLeft), uvMin, style.color, atlasParameters, maskRange});
      geometry.vertices.push_back({place(topRight), {uvMax.x, uvMin.y}, style.color, atlasParameters, maskRange});
      geometry.vertices.push_back({place(bottomLeft), {uvMin.x, uvMax.y}, style.color, atlasParameters, maskRange});
      geometry.vertices.push_back({place(bottomRight), uvMax, style.color, atlasParameters, maskRange});
      geometry.indices.insert(geometry.indices.end(),
         {firstVertex + 0u, firstVertex + 1u, firstVertex + 2u, firstVertex + 1u, firstVertex + 3u, firstVertex + 2u});
   };

   const auto inversionAt = [keycapInversion](size_t index) {
      return index < keycapInversion.size() ? keycapInversion[index] : 0.0f;
   };

   if (!layout.keycaps.empty() && layout.keycaps.front().firstGlyph < glyphLimit) {
      // キー枠の抜き文字は、本文と同じフォントアトラスから文字の形を取得する。
      pageGeometry.push_back({layout.glyphs[layout.keycaps.front().firstGlyph].glyph.atlasSrv});
      const float border = std::max(static_cast<float>(style.fontSize) * kKeycapBorderEm, kMinimumKeycapBorderPixels);

      for (size_t index = 0; index < layout.keycaps.size(); ++index) {
         const auto& keycap = layout.keycaps[index];
         if (keycap.firstGlyph >= glyphLimit) {
            break;
         }

         const float inversion = inversionAt(index);
         const auto maskBegin = static_cast<std::uint32_t>(keycapMask_.size());

         if (inversion > 0.0f) {
            const size_t labelEnd = std::min(keycap.glyphEnd, glyphLimit);

            for (size_t glyphIndex = keycap.firstGlyph; glyphIndex < labelEnd; ++glyphIndex) {
               const auto& placement = layout.glyphs[glyphIndex];
               const auto& glyph = placement.glyph;

               if (glyph.bitmapSize.x <= 0.0f || glyph.bitmapSize.y <= 0.0f) {
                  continue;
               }

               keycapMask_.push_back({placement.position - keycap.position,
                  {1.0f / glyph.bitmapSize.x, 1.0f / glyph.bitmapSize.y}, glyph.uvMin, glyph.uvMax - glyph.uvMin,
                  {glyph.atlasSize.x, glyph.atlasSize.y, glyph.distanceRange, static_cast<float>(glyph.atlasType)}});
            }
         }

         const auto maskEnd = static_cast<std::uint32_t>(keycapMask_.size());
         appendQuad(pageGeometry.front(), keycap.position, keycap.size, {}, {1.0f, 1.0f},
            {keycap.size.x, keycap.size.y, border, static_cast<float>(keycap.type) + inversion},
            {maskBegin, maskEnd});
      }
   }

   size_t keycapIndex = 0;

   // アトラスごとにジオメトリをまとめ、1描画中に同じSRVだけを参照できるようにする。
   for (size_t placementIndex = 0; placementIndex < glyphLimit; ++placementIndex) {
      const GlyphPlacement& placement = layout.glyphs[placementIndex];
      const GlyphInfo& glyph = placement.glyph;

      if (glyph.bitmapSize.x <= 0.0f || glyph.bitmapSize.y <= 0.0f || glyph.atlasSrv.ptr == 0) {
         continue;
      }

      while (keycapIndex < layout.keycaps.size() && layout.keycaps[keycapIndex].glyphEnd <= placementIndex) {
         ++keycapIndex;
      }

      // 反転中の文字は枠と一緒に一度だけ描き、下地を透かす輪郭を枠の塗りから作る。
      if (keycapIndex < layout.keycaps.size() && layout.keycaps[keycapIndex].firstGlyph <= placementIndex &&
          inversionAt(keycapIndex) > 0.0f) {
         continue;
      }

      size_t geometryIndex = 0;
      const auto lookup = pageLookup.find(glyph.atlasSrv.ptr);

      if (lookup == pageLookup.end()) {
         geometryIndex = pageGeometry.size();
         pageLookup[glyph.atlasSrv.ptr] = geometryIndex;
         pageGeometry.push_back({glyph.atlasSrv,
            {glyph.atlasSize.x, glyph.atlasSize.y, glyph.distanceRange, static_cast<float>(glyph.atlasType)}});
      } else {
         geometryIndex = lookup->second;
      }

      PageGeometry& geometry = pageGeometry[geometryIndex];

      // 1グリフを4頂点・2三角形へ展開する。位置だけCPUでSRT変換し、
      // atlasParametersはMSDF/ビットマップ種別をシェーダーで判別するため全頂点へ複製する。
      appendQuad(geometry, placement.position, glyph.bitmapSize, glyph.uvMin, glyph.uvMax, geometry.atlasParameters);
   }

   for (PageGeometry& geometry : pageGeometry) {
      if (geometry.indices.empty()) {
         continue;
      }

      const uint32_t globalBaseVertex = static_cast<uint32_t>(vertices_.size());
      const uint32_t startIndex = static_cast<uint32_t>(indices_.size());

      // ページ別のローカルインデックスをフレーム共通バッファの頂点位置へ付け替える。
      vertices_.insert(vertices_.end(), geometry.vertices.begin(), geometry.vertices.end());

      for (uint32_t localIndex : geometry.indices) {
         indices_.push_back(globalBaseVertex + localIndex);
      }

      TextDrawData drawData{};
      drawData.atlasSrv = geometry.atlasSrv;
      drawData.indexCount = static_cast<uint32_t>(geometry.indices.size());
      drawData.startIndex = startIndex;
      drawData.baseVertex = 0;
      drawData.sortingOrder = style.sortingOrder;
      drawDataList.push_back(drawData);
   }

   return drawDataList;
}

TextDrawData TextRenderer::QueueQuad(Vector2 size, const Matrix4x4& matrix, Vector2 uvMin, Vector2 uvMax, Vector4 color,
   D3D12_GPU_DESCRIPTOR_HANDLE texture, Vector2 viewportSize, const Matrix4x4& uvTransform, QuadFill fill) {
   viewportWidth_ = viewportSize.x;
   viewportHeight_ = viewportSize.y;
   TextDrawData data{};
   data.atlasSrv = texture;
   data.startIndex = static_cast<uint32_t>(indices_.size());
   data.indexCount = 6;
   const auto base = static_cast<uint32_t>(vertices_.size());
   const std::array<Vector2, 4> positions{{{0.0f, 0.0f}, {size.x, 0.0f}, {0.0f, size.y}, size}};
   const std::array<Vector2, 4> coordinates{{uvMin, {uvMax.x, uvMin.y}, {uvMin.x, uvMax.y}, uvMax}};
   const auto& m = matrix.m;
   const auto& uv = uvTransform.m;
   for (size_t i = 0; i < positions.size(); ++i) {
      const auto point = positions[i];
      const Vector2 position{
         point.x * m[0][0] + point.y * m[1][0] + m[3][0], point.x * m[0][1] + point.y * m[1][1] + m[3][1]};
      const auto coordinate = coordinates[i];
      const Vector2 texCoord{coordinate.x * uv[0][0] + coordinate.y * uv[1][0] + uv[3][0],
         coordinate.x * uv[0][1] + coordinate.y * uv[1][1] + uv[3][1]};
      vertices_.push_back({position, texCoord, color, {1.0f, 1.0f, 0.0f, static_cast<float>(fill)}});
   }
   indices_.insert(indices_.end(), {base, base + 1, base + 2, base + 1, base + 3, base + 2});
   return data;
}

bool TextRenderer::UploadBuffers() {
   if (vertices_.empty() || indices_.empty()) {
      return true;
   }

   if (!EnsureBufferCapacity(vertices_.size(), indices_.size()) || !UploadKeycapMask()) {
      return false;
   }

   // 全テキストを一つの頂点・インデックスバッファへ連続配置し、描画ごとは
   // startIndexとatlas SRVの変更だけで済ませる。
   void* mappedVertices = nullptr;

   if (FAILED(vertexBuffer_->Map(0, nullptr, &mappedVertices)) || !mappedVertices) {
      Logger::Error("[TextRenderer] Failed to map the vertex buffer.");
      return false;
   }

   std::memcpy(mappedVertices, vertices_.data(), vertices_.size() * sizeof(TextVertex));
   vertexBuffer_->Unmap(0, nullptr);

   void* mappedIndices = nullptr;

   if (FAILED(indexBuffer_->Map(0, nullptr, &mappedIndices)) || !mappedIndices) {
      Logger::Error("[TextRenderer] Failed to map the index buffer.");
      return false;
   }

   std::memcpy(mappedIndices, indices_.data(), indices_.size() * sizeof(uint32_t));
   indexBuffer_->Unmap(0, nullptr);

   ViewportData* viewportData = nullptr;

   if (FAILED(viewportBuffer_->Map(0, nullptr, reinterpret_cast<void**>(&viewportData))) || !viewportData) {
      Logger::Error("[TextRenderer] Failed to map the viewport buffer.");
      return false;
   }

   viewportData->size = {viewportWidth_, viewportHeight_};

   // シェーダー側でピクセル座標をクリップ空間へ変換するため両方を渡す。
   viewportData->inverseSize = {1.0f / viewportData->size.x, 1.0f / viewportData->size.y};
   viewportBuffer_->Unmap(0, nullptr);
   return true;
}

bool TextRenderer::UploadKeycapMask() {
   if (!keycapMaskBuffer_ || keycapMask_.size() > keycapMaskCapacity_) {
      const size_t capacity = GrowCapacity(keycapMask_.size(), kInitialKeycapMaskCapacity);
      auto buffer = ResourceHelper::CreateBufferResource(device_->GetDevice(), capacity * sizeof(KeycapMaskGlyph));

      if (!buffer) {
         Logger::Error("[TextRenderer] Failed to allocate the keycap mask buffer.");
         return false;
      }

      keycapMaskCapacity_ = capacity;
      keycapMaskBuffer_ = std::move(buffer);
   }

   if (keycapMask_.empty()) {
      return true;
   }

   void* mapped = nullptr;

   if (FAILED(keycapMaskBuffer_->Map(0, nullptr, &mapped)) || !mapped) {
      Logger::Error("[TextRenderer] Failed to map the keycap mask buffer.");
      return false;
   }

   std::memcpy(mapped, keycapMask_.data(), keycapMask_.size() * sizeof(KeycapMaskGlyph));
   keycapMaskBuffer_->Unmap(0, nullptr);
   return true;
}

void TextRenderer::DrawUIText(
   const TextDrawData& textData, const std::function<void(const std::string&, BlendMode)>& setPipelineFunc) {
   if (!device_ || !pipelineManager_ || !setPipelineFunc || textData.indexCount == 0 || textData.atlasSrv.ptr == 0) {
      return;
   }

   setPipelineFunc("Text", textData.blendMode);
   const auto viewportSlot = pipelineManager_->ResolvePipelineRootParameter("Text", "viewport");
   const auto atlasSlot = pipelineManager_->ResolvePipelineRootParameter("Text", "fontatlas");
   const auto keycapMaskSlot = pipelineManager_->ResolvePipelineRootParameter("Text", "keycapmask");

   if (!viewportSlot || !atlasSlot || !keycapMaskSlot) {
      Logger::Error("[TextRenderer] Failed to resolve Text root slots.");
      return;
   }

   ID3D12GraphicsCommandList* commandList = device_->GetCommandList();
   commandList->SetGraphicsRootConstantBufferView(viewportSlot.value(), viewportBuffer_->GetGPUVirtualAddress());
   commandList->SetGraphicsRootDescriptorTable(atlasSlot.value(), textData.atlasSrv);
   commandList->SetGraphicsRootShaderResourceView(*keycapMaskSlot, keycapMaskBuffer_->GetGPUVirtualAddress());
   commandList->IASetVertexBuffers(0, 1, &vertexBufferView_);
   commandList->IASetIndexBuffer(&indexBufferView_);
   commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
   commandList->DrawIndexedInstanced(textData.indexCount, 1, textData.startIndex, textData.baseVertex, 0);
}

void TextRenderer::Finalize() {
   viewportBuffer_.Reset();
   keycapMaskBuffer_.Reset();
   indexBuffer_.Reset();
   vertexBuffer_.Reset();
   vertices_.clear();
   indices_.clear();
   keycapMask_.clear();
   keycapMaskCapacity_ = 0;
   vertexCapacity_ = 0;
   indexCapacity_ = 0;
   fontManager_ = nullptr;
   pipelineManager_ = nullptr;
   device_ = nullptr;
}

bool TextRenderer::EnsureBufferCapacity(size_t vertexCount, size_t indexCount) {
   if (!device_ || !device_->GetDevice()) {
      return false;
   }

   if (vertexCount > vertexCapacity_) {
      // 容量超過時だけバッファを作り直し、通常フレームでは既存UPLOAD領域を再利用する。
      vertexCapacity_ = GrowCapacity(vertexCount, kInitialVertexCapacity);
      vertexBuffer_ = ResourceHelper::CreateBufferResource(device_->GetDevice(), vertexCapacity_ * sizeof(TextVertex));

      if (!vertexBuffer_) {
         return false;
      }

      vertexBufferView_.BufferLocation = vertexBuffer_->GetGPUVirtualAddress();
      vertexBufferView_.SizeInBytes = static_cast<UINT>(vertexCapacity_ * sizeof(TextVertex));
      vertexBufferView_.StrideInBytes = sizeof(TextVertex);
   }

   if (indexCount > indexCapacity_) {
      indexCapacity_ = GrowCapacity(indexCount, kInitialIndexCapacity);
      indexBuffer_ = ResourceHelper::CreateBufferResource(device_->GetDevice(), indexCapacity_ * sizeof(uint32_t));

      if (!indexBuffer_) {
         return false;
      }

      indexBufferView_.BufferLocation = indexBuffer_->GetGPUVirtualAddress();
      indexBufferView_.SizeInBytes = static_cast<UINT>(indexCapacity_ * sizeof(uint32_t));
      indexBufferView_.Format = DXGI_FORMAT_R32_UINT;
   }

   return true;
}

Vector2 TextRenderer::CalculateAnchorPosition(UIAnchor anchor, uint32_t screenWidth, uint32_t screenHeight) {
   const float width = static_cast<float>(screenWidth);
   const float height = static_cast<float>(screenHeight);

   switch (anchor) {
      case UIAnchor::TopCenter:
         return {width * 0.5f, 0.0f};
      case UIAnchor::TopRight:
         return {width, 0.0f};
      case UIAnchor::MiddleLeft:
         return {0.0f, height * 0.5f};
      case UIAnchor::MiddleCenter:
         return {width * 0.5f, height * 0.5f};
      case UIAnchor::MiddleRight:
         return {width, height * 0.5f};
      case UIAnchor::BottomLeft:
         return {0.0f, height};
      case UIAnchor::BottomCenter:
         return {width * 0.5f, height};
      case UIAnchor::BottomRight:
         return {width, height};
      case UIAnchor::TopLeft:
      default:
         return {0.0f, 0.0f};
   }
}

Vector2 TextRenderer::TransformPoint(const Vector2& point, const Transform& transform, const Vector2& origin) {
   // pivot補正済みの局所点を拡縮・Z回転してから、画面アンカーを含む原点へ平行移動する。
   // UI座標系のY方向はレイアウト結果のまま維持する。
   const float scaledX = point.x * transform.scale.x;
   const float scaledY = point.y * transform.scale.y;
   const float rotation = transform.GetActiveEuler().z;
   const float cosine = std::cos(rotation);
   const float sine = std::sin(rotation);
   return {origin.x + scaledX * cosine - scaledY * sine, origin.y + scaledX * sine + scaledY * cosine};
}

} // namespace GameEngine
