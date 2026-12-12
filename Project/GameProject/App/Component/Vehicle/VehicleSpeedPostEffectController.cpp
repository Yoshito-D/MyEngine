#include "GameEngine/Scene/SceneWorld.h"
#include "GameProject/App/Component/Vehicle/VehicleSpeedPostEffectController.h"
#include "GameProject/App/Component/Vehicle/VehicleGroundMover.h"
#include "GameEngine/Framework/EngineContext.h"
#include "GameEngine/Object/Object.h"
#include <algorithm>
#include <cmath>

namespace {
constexpr float kSpeedLineTimeScale = 10.0f; ///< スピードライン演出の時間倍率。
constexpr float kMinimumSpeedRange = 1e-4f;  ///< 速度差を正規化できる最小幅（m/s）。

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

   if (speedRange <= kMinimumSpeedRange) {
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

   time_ += std::max(deltaTime * kSpeedLineTimeScale, 0.0f);

   // 最低・最高速度間を0～1へ正規化し、急変は指数追従で視覚的に平滑化する。
   const float currentSpeed = std::max(groundMover->GetCurrentSpeed(), 0.0f);
   const float targetAmount =
      CalculateEffectAmount(currentSpeed, settings_.minimumEffectSpeed, settings_.maximumEffectSpeed);
   effectAmount_ = SmoothTowards(effectAmount_, targetAmount, settings_.responseSpeed, deltaTime);

   miniTurboRadialBlurTimeRemaining_ = std::max(0.0f, miniTurboRadialBlurTimeRemaining_ - std::max(0.0f, deltaTime));
   const auto* events = GetOwner().GetComponent<VehicleEvents>();
   const auto changes = eventCursor_.Read(events ? events->GetSnapshot() : VehicleEventSnapshot{});

   // 実際に加速した通知で即座に最大化し、連続発動時も重ねすぎずピークから再開する。
   if (changes.miniTurbo) {
      miniTurboRadialBlurTimeRemaining_ = settings_.miniTurboRadialBlurDuration;
   }

   float miniTurboAmount = settings_.miniTurboRadialBlurDuration > 0.0f
                              ? Saturate(miniTurboRadialBlurTimeRemaining_ / settings_.miniTurboRadialBlurDuration)
                              : 0.0f;
   // 終端ほど緩やかに弱まる二次減衰で、フレームレートに依存せず通常値へ戻す。
   miniTurboAmount *= miniTurboAmount;

   ApplyEffects(miniTurboAmount, true);
}

void VehicleSpeedPostEffectController::ApplyEffects(float miniTurboAmount, bool enabled) {
   // 速度由来の基本係数は共有し、ミニターボの追加ブラーだけを独立して減衰させる。
   GameEngine::SpeedLineParams params{};
   params.center = {0.5f, 0.5f};
   params.intensity = settings_.maxIntensity * effectAmount_;
   params.lineDensity = settings_.lineDensity;
   params.thickness = settings_.thickness;
   params.innerRadius = Lerp(settings_.idleInnerRadius, settings_.activeInnerRadius, effectAmount_);
   params.outerRadius = settings_.outerRadius;
   params.time = time_;
   params.randomSeed = settings_.randomSeed;
   params.flowSpeed = Lerp(settings_.idleFlowSpeed, settings_.activeFlowSpeed, effectAmount_);

   GameEngine::EngineContext::SetSpeedLineParams(params);

   // ごく弱い値では描画パス自体を止め、見えないポストエフェクトの負荷を避ける。
   GameEngine::EngineContext::SetPostProcessEffectEnabled(
      "Speed Line", enabled && effectAmount_ >= std::max(settings_.visibleThreshold, 0.0f));

   GameEngine::RadialBlurParams radialParams{};
   radialParams.center = {0.5f, 0.5f};
   radialParams.strength =
      settings_.radialBlurMaxStrength * effectAmount_ + settings_.miniTurboRadialBlurStrength * miniTurboAmount;
   radialParams.sampleCount = settings_.radialBlurSampleCount;

   GameEngine::EngineContext::SetRadialBlurParams(radialParams);

   // 放射ブラーは別しきい値を持たせ、ラインより遅い立ち上がりも調整可能にする。
   GameEngine::EngineContext::SetPostProcessEffectEnabled("Radial Blur",
      enabled && std::max(effectAmount_, miniTurboAmount) >= std::max(settings_.radialBlurVisibleThreshold, 0.0f));
}

void VehicleSpeedPostEffectController::OnDetach() {
   ApplyNeutralEffect();
}

void VehicleSpeedPostEffectController::OnDisable() {
   ApplyNeutralEffect();
}

void VehicleSpeedPostEffectController::ApplyNeutralEffect() {
   if (!effectWorld_ || !effectWorld_->IsActive()) return;

   effectAmount_ = 0.0f;
   miniTurboRadialBlurTimeRemaining_ = 0.0f;

   // コンポーネントの寿命よりエフェクトスタックの方が長いため、無効化時に共有状態を明示的に戻す。
   // 表示しきい値が0でも描画パスを確実に停止する。
   ApplyEffects(0.0f, false);
}

} // namespace App
