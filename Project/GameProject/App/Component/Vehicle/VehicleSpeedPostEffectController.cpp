#include "GameEngine/Scene/SceneWorld.h"
#include "GameProject/App/Component/Vehicle/VehicleSpeedPostEffectController.h"
#include "GameEngine/Editor/ParameterAssetEditor.h"
#include "GameProject/App/Component/Vehicle/VehicleGroundMover.h"
#include "GameEngine/Framework/EngineContext.h"
#include "GameEngine/Object/Object.h"
#include <algorithm>
#include <cmath>

#ifdef USE_IMGUI
#include "GameEngine/Editor/ImGui/ImGuiManager.h"
#endif

namespace {
float Saturate(float value) {
   return std::clamp(value, 0.0f, 1.0f);
}

float Lerp(float from, float to, float t) {
   return from + (to - from) * t;
}

float SmoothTowards(float current, float target, float responseSpeed, float deltaTime) {
   if (responseSpeed <= 0.0f || deltaTime <= 0.0f) {
      return target;
   }

   // 指数応答にするとフレームレートが変わっても同じ時間感覚で目標値へ追従できる。
   const float alpha = 1.0f - std::exp(-responseSpeed * deltaTime);
   return Lerp(current, target, Saturate(alpha));
}

float CalculateEffectAmount(float currentSpeed, float minimumEffectSpeed, float maximumEffectSpeed) {
   const float speedRange = maximumEffectSpeed - minimumEffectSpeed;

   if (speedRange <= 1e-4f) {
      return currentSpeed >= minimumEffectSpeed ? 1.0f : 0.0f;
   }

   return Saturate((currentSpeed - minimumEffectSpeed) / speedRange);
}
}

