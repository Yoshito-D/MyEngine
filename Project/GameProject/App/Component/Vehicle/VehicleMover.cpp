#include "GameProject/App/Component/Vehicle/VehicleMover.h"
#include "GameEngine/Math/Functions/MathConstants.h"
#include "GameProject/App/Component/Gravity/PlanetSwitcher.h"
#include "GameProject/App/Component/Vehicle/VehicleGroundMover.h"
#include "GameProject/App/Component/Vehicle/VehicleAirController.h"
#include "GameProject/App/Component/Vehicle/VehicleLandingAligner.h"
#include "GameProject/App/Component/Vehicle/VehicleLandingBoost.h"
#include "GameProject/App/Component/Vehicle/VehicleDrift.h"
#include "GameProject/App/Component/Vehicle/VehicleEvents.h"
#include "GameProject/App/Component/Gravity/GravityBody.h"
#include "GameEngine/Object/Component/Base/TransformComponent.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Math/Functions/QuaternionOperations.h"
#include <cmath>
#include <numbers>
#include "GameEngine/Utility/Logger.h"

#ifdef USE_IMGUI
#include "GameEngine/Editor/ImGui/ImGuiManager.h"
#endif

using namespace GameEngine;

namespace App {

// ================================================================
// 公開設定
// ================================================================

Quaternion VehicleMover::AlignToGravity(const Quaternion& rotation, const Vector3& gravityUp, float deltaTime) {

   const auto* switcher = GetOwner().GetComponent<PlanetSwitcher>();
   if (switcher && switcher->HasPendingPlanetChange()) {
      return rotation;
   }

   // 現在Upと目標Upを正規化
   Vector3 current = orientationUp_.Normalize();
   Vector3 target = gravityUp.Normalize();

   if (current.LengthSquared() < 1e-8f) {
      current = Vector3{0.0f, 1.0f, 0.0f};
      orientationUp_ = current;
   }

   if (target.LengthSquared() < 1e-8f) {
      target = Vector3{0.0f, 1.0f, 0.0f};
   }

   // 方向差が小さい場合は補間不要
   float dot = current.Dot(target);

   if (dot > 0.9999f) {

      return rotation;
   }

   // ほぼ逆向きの場合は180度回転の特別処理
   if (dot < -0.9999f) {
      Vector3 axis = Vector3{1.0f, 0.0f, 0.0f}.Cross(current);

      if (axis.LengthSquared() < 1e-6f) {
         axis = Vector3{0.0f, 1.0f, 0.0f}.Cross(current);
      }

      if (axis.LengthSquared() < 1e-6f) {
         axis = Vector3{0.0f, 0.0f, 1.0f}.Cross(current);
      }

      if (axis.LengthSquared() < 1e-6f) {

         return rotation;
      }

      axis = axis.Normalize();
      Quaternion rotDelta = MakeRotateAxisAngleQuaternion(axis, MathConstants::kPi);
      Quaternion cur = rotation;
      orientationUp_ = target;
      return (rotDelta * cur).Normalize();
   }

   // 回転軸を求める
   Vector3 rotAxis = current.Cross(target);

   if (rotAxis.LengthSquared() < 1e-6f) {

      return rotation;
   }

   rotAxis = rotAxis.Normalize();

   // 角度差を算出
   float angle = std::acos(std::clamp(dot, -1.0f, 1.0f));

   if (std::abs(angle) < 1e-6f) {

      return rotation;
   }

   // 適用した回転と同じだけ基準Upを回し、次フレームの回転量に食い違いを持ち越さない。
   const float response = -std::expm1(-gravityAlignmentSpeed_ * std::max(deltaTime, 0.0f));
   const Quaternion rotationDelta = MakeRotateAxisAngleQuaternion(rotAxis, angle * response);
   orientationUp_ = RotateVector(current, rotationDelta).Normalize();
   return (rotationDelta * rotation).Normalize();
}

void VehicleMover::ApplyMovement(float steerInput, float rollInput, float pitchInput, bool driftInput, bool isGrounded,
   bool landedThisFrame, const Vector3& gravityUp, float deltaTime) {
   if (!HasOwner() || !IsEnabled()) return;

   auto* transform = GetOwner().GetComponent<TransformComponent>();

   if (!transform) return;

   // 着地で開始するタイマーを同フレームに消費せず、地上とドリフトで同じ禁止状態を使う。
   // 空中でも時間を進め、ジャンプによって禁止時間が延びないようにする。
   auto* groundMover = GetOwner().GetComponent<VehicleGroundMover>();

   const bool groundEnabled = groundMover && groundMover->IsEnabled();

   if (groundEnabled && !landedThisFrame) {
      groundMover->AdvanceAccelerationBlock(deltaTime);
   }

   // 現在フレームの回転クォータニオンを取得する。
   // 着地時の目標回転生成 (BuildAlignTargetRotation) と
   // 各サブコンポーネントへの転送のために必要。
   const auto currentRotation = GetOwner().GetWorldRotation();

   Quaternion rotation = AlignToGravity(currentRotation, gravityUp, deltaTime);

   // ----------------------------------------------------------------
   // 接地中 / 空中 の分岐
   // 同一フレームで両方を動かすことはない（着地した瞬間から接地処理を使う）。
   // ----------------------------------------------------------------
   if (isGrounded) {
      auto* drift = GetOwner().GetComponent<VehicleDrift>();
      const bool driftEnabled = drift && drift->IsEnabled();

      if (groundEnabled) {
         // ドリフト中はステアリング感度を driftSteerMult 倍にする。
         // これにより、ドリフト中に向きの細かい調整がしやすくなる。
         const float effectiveSteer = driftEnabled ? drift->CalculateSteeringInput(steerInput) : steerInput;
         rotation = groundMover->Apply(effectiveSteer, gravityUp, deltaTime, rotation);

         // Inspectorで走行方向を確認できるよう、最後に地上走行へ適用した方向を保持する。
         lastMoveDirection_ = groundMover->GetFlatForward();
      }

      // ドリフトコンポーネントへステア・ドリフト入力を転送する。
      // VehicleDrift は速度横滑りや状態管理を担当しており、
      // 毎フレーム Apply() を呼ぶことで内部タイマーが正しく動作する。
      if (driftEnabled) {
         const auto result = drift->Apply(driftInput, steerInput, gravityUp, deltaTime);

         if (result.ended) {
            if (auto* events = GetOwner().GetComponent<VehicleEvents>()) {
               events->PublishDriftEnd(result.miniTurboFired);
            }
         }
      }
   } else {
      // 空中では地上操舵を使わず、専用の roll/pitch 入力だけを姿勢へ反映する。
      // ドリフトは接地中のみ有効なので空中では呼ばない。
      auto* air = GetOwner().GetComponent<VehicleAirController>();

      if (air && air->IsEnabled()) {
         rotation = air->Apply(rollInput, pitchInput, deltaTime, rotation);
      }
   }
   if (isGrounded) {
      auto* aligner = GetOwner().GetComponent<VehicleLandingAligner>();
      if (aligner && aligner->IsEnabled()) {
         aligner->Evaluate(deltaTime, rotation);
      }
      orientationUp_ = RotateVector({0.0f, 1.0f, 0.0f}, rotation);
   }

   // 地上操舵・空中入力・着地補間を選択した後、車体姿勢はここで一度だけ適用する。
   auto pose = transform->GetLocalPose();
   const auto* parent = GetOwner().GetParent();
   pose.SetRotationQuaternion(parent ? parent->GetWorldRotation().Inverse() * rotation : rotation);
   transform->ApplyLocalPose(pose);
}

// ================================================================
// 内部設定
// ================================================================

LandingResult VehicleMover::ResolveLanding(const Vector3& gravityUp) {
   const auto rotation = GetOwner().GetWorldRotation();
   auto result = LandingResult::Normal;
   if (auto* boost = GetOwner().GetComponent<VehicleLandingBoost>(); boost && boost->IsEnabled()) {
      result = boost->TryBoost(RotateVector({0.0f, 1.0f, 0.0f}, rotation), gravityUp);
   }
   ResetAirAngularVelocity();
   NotifyLandingAligner(rotation, gravityUp);
   return result;
}

void VehicleMover::ResetAirAngularVelocity() {
   // 空中で蓄積した roll/pitch 角速度を着地時にゼロに戻す。
   // リセットしないと着地後も慣性で回転し続けてしまう。
   auto* air = GetOwner().GetComponent<VehicleAirController>();

   if (air && air->IsEnabled()) {
      air->ResetAngularVelocity();
   }
}

void VehicleMover::NotifyLandingAligner(const Quaternion& currentRotation, const Vector3& gravityUp) {
   auto* aligner = GetOwner().GetComponent<VehicleLandingAligner>();

   if (!aligner || !aligner->IsEnabled()) return;

   // 目標回転（gravityUp に正立した姿勢）を生成してから
   // BeginAlign() で Slerp 補間を開始する。
   // 最終姿勢の選択時に、地上操舵の候補より着地補間の候補を優先する。
   Quaternion targetRot = BuildAlignTargetRotation(currentRotation, gravityUp);
   aligner->BeginAlign(currentRotation, targetRot);
}

Quaternion VehicleMover::BuildAlignTargetRotation(const Quaternion& currentRotation, const Vector3& gravityUp) const {
   // ---- ステップ 1: 前方ベクトルを重力平面に投影する ----
   // 現在の回転から localForward（車の前方向）を取り出す。
   Vector3 localForward = RotateVector({0.0f, 0.0f, 1.0f}, currentRotation);

   // gravityUp とほぼ平行な場合（真上・真下から着地）は投影長がゼロになるため
   // フォールバックとして別方向を使ってゼロ除算を避ける。
   Vector3 fwdFlat = localForward - gravityUp * gravityUp.Dot(localForward);
   float fwdLen = fwdFlat.Length();

   if (fwdLen < 1e-4f) {
      Vector3 tmp = (std::abs(gravityUp.x) < 0.9f) ? Vector3{1, 0, 0} : Vector3{0, 0, 1};
      fwdFlat = tmp - gravityUp * gravityUp.Dot(tmp);
      fwdLen = fwdFlat.Length();
   }

   fwdFlat = fwdFlat * (1.0f / fwdLen);

   // 共通の基底変換を使い、地上姿勢と着地姿勢の計算規則を揃える。
   return LookRotation(fwdFlat, gravityUp);
}

// ================================================================
// ImGui / シリアライズ
// ================================================================

#ifdef USE_IMGUI
void VehicleMover::DrawInspector() {
   auto tr = GameEngine::LocalizeEditorText;
   const std::string header = GameEngine::MakeObjectComponentHeaderLabel(kTypeName);

   if (!ImGui::CollapsingHeader(header.c_str())) return;

   ImGui::Separator();
   ImGui::DragFloat(
      tr("重力姿勢追従速度 (1/s)", "Gravity Alignment Speed (1/s)"), &gravityAlignmentSpeed_, 0.1f, 0.0f, 100.0f);
   ImGui::Text("%s",
      tr("コーディネーター: サブコンポーネントへ処理を委譲します。", "Coordinator: delegates to sub-components."));
   ImGui::Text("%s: (%.2f, %.2f, %.2f)", tr("最後の移動方向", "Last Move Direction"), lastMoveDirection_.x,
      lastMoveDirection_.y, lastMoveDirection_.z);
}
#endif

nlohmann::json VehicleMover::GetSharedParameters() const {
   return Serialize();
}

void VehicleMover::ApplySharedParameters(const nlohmann::json& data) {
   Deserialize(data);
}

nlohmann::json VehicleMover::Serialize() const {
   return nlohmann::json{{"gravityAlignmentSpeed", gravityAlignmentSpeed_}};
}

void VehicleMover::Deserialize(const nlohmann::json& data) {
   const float speed = data.contains("gravityAlignmentSpeed") && data.at("gravityAlignmentSpeed").is_number()
                          ? data.at("gravityAlignmentSpeed").get<float>()
                          : gravityAlignmentSpeed_;
   gravityAlignmentSpeed_ = std::isfinite(speed) ? std::max(0.0f, speed) : 5.0f;
}

} // namespace App
