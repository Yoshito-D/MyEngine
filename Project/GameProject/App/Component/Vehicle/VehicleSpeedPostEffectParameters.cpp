#include "GameProject/App/Component/Vehicle/VehicleSpeedPostEffectController.h"
#include "GameProject/App/Component/FloatSetting.h"
#include <algorithm>
#include <limits>

#ifdef USE_IMGUI
#include "GameEngine/Editor/ParameterAssetEditor.h"
#include "GameEngine/Editor/ImGui/ImGuiManager.h"
#endif

namespace App {
namespace {
using Settings = VehicleSpeedPostEffectController::Settings;
constexpr float kMinimumEffectSpeedGap = 0.001f; ///< 演出開始速度から最大速度までの最小幅（m/s）。
constexpr std::int32_t kMinBlurSamples = 1;
constexpr std::int32_t kMaxBlurSamples = 64;
constexpr const char* kSampleCountKey = "radialBlurSampleCount";

constexpr FloatSetting<Settings> kFloatSettings[] = {
   {"minimumEffectSpeed", &Settings::minimumEffectSpeed},
   {"maximumEffectSpeed", &Settings::maximumEffectSpeed},
   {"responseSpeed", &Settings::responseSpeed},
   {"visibleThreshold", &Settings::visibleThreshold},
   {"idleInnerRadius", &Settings::idleInnerRadius},
   {"activeInnerRadius", &Settings::activeInnerRadius},
   {"outerRadius", &Settings::outerRadius},
   {"maxIntensity", &Settings::maxIntensity},
   {"idleFlowSpeed", &Settings::idleFlowSpeed},
   {"activeFlowSpeed", &Settings::activeFlowSpeed},
   {"lineDensity", &Settings::lineDensity},
   {"thickness", &Settings::thickness},
   {"randomSeed", &Settings::randomSeed},
   {"radialBlurMaxStrength", &Settings::radialBlurMaxStrength},
   {"radialBlurVisibleThreshold", &Settings::radialBlurVisibleThreshold},
   {"miniTurboRadialBlurStrength", &Settings::miniTurboRadialBlurStrength},
   {"miniTurboRadialBlurDuration", &Settings::miniTurboRadialBlurDuration},
};
} // namespace

nlohmann::json VehicleSpeedPostEffectController::Serialize() const {
   auto data = WriteFloatSettings(settings_, kFloatSettings);
   data[kSampleCountKey] = settings_.radialBlurSampleCount;
   return data;
}

nlohmann::json VehicleSpeedPostEffectController::GetSharedParameters() const {
   return Serialize();
}

void VehicleSpeedPostEffectController::Deserialize(const nlohmann::json& data) {
   ApplySharedParameters(data);
   ResetEvents();
}

void VehicleSpeedPostEffectController::ApplySharedParameters(const nlohmann::json& data) {
   if (!data.is_object()) {
      Logger::Fail("VehicleSpeedPostEffectController settings must be a JSON object", Logger::LogChannel::Game);
   }

   auto settings = ReadFloatSettings(data, settings_, kFloatSettings);

   if (const auto it = data.find(kSampleCountKey); it != data.end()) {
      if (!it->is_number_integer() || it->get<double>() < std::numeric_limits<std::int32_t>::min() ||
          it->get<double>() > std::numeric_limits<std::int32_t>::max()) {
         Logger::Fail(
            std::string(kTypeName) + "." + kSampleCountKey + " must be a 32-bit integer", Logger::LogChannel::Game);
      }

      settings.radialBlurSampleCount = it->get<std::int32_t>();
   }

   Configure(settings);
}

void VehicleSpeedPostEffectController::Configure(const Settings& requested) {
   ValidateFloatSettings(kTypeName, requested, kFloatSettings);
   auto settings = requested;
   settings.maximumEffectSpeed =
      std::max(settings.minimumEffectSpeed + kMinimumEffectSpeedGap, settings.maximumEffectSpeed);
   settings.responseSpeed = std::max(0.0f, settings.responseSpeed);
   settings.radialBlurSampleCount = std::clamp(settings.radialBlurSampleCount, kMinBlurSamples, kMaxBlurSamples);
   settings.miniTurboRadialBlurStrength = std::max(0.0f, settings.miniTurboRadialBlurStrength);
   settings.miniTurboRadialBlurDuration = std::max(0.0f, settings.miniTurboRadialBlurDuration);
   settings_ = settings;
}

#ifdef USE_IMGUI
void VehicleSpeedPostEffectController::DrawInspector() {
   auto tr = GameEngine::LocalizeEditorText;
   const std::string header = GameEngine::MakeObjectComponentHeaderLabel(kTypeName);

   if (!GameEngine::DrawParameterInspectorHeader(header.c_str())) return;

   auto settings = DescribeSettings();
   ImGui::Separator();
   ImGui::DragFloat(
      tr("演出最低速度 (m/s)", "Minimum Effect Speed (m/s)"), &settings.minimumEffectSpeed, 0.1f, 0.0f, 200.0f);
   ImGui::DragFloat(
      tr("演出最大速度 (m/s)", "Maximum Effect Speed (m/s)"), &settings.maximumEffectSpeed, 0.1f, 0.0f, 200.0f);
   ImGui::DragFloat(tr("追従速度 (1/s)", "Response Speed (1/s)"), &settings.responseSpeed, 0.1f, 0.0f, 30.0f);
   ImGui::DragFloat(tr("表示しきい値", "Visible Threshold"), &settings.visibleThreshold, 0.001f, 0.0f, 1.0f);
   ImGui::DragFloat(tr("待機時内側半径", "Idle Inner Radius"), &settings.idleInnerRadius, 0.01f, 0.0f, 2.0f);
   ImGui::DragFloat(tr("有効時内側半径", "Active Inner Radius"), &settings.activeInnerRadius, 0.01f, 0.0f, 2.0f);
   ImGui::DragFloat(tr("外側半径", "Outer Radius"), &settings.outerRadius, 0.01f, 0.0f, 2.0f);
   ImGui::DragFloat(tr("最大強度", "Max Intensity"), &settings.maxIntensity, 0.01f, 0.0f, 3.0f);
   ImGui::DragFloat(tr("待機時フロー速度 (1/s)", "Idle Flow Speed (1/s)"), &settings.idleFlowSpeed, 0.01f, 0.0f, 5.0f);
   ImGui::DragFloat(
      tr("有効時フロー速度 (1/s)", "Active Flow Speed (1/s)"), &settings.activeFlowSpeed, 0.01f, 0.0f, 5.0f);
   ImGui::DragFloat(tr("ライン密度", "Line Density"), &settings.lineDensity, 1.0f, 16.0f, 512.0f);
   ImGui::DragFloat(tr("太さ", "Thickness"), &settings.thickness, 0.01f, 0.0f, 1.0f);
   ImGui::DragFloat(tr("ランダムシード", "Random Seed"), &settings.randomSeed, 0.1f, 0.0f, 100.0f);
   ImGui::DragFloat(
      tr("放射ブラー最大値", "Radial Blur Max"), &settings.radialBlurMaxStrength, 0.001f, 0.0f, 0.1f, "%.3f");
   ImGui::SliderInt(tr("放射ブラーサンプル数", "Radial Samples"), &settings.radialBlurSampleCount, 2, 32);
   ImGui::DragFloat(tr("放射ブラー表示しきい値", "Radial Visible Threshold"), &settings.radialBlurVisibleThreshold,
      0.001f, 0.0f, 1.0f);
   ImGui::DragFloat(tr("ミニターボ追加ブラー強度", "Mini Turbo Radial Blur Strength"),
      &settings.miniTurboRadialBlurStrength, 0.001f, 0.0f, 0.1f, "%.3f");
   ImGui::DragFloat(tr("ミニターボブラー減衰時間 (s)", "Mini Turbo Radial Blur Duration (s)"),
      &settings.miniTurboRadialBlurDuration, 0.01f, 0.0f, 3.0f);
   ImGui::Text("%s: %.3f", tr("エフェクト量", "Effect Amount"), effectAmount_);
   Configure(settings);
}
#endif

} // namespace App
