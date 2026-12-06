#include "GameEngine/pch.h"

#ifdef USE_IMGUI
#include "GameEngine/Editor/Renderer/PostProcessInspector.h"
#include "GameEngine/Graphics/PostProcess/AntiAliasing.h"
#include "GameEngine/Graphics/PostProcess/Bloom.h"
#include "GameEngine/Graphics/PostProcess/BoxFilter.h"
#include "GameEngine/Graphics/PostProcess/ChromaticAberration.h"
#include "GameEngine/Graphics/PostProcess/Dissolve.h"
#include "GameEngine/Graphics/PostProcess/GaussFilter.h"
#include "GameEngine/Graphics/PostProcess/Grayscale.h"
#include "GameEngine/Graphics/PostProcess/LinearToSRGB.h"
#include "GameEngine/Graphics/PostProcess/Outline.h"
#include "GameEngine/Graphics/PostProcess/Pixelation.h"
#include "GameEngine/Graphics/PostProcess/PostProcess.h"
#include "GameEngine/Graphics/PostProcess/RadialBlur.h"
#include "GameEngine/Graphics/PostProcess/ShockWave.h"
#include "GameEngine/Graphics/PostProcess/SpeedLine.h"
#include "GameEngine/Graphics/PostProcess/Vignette.h"
#include "GameEngine/Graphics/PostProcess/WhiteNoise.h"
#include "GameEngine/Editor/ImGui/ImGuiHelper.h"
#include "GameEngine/Assets/Texture/TextureManager.h"
#include "GameEngine/Graphics/Resources/Texture.h"
#include "imgui.h"