namespace App {

VehicleSpeedPostEffectController::~VehicleSpeedPostEffectController() {
   // エフェクト設定はEngineContextの共有状態なので、破棄時にも残像を残さない。
   ApplyNeutralEffect();
}

void VehicleSpeedPostEffectController::ResetEvents() {
   const auto* events = HasOwner() ? GetOwner().GetComponent<VehicleEvents>() : nullptr;
   eventCursor_.Reset(events ? events->GetSnapshot() : VehicleEventSnapshot{});
   miniTurboRadialBlurTimeRemaining_ = 0.0f;
}

void VehicleSpeedPostEffectController::OnSceneLoaded(GameEngine::SceneWorld& world) {
   effectWorld_ = &world;
   ResetEvents();
}

void VehicleSpeedPostEffectController::OnEnable() {
   ResetEvents();
}

void VehicleSpeedPostEffectController::Update(float deltaTime) {
   if (!HasOwner()) {
      ApplyNeutralEffect();
      return;
   }

   auto* groundMover = GetOwner().GetComponent<VehicleGroundMover>();

   if (!groundMover) {
      ApplyNeutralEffect();
      return;
   }

   time_ += std::max(deltaTime * 10.0f, 0.0f);

   // 最低・最高速度間を0～1へ正規化し、急変は指数追従で視覚的に平滑化する。
   const float currentSpeed = std::max(groundMover->GetCurrentSpeed(), 0.0f);
   const float targetAmount = CalculateEffectAmount(currentSpeed, minimumEffectSpeed, maximumEffectSpeed);
   effectAmount_ = SmoothTowards(effectAmount_, targetAmount, responseSpeed, deltaTime);

   miniTurboRadialBlurTimeRemaining_ = std::max(0.0f, miniTurboRadialBlurTimeRemaining_ - std::max(0.0f, deltaTime));
   const auto* events = GetOwner().GetComponent<VehicleEvents>();
   const auto changes = eventCursor_.Read(events ? events->GetSnapshot() : VehicleEventSnapshot{});

   // 実際に加速した通知で即座に最大化し、連続発動時も重ねすぎずピークから再開する。
   if (changes.miniTurbo) {
      miniTurboRadialBlurTimeRemaining_ = miniTurboRadialBlurDuration;
   }

   float miniTurboAmount = miniTurboRadialBlurDuration > 0.0f
                              ? Saturate(miniTurboRadialBlurTimeRemaining_ / miniTurboRadialBlurDuration)
                              : 0.0f;
   // 終端ほど緩やかに弱まる二次減衰で、フレームレートに依存せず通常値へ戻す。
   miniTurboAmount *= miniTurboAmount;

   // 速度由来の基本係数は共有し、ミニターボの追加ブラーだけを独立して減衰させる。
   GameEngine::SpeedLineParams params{};
   params.center = {0.5f, 0.5f};
   params.intensity = maxIntensity * effectAmount_;
   params.lineDensity = lineDensity;
   params.thickness = thickness;
   params.innerRadius = Lerp(idleInnerRadius, activeInnerRadius, effectAmount_);
   params.outerRadius = outerRadius;
   params.time = time_;
   params.randomSeed = randomSeed;
   params.flowSpeed = Lerp(idleFlowSpeed, activeFlowSpeed, effectAmount_);

   GameEngine::EngineContext::SetSpeedLineParams(params);

   // ごく弱い値では描画パス自体を止め、見えないポストエフェクトの負荷を避ける。
   GameEngine::EngineContext::SetPostProcessEffectEnabled(
      "Speed Line", effectAmount_ >= std::max(visibleThreshold, 0.0f));

   GameEngine::RadialBlurParams radialParams{};
   radialParams.center = {0.5f, 0.5f};
   radialParams.strength = radialBlurMaxStrength * effectAmount_ + miniTurboRadialBlurStrength * miniTurboAmount;
   radialParams.sampleCount = radialBlurSampleCount;

   GameEngine::EngineContext::SetRadialBlurParams(radialParams);

   // 放射ブラーは別しきい値を持たせ、ラインより遅い立ち上がりも調整可能にする。
   GameEngine::EngineContext::SetPostProcessEffectEnabled(
      "Radial Blur", std::max(effectAmount_, miniTurboAmount) >= std::max(radialBlurVisibleThreshold, 0.0f));
}

void VehicleSpeedPostEffectController::OnDetach() {
   ApplyNeutralEffect();
}

void VehicleSpeedPostEffectController::OnDisable() {
   ApplyNeutralEffect();
}

#ifdef USE_IMGUI
void VehicleSpeedPostEffectController::DrawInspector() {
   auto tr = GameEngine::LocalizeEditorText;
   const std::string header = GameEngine::MakeObjectComponentHeaderLabel(kTypeName);

   if (!GameEngine::DrawParameterInspectorHeader(header.c_str())) return;

   ImGui::Separator();
   ImGui::DragFloat(tr("演出最低速度 (m/s)", "Minimum Effect Speed (m/s)"), &minimumEffectSpeed, 0.1f, 0.0f, 200.0f);
   ImGui::DragFloat(tr("演出最大速度 (m/s)", "Maximum Effect Speed (m/s)"), &maximumEffectSpeed, 0.1f, 0.0f, 200.0f);
   ImGui::DragFloat(tr("追従速度 (1/s)", "Response Speed (1/s)"), &responseSpeed, 0.1f, 0.0f, 30.0f);
   ImGui::DragFloat(tr("表示しきい値", "Visible Threshold"), &visibleThreshold, 0.001f, 0.0f, 1.0f);
   ImGui::DragFloat(tr("待機時内側半径", "Idle Inner Radius"), &idleInnerRadius, 0.01f, 0.0f, 2.0f);
   ImGui::DragFloat(tr("有効時内側半径", "Active Inner Radius"), &activeInnerRadius, 0.01f, 0.0f, 2.0f);
   ImGui::DragFloat(tr("外側半径", "Outer Radius"), &outerRadius, 0.01f, 0.0f, 2.0f);
   ImGui::DragFloat(tr("最大強度", "Max Intensity"), &maxIntensity, 0.01f, 0.0f, 3.0f);
   ImGui::DragFloat(tr("待機時フロー速度 (1/s)", "Idle Flow Speed (1/s)"), &idleFlowSpeed, 0.01f, 0.0f, 5.0f);
   ImGui::DragFloat(tr("有効時フロー速度 (1/s)", "Active Flow Speed (1/s)"), &activeFlowSpeed, 0.01f, 0.0f, 5.0f);
   ImGui::DragFloat(tr("ライン密度", "Line Density"), &lineDensity, 1.0f, 16.0f, 512.0f);
   ImGui::DragFloat(tr("太さ", "Thickness"), &thickness, 0.01f, 0.0f, 1.0f);
   ImGui::DragFloat(tr("ランダムシード", "Random Seed"), &randomSeed, 0.1f, 0.0f, 100.0f);
   ImGui::DragFloat(tr("放射ブラー最大値", "Radial Blur Max"), &radialBlurMaxStrength, 0.001f, 0.0f, 0.1f, "%.3f");
   ImGui::SliderInt(tr("放射ブラーサンプル数", "Radial Samples"), &radialBlurSampleCount, 2, 32);
   ImGui::DragFloat(
      tr("放射ブラー表示しきい値", "Radial Visible Threshold"), &radialBlurVisibleThreshold, 0.001f, 0.0f, 1.0f);
   ImGui::DragFloat(tr("ミニターボ追加ブラー強度", "Mini Turbo Radial Blur Strength"), &miniTurboRadialBlurStrength,
      0.001f, 0.0f, 0.1f, "%.3f");
   ImGui::DragFloat(tr("ミニターボブラー減衰時間 (s)", "Mini Turbo Radial Blur Duration (s)"),
      &miniTurboRadialBlurDuration, 0.01f, 0.0f, 3.0f);
   ImGui::Text("%s: %.3f", tr("エフェクト量", "Effect Amount"), effectAmount_);
   Configure(DescribeSettings());
}
#endif

nlohmann::json VehicleSpeedPostEffectController::Serialize() const {
   nlohmann::json json;
   json["minimumEffectSpeed"] = minimumEffectSpeed;
   json["maximumEffectSpeed"] = maximumEffectSpeed;
   json["responseSpeed"] = responseSpeed;
   json["visibleThreshold"] = visibleThreshold;
   json["idleInnerRadius"] = idleInnerRadius;
   json["activeInnerRadius"] = activeInnerRadius;
   json["outerRadius"] = outerRadius;
   json["maxIntensity"] = maxIntensity;
   json["idleFlowSpeed"] = idleFlowSpeed;
   json["activeFlowSpeed"] = activeFlowSpeed;
   json["lineDensity"] = lineDensity;
   json["thickness"] = thickness;
   json["randomSeed"] = randomSeed;
   json["radialBlurMaxStrength"] = radialBlurMaxStrength;
   json["radialBlurSampleCount"] = radialBlurSampleCount;
   json["radialBlurVisibleThreshold"] = radialBlurVisibleThreshold;
   json["miniTurboRadialBlurStrength"] = miniTurboRadialBlurStrength;
   json["miniTurboRadialBlurDuration"] = miniTurboRadialBlurDuration;
   return json;
}

nlohmann::json VehicleSpeedPostEffectController::GetSharedParameters() const {
   return ExtractSharedParameters({});
}

void VehicleSpeedPostEffectController::Deserialize(const nlohmann::json& data) {
   ReadParameters(data, true);
}

void VehicleSpeedPostEffectController::ApplySharedParameters(const nlohmann::json& data) {
   ReadParameters(data, false);
}

void VehicleSpeedPostEffectController::ReadParameters(
   const nlohmann::json& data, bool initializeRuntime) {
   if (data.contains("minimumEffectSpeed")) {
      minimumEffectSpeed = data["minimumEffectSpeed"];
   }

   if (data.contains("maximumEffectSpeed")) {
      maximumEffectSpeed = data["maximumEffectSpeed"];
   }

   if (data.contains("responseSpeed")) {
      responseSpeed = data["responseSpeed"];
   }

   if (data.contains("visibleThreshold")) {
      visibleThreshold = data["visibleThreshold"];
   }

   if (data.contains("idleInnerRadius")) {
      idleInnerRadius = data["idleInnerRadius"];
   }

   if (data.contains("activeInnerRadius")) {
      activeInnerRadius = data["activeInnerRadius"];
   }

   if (data.contains("outerRadius")) {
      outerRadius = data["outerRadius"];
   }

   if (data.contains("maxIntensity")) {
      maxIntensity = data["maxIntensity"];
   }

   if (data.contains("idleFlowSpeed")) {
      idleFlowSpeed = data["idleFlowSpeed"];
   }

   if (data.contains("activeFlowSpeed")) {
      activeFlowSpeed = data["activeFlowSpeed"];
   }

   if (data.contains("lineDensity")) {
      lineDensity = data["lineDensity"];
   }

   if (data.contains("thickness")) {
      thickness = data["thickness"];
   }

   if (data.contains("randomSeed")) {
      randomSeed = data["randomSeed"];
   }

   if (data.contains("radialBlurMaxStrength")) {
      radialBlurMaxStrength = data["radialBlurMaxStrength"];
   }

   if (data.contains("radialBlurSampleCount")) {
      radialBlurSampleCount = data["radialBlurSampleCount"];
   }

   if (data.contains("radialBlurVisibleThreshold")) {
      radialBlurVisibleThreshold = data["radialBlurVisibleThreshold"];
   }

   if (data.contains("miniTurboRadialBlurStrength")) {
      miniTurboRadialBlurStrength = data["miniTurboRadialBlurStrength"];
   }

   if (data.contains("miniTurboRadialBlurDuration")) {
      miniTurboRadialBlurDuration = data["miniTurboRadialBlurDuration"];
   }

   Configure(DescribeSettings());

   if (initializeRuntime) {
      ResetEvents();
   }
}

void VehicleSpeedPostEffectController::ApplyNeutralEffect() {
   if (!effectWorld_ || !effectWorld_->IsActive()) return;

   effectAmount_ = 0.0f;
   miniTurboRadialBlurTimeRemaining_ = 0.0f;

   // コンポーネントの寿命よりエフェクトスタックの方が長いため、無効化時に共有状態を明示的に戻す。
   GameEngine::SpeedLineParams params{};
   params.center = {0.5f, 0.5f};
   params.intensity = 0.0f;
   params.lineDensity = lineDensity;
   params.thickness = thickness;
   params.innerRadius = idleInnerRadius;
   params.outerRadius = outerRadius;
   params.time = time_;
   params.randomSeed = randomSeed;
   params.flowSpeed = idleFlowSpeed;

   GameEngine::EngineContext::SetSpeedLineParams(params);
   GameEngine::EngineContext::SetPostProcessEffectEnabled("Speed Line", false);

   GameEngine::RadialBlurParams radialParams{};
   radialParams.center = {0.5f, 0.5f};
   radialParams.strength = 0.0f;
   radialParams.sampleCount = radialBlurSampleCount;

   GameEngine::EngineContext::SetRadialBlurParams(radialParams);
   GameEngine::EngineContext::SetPostProcessEffectEnabled("Radial Blur", false);
}

} // namespace App

