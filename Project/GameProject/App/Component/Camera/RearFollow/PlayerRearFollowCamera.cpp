#include "GameEngine/Framework/EngineContext.h"
#include "GameProject/App/Component/Camera/RearFollow/PlayerRearFollowCamera.h"
#include "GameProject/App/Component/Camera/CameraMath.h"
#include "GameEngine/Scene/Camera/Camera.h"
#include "GameEngine/Scene/Camera/Components/PerlinNoise.h"
#include "GameEngine/Scene/Camera/Core/VirtualCamera.h"
#include "GameEngine/Window/Window.h"
#include <algorithm>
#include <cmath>

#ifdef USE_IMGUI
#include "GameProject/App/Component/Camera/RearFollow/RearCameraDebugView.h"
#endif

namespace App {
using namespace CameraMath;

namespace {
constexpr float kMinimumDriftDistanceScale = 0.5f;
constexpr float kVehicleFramingScreenFraction = 0.95f; ///< 画面端に余白を残すために使用する幅と高さの割合。
}

const bool kRegistered = GameEngine::VirtualCamera::RegisterComponentFactory(
   "PlayerRearFollowCamera", [](GameEngine::VirtualCamera& camera) -> GameEngine::ICinemachineComponent* {
      if (auto* existing = camera.GetComponent<PlayerRearFollowCamera>()) {
         return existing;
      }

      return camera.AddComponent<PlayerRearFollowCamera>();
   });

void PlayerRearFollowCamera::ResetRuntimeState() {
   input_.gravityUp = {0.0f, 1.0f, 0.0f};
   input_.pivotTarget = {0.0f, 0.0f, 0.0f};
   input_.planetCenter = {0.0f, 0.0f, 0.0f};
   input_.followForward = {0.0f, 0.0f, 1.0f};
   input_.airborneMoveForward = {0.0f, 0.0f, 1.0f};
   input_.isAirborne = false;
   input_.landingPredictionValid = false;
   input_.predictedLandingUp = {0.0f, 1.0f, 0.0f};
   input_.predictedLandingBackward = {0.0f, 0.0f, -1.0f};
   input_.predictedLandingContact = {0.0f, 0.0f, 0.0f};
   input_.predictedLandingSeconds = 0.0f;
   input_.playerSpeed = 0.0f;
   input_.driftDistanceScale = 1.0f;
   input_.driftCameraHeightOffset = 0.0f;
   input_.driftLookTargetHeightOffset = 0.0f;
   input_.playerVelocity = {0.0f, 0.0f, 0.0f};
   landingFailureFramingRadius_ = 0.0f;
   landingShakeAmplitude_ = 0.0f;
   framingRetreat_ = 0.0f;

   transition_.Reset(settings_);
   gravity_.Reset(settings_);
   planet_.Reset(settings_);
   direction_.Reset(settings_);
   speed_.Reset(settings_);
   position_.Reset(settings_);
   aim_.Reset(settings_);

   if (auto* owner = GetOwnerCamera()) {
      // 演出側のFOVを初期化した直後にカメラ本体へも反映し、次回更新まで以前の画角が残るのを防ぐ。
      auto state = owner->GetState();
      state.fov = speed_.GetState().currentFov;
      owner->SetState(state);
   }
}

void PlayerRearFollowCamera::SetLandingPrediction(const GameEngine::Vector3& up, const GameEngine::Vector3& backward,
   const GameEngine::Vector3& contactPoint, float secondsToImpact) {
   // 予測方向がほぼゼロの場合は直前の方向を使い、着地への姿勢補間へゼロベクトルを渡さない。
   input_.predictedLandingUp = NormalizeOrFallback(up, input_.predictedLandingUp);
   input_.predictedLandingBackward = NormalizeOrFallback(backward, input_.predictedLandingBackward);
   input_.predictedLandingContact = contactPoint;
   input_.predictedLandingSeconds = std::max(0.0f, secondsToImpact);
   input_.landingPredictionValid = true;
}

void PlayerRearFollowCamera::OnAttach() {
   ResetRuntimeState();
}

void PlayerRearFollowCamera::MutateCameraState(GameEngine::CameraState& state, float deltaTime) {
   // 遷移を先に確定し、同一フレームのUpを方向・位置・注視点へ順に伝える。
   const auto events = transition_.BeginFrame(input_, aim_.GetState().lastLookTargetOffset);
   transition_.UpdatePreLandingBlend(input_, settings_, deltaTime);
   transition_.UpdateAirborneBlend(input_, settings_, deltaTime);
   transition_.UpdatePlayerFramingBlend(input_, settings_, deltaTime);
   transition_.EndFrame(input_.isAirborne);
   const auto oldUp = gravity_.GetState().currentGravityUp;
   const auto up = gravity_.SmoothGravityUp(input_, settings_, transition_.GetState(), aim_.GetState(), deltaTime);
   direction_.TransportWithGravity(oldUp, up);
   planet_.AdvanceTakeoffTimer(input_, settings_, events, direction_.GetState().currentBackward, deltaTime);
   planet_.UpdatePlanetDirectionGuide(input_, settings_, direction_.GetState().currentBackward, deltaTime);
   direction_.BeginLanding(events.justLanded);
   const float planetBlend = planet_.ComputePlanetDirectionBlend(
      input_, settings_, transition_.GetState(), direction_.GetState().currentBackward);
   direction_.UpdateBackwardVector(
      input_, settings_, transition_.GetState(), aim_.GetState(), planet_.GetState(), planetBlend, up, deltaTime);
   const float boostAlpha =
      speed_.UpdateAccelerationEffect(input_, settings_, transition_.GetState(), state, deltaTime);
   const auto eye = position_.Update(input_, settings_, transition_.GetState(), direction_.GetState(),
      speed_.GetState(), aim_.GetState(), state, up, boostAlpha, deltaTime);
   aim_.ApplyLookAt(input_, settings_, transition_.GetState(), transition_.ComputePreLandingGuideBlend(input_),
      direction_.GetState(), state, eye, up, deltaTime);
   KeepFailedLandingInFrame(state, deltaTime);
}

void PlayerRearFollowCamera::SetLandingFailureFraming(
   bool groundedAfterFailure, float vehicleRadius, float shakeAmplitude) {
   landingFailureFramingRadius_ = groundedAfterFailure ? vehicleRadius : 0.0f;
   landingShakeAmplitude_ = shakeAmplitude;

   if (!groundedAfterFailure) {
      // このカメラが選択されていない間の離陸でも、補正を次の着地へ持ち越さない。
      framingRetreat_ = 0.0f;
   }
}

void PlayerRearFollowCamera::KeepFailedLandingInFrame(GameEngine::CameraState& state, float deltaTime) {
   using namespace GameEngine;

   if (input_.isAirborne) {
      framingRetreat_ = 0.0f;
      return;
   }

   if (landingFailureFramingRadius_ <= 0.0f && framingRetreat_ <= 0.0f) return;

   float requiredRetreat = 0.0f;
   auto view = state.GetViewMatrix();

   if (landingFailureFramingRadius_ > 0.0f) {
      const auto* output = EngineContext::GetActiveCamera();
      constexpr float kDefaultAspect = static_cast<float>(Window::kResolutionWidth) / Window::kResolutionHeight;
      const float aspect = output ? output->GetAspectRatio() : kDefaultAspect;
      const auto* owner = GetOwnerCamera();
      const auto* noise = owner ? owner->GetComponent<PerlinNoise>() : nullptr;

      // 後段でシェイクが加わっても収まるよう、揺れている間は移動量の分だけ境界を広げる。
      const float shakePadding = noise && noise->IsEnabled() && noise->IsShaking() ? landingShakeAmplitude_ : 0.0f;
      const float radius = landingFailureFramingRadius_ + shakePadding;
      const Vector3 center = TransformCoordinate(input_.pivotTarget, view);
      const float slopeY = std::tan(state.fov * 0.5f) * kVehicleFramingScreenFraction;
      const float slopeX = slopeY * aspect;

      // 視錐台の各面から車体を囲む球の半径分の距離を確保するために必要な奥行き。
      const float depthX = (std::abs(center.x) + radius * std::hypot(1.0f, slopeX)) / slopeX;
      const float depthY = (std::abs(center.y) + radius * std::hypot(1.0f, slopeY)) / slopeY;
      const float minimumDepth = std::max({depthX, depthY, state.nearClip + radius});
      requiredRetreat = std::max(0.0f, minimumDepth - center.z);
   }

   // 同じ失敗の接地中は、必要な後退距離が減ったときも通常の追従速度で距離を戻す。
   const float blend = ExpSmoothingFactor(settings_.positionLerpSpeed, deltaTime);
   framingRetreat_ = std::max(requiredRetreat, std::lerp(framingRetreat_, requiredRetreat, blend));

   if (framingRetreat_ <= 0.0f) return;

   state.transform.translation -= aim_.GetState().cachedForward * framingRetreat_;
   view.m[3][2] += framingRetreat_;
   state.SetViewMatrix(view);
}

GameEngine::Vector3 PlayerRearFollowCamera::GetCameraUp() const {
   return aim_.GetState().cachedUp;
}

GameEngine::Vector3 PlayerRearFollowCamera::GetCameraRight() const {
   return aim_.GetState().cachedRight;
}

#ifdef USE_IMGUI
void PlayerRearFollowCamera::DrawInspector() {
   bool enabled = IsEnabled();
   auto settings = DescribeSettings();
   RearCameraDebugView::DrawInspector(settings, enabled);
   Configure(settings);
   SetEnabled(enabled);
}
#endif

void PlayerRearFollowCamera::ApplyVehicleFollowInput(const VehicleCameraFollowInput& input) {
   // 最後に接地した惑星を姿勢の基準に保ち、着地候補の法線は着地予測で補間する。
   input_.gravityUp = input.planetSurfaceRadius > 0.0f
                         ? NormalizeOrFallback(input.target - input.planetCenter, input.gravityUp)
                         : input.gravityUp;
   input_.pivotTarget = input.target;
   input_.planetCenter = input.landingPlanetCenter;
   input_.hasLandingPlanet = input.hasLandingPlanet;
   input_.playerSpeed = input.speed;
   input_.autoSpeed = input.autoSpeed;
}

void PlayerRearFollowCamera::ApplyVehicleEffectInput(const VehicleCameraEffectInput& input) {
   input_.driftDistanceScale =
      std::clamp(std::isfinite(input.distanceScale) ? input.distanceScale : 1.0f, kMinimumDriftDistanceScale, 1.0f);
   input_.driftCameraHeightOffset = std::isfinite(input.cameraHeightOffset) ? input.cameraHeightOffset : 0.0f;
   input_.driftLookTargetHeightOffset =
      std::isfinite(input.lookTargetHeightOffset) ? input.lookTargetHeightOffset : 0.0f;
}

} // namespace App