namespace GameEngine {

namespace {
/// @brief エディターの現在言語に対応するラベルを選択する。
/// @param japanese 日本語表示時に使用する文字列
/// @param english 英語表示時に使用する文字列
/// @return 現在の言語設定に対応する入力文字列
const char* LocalizeEditorText(const char* japanese, const char* english) {
   return ImGuiHelper::Localize({japanese, english});
}

} // namespace

void PostProcessInspector::Draw(PostProcess& effect) {
   // 実行時のエフェクトに編集用の仮想関数を持たせず、表示側で対応する型を選ぶ。
   const auto drawOne = [&effect]<class Effect>() {
      if (auto* typed = dynamic_cast<Effect*>(&effect)) {
         DrawSettings(*typed);
         return true;
      }

      return false;
   };

   const auto drawSupported = [&drawOne]<class... Effects>() {
      return (drawOne.template operator()<Effects>() || ...);
   };
   drawSupported.template operator()<AntiAliasing, Bloom, BoxFilter, ChromaticAberration, Dissolve, GaussFilter,
      Grayscale, LinearToSRGB, Outline, Pixelation, RadialBlur, ShockWave, SpeedLine, Vignette, WhiteNoise>();
}

/// @brief アンチエイリアシングの検出感度と平滑化量をエディターへ表示する。
/// @details UI範囲はシェーダーで有効な正値・正規化値へ制限し、複数項目の変更後に定数を一度だけ転送する。
void PostProcessInspector::DrawSettings(AntiAliasing& effect) {
   ImGui::PushID(&effect);

   if (ImGui::TreeNodeEx("Parameters", ImGuiTreeNodeFlags_None, "%s",
          LocalizeEditorText("アンチエイリアシングのパラメータ", "Anti Aliasing Parameters"))) {
      bool changed = false;
      changed |= ImGui::SliderFloat(
         LocalizeEditorText("コントラストしきい値", "Contrast Threshold"), &effect.contrastThreshold_, 0.001f, 0.2f, "%.4f");
      changed |= ImGui::SliderFloat(
         LocalizeEditorText("相対しきい値", "Relative Threshold"), &effect.relativeThreshold_, 0.0312f, 0.333f, "%.4f");
      changed |= ImGui::SliderFloat(
         LocalizeEditorText("サブピクセルブレンド", "Subpixel Blending"), &effect.subpixelBlending_, 0.0f, 1.0f);
      changed |= ImGui::SliderFloat(
         LocalizeEditorText("エッジ探索ステップ数", "Edge Search Steps"), &effect.edgeSearchSteps_, 1.0f, 16.0f, "%.0f");

      if (changed) {
         effect.UpdateConstantBuffer();
      }

      ImGui::TreePop();
   }

   ImGui::PopID();
}

void PostProcessInspector::DrawSettings(Bloom& effect) {
   ImGui::PushID(&effect);

   if (ImGui::TreeNodeEx("Parameters", ImGuiTreeNodeFlags_None, "%s",
          LocalizeEditorText("ブルームのパラメータ", "Bloom Parameters"))) {

      bool changed = false;
      changed |= ImGui::SliderFloat(LocalizeEditorText("しきい値", "Threshold"), &effect.threshold_, 0.0f, 2.0f);
      changed |=
         ImGui::SliderFloat(LocalizeEditorText("ソフトしきい値", "Soft Threshold"), &effect.softThreshold_, 0.0f, 1.0f);

      if (ImGui::IsItemHovered()) {
         ImGui::SetTooltip("%s", LocalizeEditorText("ブルームしきい値の遷移の滑らかさを調整します",
                                    "Controls the smoothness of the bloom threshold transition"));
      }

      changed |= ImGui::SliderFloat(LocalizeEditorText("強度", "Intensity"), &effect.intensity_, 0.0f, 5.0f);
      changed |= ImGui::SliderFloat(
         LocalizeEditorText("ブラー半径 (px)", "Blur Radius (px)"), &effect.blurRadius_, 0.0f, Bloom::kMaxBlurRadius);

      if (changed) {
         effect.UpdateConstantBuffer();
      }

      ImGui::TreePop();
   }

   ImGui::PopID();
}

void PostProcessInspector::DrawSettings(BoxFilter& effect) {
   ImGui::PushID(&effect);

   if (ImGui::TreeNodeEx("Parameters", ImGuiTreeNodeFlags_None, "%s",
          LocalizeEditorText("ボックスフィルターのパラメータ", "Box Filter Parameters"))) {

      bool changed = false;

      // 1=3x3, 2=5x5, 3=7x7
      changed |= ImGui::SliderInt(LocalizeEditorText("カーネル半径", "Kernel Radius"), &effect.kernelRadius_, 1, 7);
      ImGui::Text("%s: %dx%d", LocalizeEditorText("カーネルサイズ", "Kernel Size"), effect.kernelRadius_ * 2 + 1,
         effect.kernelRadius_ * 2 + 1);

      if (changed) {
         effect.UpdateConstantBuffer();
      }

      ImGui::TreePop();
   }

   ImGui::PopID();
}

void PostProcessInspector::DrawSettings(ChromaticAberration& effect) {
   ImGui::PushID(&effect);

   if (ImGui::TreeNodeEx("Parameters", ImGuiTreeNodeFlags_None, "%s",
          LocalizeEditorText("色収差のパラメータ", "Chromatic Aberration Parameters"))) {

      bool changed = false;
      changed |= ImGui::SliderFloat(LocalizeEditorText("ピクセルずれ", "Pixel Shift"), &effect.pixelShift_, 0.0f, 20.0f);
      changed |= ImGui::SliderFloat(LocalizeEditorText("中心 X", "Center X"), &effect.centerX_, 0.0f, 1.0f);
      changed |= ImGui::SliderFloat(LocalizeEditorText("中心 Y", "Center Y"), &effect.centerY_, 0.0f, 1.0f);

      if (changed) {
         effect.UpdateConstantBuffer();
      }

      ImGui::TreePop();
   }

   ImGui::PopID();
}

/// @brief ディゾルブの数値、色、マスクテクスチャをエディターへ表示する。
/// @details 数値編集は一時コピーへまとめてSetParamsで正規化し、マスク候補からTextureCubeを除外する。
///          選択中の2Dテクスチャは縦横比を保った最大128ピクセルのプレビューとして表示する。
void PostProcessInspector::DrawSettings(Dissolve& effect) {
   ImGui::PushID(&effect);

   if (ImGui::TreeNodeEx("Parameters", ImGuiTreeNodeFlags_None, "%s",
          LocalizeEditorText("ディゾルブのパラメータ", "Dissolve Parameters"))) {
      bool changed = false;
      DissolveParams params = effect.params_;

      changed |= ImGui::SliderFloat(LocalizeEditorText("しきい値", "Threshold"), &params.threshold, 0.0f, 1.0f);
      changed |=
         ImGui::SliderFloat(LocalizeEditorText("エッジ幅", "Edge Width"), &params.edgeWidth, 0.0001f, 0.5f, "%.4f");
      changed |=
         ImGui::SliderFloat(LocalizeEditorText("エッジ強度", "Edge Intensity"), &params.edgeIntensity, 0.0f, 4.0f);
      changed |= ImGui::SliderFloat(
         LocalizeEditorText("マスクコントラスト", "Mask Contrast"), &params.maskContrast, 0.0f, 4.0f);
      changed |=
         ImGui::SliderFloat2(LocalizeEditorText("マスクタイリング", "Mask Tiling"), &params.maskTiling.x, 0.01f, 8.0f);
      changed |= ImGui::DragFloat2(LocalizeEditorText("マスクオフセット", "Mask Offset"), &params.maskOffset.x, 0.005f);
      changed |= ImGui::ColorEdit4(LocalizeEditorText("エッジ色", "Edge Color"), params.edgeColor);
      changed |= ImGui::ColorEdit4(LocalizeEditorText("ディゾルブ色", "Dissolve Color"), params.dissolveColor);

      // HLSL側はTexture2Dとして束縛するため、同じSRV一覧に含まれるキューブマップは候補から除外する。
      const auto textureNames = effect.textures_.GetTextureNames();
      const char* texturePreview =
         effect.maskTextureName_.empty() ? LocalizeEditorText("なし", "<none>") : effect.maskTextureName_.c_str();

      if (ImGui::BeginCombo(LocalizeEditorText("マスクテクスチャ", "Mask Texture"), texturePreview)) {
         for (const auto& textureName : textureNames) {
            const auto* candidate = effect.textures_.FindTextureInfo(textureName);

            if (candidate && candidate->isCubemap) {
               continue;
            }

            const bool selected = (textureName == effect.maskTextureName_);

            if (ImGui::Selectable(textureName.c_str(), selected)) {
               effect.SetMaskTextureName(textureName);
            }

            if (selected) {
               ImGui::SetItemDefaultFocus();
            }
         }

         ImGui::EndCombo();
      }

      if (Texture* previewTexture = effect.ResolveMaskTexture()) {
         if (previewTexture->GetMetadata().IsCubemap()) {
            ImGui::TextDisabled("%s", LocalizeEditorText("TextureCubeはディゾルブマスクとしてプレビューできません",
                                         "TextureCube cannot be previewed as a dissolve mask"));
         } else {
            ImGui::Text("%s: %s (%ux%u)", LocalizeEditorText("プレビュー", "Preview"),
               previewTexture->GetName().c_str(), previewTexture->GetWidth(), previewTexture->GetHeight());

            constexpr float kPreviewMax = 128.0f;
            const float width = static_cast<float>(previewTexture->GetWidth());
            const float height = static_cast<float>(previewTexture->GetHeight());

            if (width > 0.0f && height > 0.0f) {
               // 長辺だけを上限へ合わせ、非正方形マスクも歪めずに確認できるようにする。
               const float scale = (width > height) ? (kPreviewMax / width) : (kPreviewMax / height);
               const ImVec2 previewSize(width * scale, height * scale);
               const ImTextureID texId = static_cast<ImTextureID>(previewTexture->GetTextureSrvHandleGpu().ptr);
               ImGui::Image(ImTextureRef(texId), previewSize);
            }
         }
      } else {
         ImGui::TextDisabled("%s", LocalizeEditorText("マスクテクスチャが見つかりません", "Mask texture not found"));
      }

      if (changed) {
         effect.SetParams(params);
      }

      ImGui::TreePop();
   }

   ImGui::PopID();
}

void PostProcessInspector::DrawSettings(GaussFilter& effect) {
   ImGui::PushID(&effect);

   if (ImGui::TreeNodeEx("Parameters", ImGuiTreeNodeFlags_None, "%s",
          LocalizeEditorText("ガウシアンフィルターのパラメータ", "Gauss Filter Parameters"))) {

      bool changed = false;
      changed |= ImGui::SliderFloat(LocalizeEditorText("強度", "Intensity"), &effect.intensity_, 0.0f, 1.0f);
      changed |= ImGui::SliderInt(LocalizeEditorText("カーネル半径", "Kernel Radius"), &effect.kernelSize_, 1, 32);
      ImGui::Text(
         "%s: %dx%d", LocalizeEditorText("カーネルサイズ", "Kernel Size"), effect.kernelSize_ * 2 + 1, effect.kernelSize_ * 2 + 1);
      changed |= ImGui::SliderFloat(LocalizeEditorText("シグマ", "Sigma"), &effect.sigma_, 0.1f, 5.0f);

      if (changed) {
         effect.UpdateConstantBuffer();
      }

      ImGui::TreePop();
   }

   ImGui::PopID();
}

void PostProcessInspector::DrawSettings(Grayscale& effect) {
   ImGui::PushID(&effect);

   if (ImGui::TreeNodeEx("Parameters", ImGuiTreeNodeFlags_None, "%s",
          LocalizeEditorText("グレースケールのパラメータ", "Grayscale Parameters"))) {
      ImGui::TreePop();
   }

   ImGui::PopID();
}

void PostProcessInspector::DrawSettings(LinearToSRGB& effect) {
   ImGui::PushID(&effect);

   if (ImGui::TreeNodeEx("Parameters", ImGuiTreeNodeFlags_None, "%s",
          LocalizeEditorText("リニアからsRGBのパラメータ", "Linear to sRGB Parameters"))) {
      ImGui::TreePop();
   }

   ImGui::PopID();
}

/// @brief アウトラインの色、検出範囲、感度、強度をエディターへ表示する。
/// @details 同一フレームの複数変更をまとめ、値が変わった場合だけ定数バッファを更新する。
void PostProcessInspector::DrawSettings(Outline& effect) {
   ImGui::PushID(&effect);

   if (ImGui::TreeNodeEx("Parameters", ImGuiTreeNodeFlags_None, "%s",
          LocalizeEditorText("アウトラインのパラメータ", "Outline Parameters"))) {
      bool changed = false;
      changed |= ImGui::ColorEdit4(LocalizeEditorText("アウトライン色", "Outline Color"), effect.outlineColor_);
      changed |= ImGui::SliderFloat(LocalizeEditorText("太さ", "Thickness"), &effect.thickness_, 0.5f, 5.0f);
      changed |= ImGui::SliderFloat(
         LocalizeEditorText("深度しきい値", "Depth Threshold"), &effect.depthThreshold_, 0.0001f, 1.0f, "%.4f");
      changed |= ImGui::SliderFloat(LocalizeEditorText("強度", "Intensity"), &effect.intensity_, 0.0f, 1.0f);

      if (changed) {
         effect.UpdateConstantBuffer();
      }

      ImGui::TreePop();
   }

   ImGui::PopID();
}

void PostProcessInspector::DrawSettings(Pixelation& effect) {
   ImGui::PushID(&effect);

   if (ImGui::TreeNodeEx("Parameters", ImGuiTreeNodeFlags_None, "%s",
          LocalizeEditorText("ピクセル化のパラメータ", "Pixelation Parameters"))) {

      bool changed = false;
      changed |= ImGui::SliderFloat(LocalizeEditorText("ピクセルサイズ", "Pixel Size"), &effect.pixelSize_, 1.0f, 32.0f);

      if (ImGui::CollapsingHeader(LocalizeEditorText("画面サイズ (自動)", "Screen Size (Auto)"))) {
         ImGui::Text("%s: %.0f", LocalizeEditorText("幅", "Width"), effect.screenSizeX_);
         ImGui::Text("%s: %.0f", LocalizeEditorText("高さ", "Height"), effect.screenSizeY_);
      }

      if (changed) {
         effect.UpdateConstantBuffer();
      }

      ImGui::TreePop();
   }

   ImGui::PopID();
}

void PostProcessInspector::DrawSettings(RadialBlur& effect) {
   ImGui::PushID(&effect);

   if (ImGui::TreeNodeEx("Parameters", ImGuiTreeNodeFlags_None, "%s",
          LocalizeEditorText("放射ブラーのパラメータ", "Radial Blur Parameters"))) {

      bool changed = false;
      RadialBlurParams params = effect.params_;
      changed |= ImGui::SliderFloat(
         LocalizeEditorText("ブラー強度", "Blur Strength"), &params.strength, RadialBlur::kBlurStrengthMin, RadialBlur::kBlurStrengthMax);
      changed |= ImGui::SliderFloat(LocalizeEditorText("中心 X", "Center X"), &params.center.x,
         RadialBlur::kNormalizedCoordinateMin, RadialBlur::kNormalizedCoordinateMax);
      changed |= ImGui::SliderFloat(LocalizeEditorText("中心 Y", "Center Y"), &params.center.y,
         RadialBlur::kNormalizedCoordinateMin, RadialBlur::kNormalizedCoordinateMax);
      changed |= ImGui::SliderInt(
         LocalizeEditorText("サンプル数", "Sample Count"), &params.sampleCount, RadialBlur::kSampleCountMin, RadialBlur::kSampleCountMax);

      if (changed) {
         effect.SetParams(params);
      }

      ImGui::TreePop();
   }

   ImGui::PopID();
}

void PostProcessInspector::DrawSettings(ShockWave& effect) {
   ImGui::PushID(&effect);

   if (ImGui::TreeNodeEx("Parameters", ImGuiTreeNodeFlags_None, "%s",
          LocalizeEditorText("ショックウェーブのパラメータ", "Shock Wave Parameters"))) {

      bool changed = false;
      changed |= ImGui::SliderFloat(LocalizeEditorText("中心 X", "Center X"), &effect.centerX_, 0.0f, 1.0f);
      changed |= ImGui::SliderFloat(LocalizeEditorText("中心 Y", "Center Y"), &effect.centerY_, 0.0f, 1.0f);
      changed |= ImGui::SliderFloat(LocalizeEditorText("波紋半径", "Wave Radius"), &effect.waveRadius_, 0.0f, 1.0f);
      changed |= ImGui::SliderFloat(LocalizeEditorText("波紋幅", "Wave Thickness"), &effect.waveThickness_, 0.01f, 0.5f);
      changed |=
         ImGui::SliderFloat(LocalizeEditorText("歪み強度", "Distortion Strength"), &effect.distortionStrength_, 0.0f, 0.5f);
      changed |= ImGui::SliderFloat(LocalizeEditorText("フェード範囲", "Fade Out Radius"), &effect.fadeOutRadius_, 0.5f, 2.0f);
      changed |= ImGui::SliderFloat(
         LocalizeEditorText("ハイライト強度", "Highlight Intensity"), &effect.highlightIntensity_, 0.0f, 1.0f);

      if (changed) {
         effect.UpdateConstantBuffer();
      }

      ImGui::TreePop();
   }

   ImGui::PopID();
}

void PostProcessInspector::DrawSettings(SpeedLine& effect) {
   ImGui::PushID(&effect);

   if (ImGui::TreeNodeEx("Parameters", ImGuiTreeNodeFlags_None, "%s",
          LocalizeEditorText("集中線のパラメータ", "Speed Line Parameters"))) {
      bool changed = false;
      SpeedLineParams params = effect.params_;
      changed |= ImGui::SliderFloat2(LocalizeEditorText("中心", "Center"), &params.center.x, 0.0f, 1.0f);
      changed |= ImGui::SliderFloat(LocalizeEditorText("強度", "Intensity"), &params.intensity, 0.0f, 3.0f);
      changed |= ImGui::SliderFloat(LocalizeEditorText("密度", "Density"), &params.lineDensity, 16.0f, 512.0f);
      changed |= ImGui::SliderFloat(LocalizeEditorText("太さ", "Thickness"), &params.thickness, 0.0f, 1.0f);
      changed |= ImGui::SliderFloat(LocalizeEditorText("内側半径", "Inner Radius"), &params.innerRadius, 0.0f, 1.0f);
      changed |= ImGui::SliderFloat(LocalizeEditorText("外側半径", "Outer Radius"), &params.outerRadius, 0.0f, 2.0f);
      changed |=
         ImGui::SliderFloat(LocalizeEditorText("ランダムシード", "Random Seed"), &params.randomSeed, 0.0f, 100.0f);
      changed |= ImGui::SliderFloat(LocalizeEditorText("流れる速度", "Flow Speed"), &params.flowSpeed, 0.0f, 5.0f);
      changed |= ImGui::DragFloat(LocalizeEditorText("時間", "Time"), &params.time, 0.01f);

      if (changed) {
         effect.SetParams(params);
      }

      ImGui::TreePop();
   }

   ImGui::PopID();
}

void PostProcessInspector::DrawSettings(Vignette& effect) {
   ImGui::PushID(&effect);

   if (ImGui::TreeNodeEx("Parameters", ImGuiTreeNodeFlags_None, "%s",
          LocalizeEditorText("ビネットのパラメータ", "Vignette Parameters"))) {

      bool changed = false;

      // ImGuiのColorPicker3はRGBの順番でカラーを扱うため、vignetteColorR_からvignetteColorB_までをまとめて渡す
      changed |= ImGui::ColorEdit3(
         LocalizeEditorText("ビネット色", "Vignette Color"), reinterpret_cast<float*>(&effect.vignetteColorR_));
      changed |= ImGui::SliderFloat(LocalizeEditorText("強度", "Intensity"), &effect.intensity_, 0.0f, 1.0f);
      changed |= ImGui::SliderFloat(LocalizeEditorText("柔らかさ", "Softness"), &effect.softness_, 0.0f, 1.0f);
      changed |= ImGui::SliderFloat(LocalizeEditorText("半径", "Radius"), &effect.radius_, 0.0f, 2.0f);

      if (changed) {
         effect.UpdateConstantBuffer();
      }

      ImGui::TreePop();
   }

   ImGui::PopID();
}

/// @brief ホワイトノイズの実行時パラメーターをエディターへ表示する。
/// @details 編集中は一時コピーを更新し、変更があったフレームだけSetParamsを通すことで、
///          範囲正規化とGPU定数の反映を一度にまとめる。
void PostProcessInspector::DrawSettings(WhiteNoise& effect) {
   ImGui::PushID(&effect);

   if (ImGui::TreeNodeEx("Parameters", ImGuiTreeNodeFlags_None, "%s",
          LocalizeEditorText("ホワイトノイズのパラメータ", "White Noise Parameters"))) {
      bool changed = false;
      WhiteNoiseParams params = effect.params_;
      changed |= ImGui::DragFloat(LocalizeEditorText("時間", "Time"), &params.time, 0.01f, WhiteNoise::kTimeMin);
      changed |= ImGui::SliderFloat(
         LocalizeEditorText("ノイズ密度", "Noise Density"), &params.noiseDensity, WhiteNoise::kNoiseDensityMin, WhiteNoise::kNoiseDensityMax);
      changed |= ImGui::SliderFloat(LocalizeEditorText("シード更新頻度", "Seed Change Rate"), &params.seedChangeRate,
         WhiteNoise::kSeedChangeRateMin, WhiteNoise::kSeedChangeRateMax);
      changed |= ImGui::SliderFloat(LocalizeEditorText("ノイズしきい値", "Noise Threshold"), &params.noiseThreshold,
         WhiteNoise::kNormalizedParameterMin, WhiteNoise::kNormalizedParameterMax);
      changed |= ImGui::SliderFloat(LocalizeEditorText("ノイズ強度", "Noise Intensity"), &params.noiseIntensity,
         WhiteNoise::kNormalizedParameterMin, WhiteNoise::kNormalizedParameterMax);

      if (changed) {
         effect.SetParams(params);
      }

      ImGui::TreePop();
   }

   ImGui::PopID();
}

} // namespace GameEngine
#endif