namespace App {

VehicleSpeedPostEffectController::Settings VehicleSpeedPostEffectController::DescribeSettings() const {
   Settings settings;
   settings.minimumEffectSpeed = minimumEffectSpeed;
   settings.maximumEffectSpeed = maximumEffectSpeed;
   settings.responseSpeed = responseSpeed;
   settings.visibleThreshold = visibleThreshold;
   settings.idleInnerRadius = idleInnerRadius;
   settings.activeInnerRadius = activeInnerRadius;
   settings.outerRadius = outerRadius;
   settings.maxIntensity = maxIntensity;
   settings.idleFlowSpeed = idleFlowSpeed;
   settings.activeFlowSpeed = activeFlowSpeed;
   settings.lineDensity = lineDensity;
   settings.thickness = thickness;
   settings.randomSeed = randomSeed;
   settings.radialBlurMaxStrength = radialBlurMaxStrength;
   settings.radialBlurSampleCount = radialBlurSampleCount;
   settings.radialBlurVisibleThreshold = radialBlurVisibleThreshold;
   settings.miniTurboRadialBlurStrength = miniTurboRadialBlurStrength;
   settings.miniTurboRadialBlurDuration = miniTurboRadialBlurDuration;
   return settings;
}

void VehicleSpeedPostEffectController::Configure(const Settings& requested) {
   auto settings = requested;
   [[maybe_unused]] const Settings defaults;

   if (!std::isfinite(settings.minimumEffectSpeed)) {
      settings.minimumEffectSpeed = defaults.minimumEffectSpeed;
   }

   if (!std::isfinite(settings.maximumEffectSpeed)) {
      settings.maximumEffectSpeed = defaults.maximumEffectSpeed;
   }

   if (!std::isfinite(settings.responseSpeed)) {
      settings.responseSpeed = defaults.responseSpeed;
   }

   if (!std::isfinite(settings.visibleThreshold)) {
      settings.visibleThreshold = defaults.visibleThreshold;
   }

   if (!std::isfinite(settings.idleInnerRadius)) {
      settings.idleInnerRadius = defaults.idleInnerRadius;
   }

   if (!std::isfinite(settings.activeInnerRadius)) {
      settings.activeInnerRadius = defaults.activeInnerRadius;
   }

   if (!std::isfinite(settings.outerRadius)) {
      settings.outerRadius = defaults.outerRadius;
   }

   if (!std::isfinite(settings.maxIntensity)) {
      settings.maxIntensity = defaults.maxIntensity;
   }

   if (!std::isfinite(settings.idleFlowSpeed)) {
      settings.idleFlowSpeed = defaults.idleFlowSpeed;
   }

   if (!std::isfinite(settings.activeFlowSpeed)) {
      settings.activeFlowSpeed = defaults.activeFlowSpeed;
   }

   if (!std::isfinite(settings.lineDensity)) {
      settings.lineDensity = defaults.lineDensity;
   }

   if (!std::isfinite(settings.thickness)) {
      settings.thickness = defaults.thickness;
   }

   if (!std::isfinite(settings.randomSeed)) {
      settings.randomSeed = defaults.randomSeed;
   }

   if (!std::isfinite(settings.radialBlurMaxStrength)) {
      settings.radialBlurMaxStrength = defaults.radialBlurMaxStrength;
   }

   if (!std::isfinite(settings.radialBlurVisibleThreshold)) {
      settings.radialBlurVisibleThreshold = defaults.radialBlurVisibleThreshold;
   }

   if (!std::isfinite(settings.miniTurboRadialBlurStrength)) {
      settings.miniTurboRadialBlurStrength = defaults.miniTurboRadialBlurStrength;
   }

   if (!std::isfinite(settings.miniTurboRadialBlurDuration)) {
      settings.miniTurboRadialBlurDuration = defaults.miniTurboRadialBlurDuration;
   }

   settings.maximumEffectSpeed = std::max(settings.minimumEffectSpeed + 0.001f, settings.maximumEffectSpeed);
   settings.responseSpeed = std::max(0.0f, settings.responseSpeed);
   settings.radialBlurSampleCount = std::clamp(settings.radialBlurSampleCount, 1, 64);
   settings.miniTurboRadialBlurStrength = std::max(0.0f, settings.miniTurboRadialBlurStrength);
   settings.miniTurboRadialBlurDuration = std::max(0.0f, settings.miniTurboRadialBlurDuration);
   minimumEffectSpeed = settings.minimumEffectSpeed;
   maximumEffectSpeed = settings.maximumEffectSpeed;
   responseSpeed = settings.responseSpeed;
   visibleThreshold = settings.visibleThreshold;
   idleInnerRadius = settings.idleInnerRadius;
   activeInnerRadius = settings.activeInnerRadius;
   outerRadius = settings.outerRadius;
   maxIntensity = settings.maxIntensity;
   idleFlowSpeed = settings.idleFlowSpeed;
   activeFlowSpeed = settings.activeFlowSpeed;
   lineDensity = settings.lineDensity;
   thickness = settings.thickness;
   randomSeed = settings.randomSeed;
   radialBlurMaxStrength = settings.radialBlurMaxStrength;
   radialBlurSampleCount = settings.radialBlurSampleCount;
   radialBlurVisibleThreshold = settings.radialBlurVisibleThreshold;
   miniTurboRadialBlurStrength = settings.miniTurboRadialBlurStrength;
   miniTurboRadialBlurDuration = settings.miniTurboRadialBlurDuration;
}

} // namespace App
