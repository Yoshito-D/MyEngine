#include "GameProject/App/Component/Camera/RearFollow/RearCameraSpeedEffects.h"
#include <utility>
#include <cstdint>
#include "GameProject/App/Component/Camera/CameraMath.h"

namespace App {
using namespace CameraMath;

namespace {
// 旧ターボ係数が最大になっていた速度差を統合後も基準として使う。
constexpr float kSpeedDeltaForMaxKick = 5.0f;
}

/// @brief 通常FOVと演出による追加FOVを合成し state.fov へ反映する
/// @details 通常FOVの編集は直接反映し、速度・空中演出の追加量だけを補間する。
///          加えて、boostAlpha を返すことで距離ブースト（ComputeEye）と
///          同じ速度スケールを共有できるようにする。
/// @return boostAlpha [0, 1]（加速の強さ。距離ブーストにも流用）
float RearCameraSpeedEffects::UpdateAccelerationEffect(const RearCameraInput& input, const RearCameraSettings& settings,
   const RearCameraTransitionState& transition, GameEngine::CameraState& state, float deltaTime) {
   // 速度が [settings.speedBoostThreshold, settings.speedBoostMax] の範囲にどれだけ入っているかを正規化する
   float speedRange = settings.speedBoostMax - settings.speedBoostThreshold;
   float boostAlpha = 0.0f;

   if (speedRange > 1e-4f) {
      boostAlpha = std::clamp((input.playerSpeed - settings.speedBoostThreshold) / speedRange, 0.0f, 1.0f);
   }

   const float speedDelta = state_.spring.SampleKickDelta(input.playerSpeed, input.autoSpeed);

   if (speedDelta != 0.0f) {
      // 同じ速度差へ係数とターボ量を二重加算せず、最大キック量だけで強さを決める。
      const float kickAlpha = std::clamp(std::abs(speedDelta) / kSpeedDeltaForMaxKick, 0.0f, 1.0f);
      const float signedStiffness = speedDelta > 0.0f ? settings.springStiffness : -settings.springStiffness;
      const std::pair<float, float*> impulses[] = {
         {settings.speedChangeFovKickMax, &state_.spring.fovVelocity},
         {settings.speedChangeDistanceKickMax, &state_.spring.distanceVelocity},
      };

      for (const auto& [maximum, velocity] : impulses) {
         *velocity += kickAlpha * std::max(0.0f, maximum) * signedStiffness;
      }
   }

   state_.spring.Step(settings.springStiffness, settings.springDamping, deltaTime);

   // 通常FOVは直接使い、速度比例ブースト・空中ブースト・Springキックだけを補間する。
   float baseFov = ClampCameraFov(settings.fovDefault);
   float targetFovOffset = std::max(0.0f, settings.fovBoostMax) * boostAlpha +
                           std::max(0.0f, settings.airborneFovOffset) * transition.currentAirborneBlend +
                           state_.spring.fovOffset;
   targetFovOffset = ClampCameraFov(baseFov + targetFovOffset) - baseFov;

   // 基準値の編集を遅い演出補間に混ぜず、演出の履歴を保ったまま次の更新で画角へ反映する。
   if (!std::isfinite(state_.currentFovOffset)) {
      state_.currentFovOffset = 0.0f;
   }

   float t = ExpSmoothingFactor(settings.fovLerpSpeed, deltaTime);
   state_.currentFovOffset += (targetFovOffset - state_.currentFovOffset) * t;
   state_.currentFov = ClampCameraFov(baseFov + state_.currentFovOffset);
   state.fov = state_.currentFov;

   return boostAlpha;
}

void RearCameraSpeedEffects::Reset(const RearCameraSettings& settings) {
   state_.currentFov = ClampCameraFov(settings.fovDefault);
   state_.currentFovOffset = 0.0f;
   state_.spring = {};
}

} // namespace App
