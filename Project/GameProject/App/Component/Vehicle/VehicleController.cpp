#include "GameProject/App/Component/Vehicle/VehicleController.h"
#include "GameEngine/Object/Object.h"
#include "GameProject/App/Component/Character/CharacterJump.h"
#include "GameProject/App/Component/Character/CharacterLanding.h"
#include "GameProject/App/Component/Gravity/GravityBody.h"
#include "GameProject/App/Component/Vehicle/VehicleDrift.h"
#include "GameProject/App/Component/Vehicle/VehicleEvents.h"
#include "GameProject/App/Component/Vehicle/VehicleInputComponent.h"
#include "GameProject/App/Component/Vehicle/VehicleMover.h"

#ifdef USE_IMGUI
#include "GameEngine/Editor/ImGui/ImGuiManager.h"
#endif

using namespace GameEngine;

namespace App {

void VehicleController::SetMotionStopped(const void* requester, bool stopped) {
   if (!stopped) {
      stopRequests_.erase(requester);
      return;
   }

   const bool wasStopped = IsMotionStopped();
   stopRequests_.insert(requester);
   if (!wasStopped && HasOwner()) {
      if (auto* body = GetOwner().GetComponent<GravityBody>()) {
         body->StopMotion();
      }
   }
}

void VehicleController::Update(float deltaTime) {
   if (!HasOwner() || !CanControl()) return;

   // Inspectorで依存Componentが削除・再追加されるため、利用する更新ごとに解決する。
   auto& owner = GetOwner();
   const auto* input = owner.GetComponent<VehicleInputComponent>();
   const auto* landing = owner.GetComponent<CharacterLanding>();
   const auto* landingContact = landing ? landing->GetLandingThisFrame() : nullptr;
   auto* mover = owner.GetComponent<VehicleMover>();
   auto* events = owner.GetComponent<VehicleEvents>();
   const bool canMove = mover && mover->IsEnabled();
   const bool canPublish = events && events->IsEnabled();

   // 再ジャンプや地上の速度更新より先に、着地の速度補正と姿勢の目標を確定する。
   if (landingContact && canMove) {
      const auto result = mover->ResolveLanding(landingContact->normal);

      if (canPublish) {
         events->SetLandingResult(result);
      }
   }

   // ジャンプ入力
   if (auto* jump = owner.GetComponent<CharacterJump>(); jump && jump->IsEnabled() && input && input->IsJumpTriggered()) {
      if (const auto contact = jump->Jump()) {
         if (auto* drift = owner.GetComponent<VehicleDrift>()) {
            drift->ResetMiniTurboCharge();
         }

         if (canPublish) {
            events->PublishTakeoff(*contact);
         }
      }
   }

   // 移動・姿勢入力を VehicleMover へ委譲
   if (canMove) {
      // 現在の重力Upを取得（無ければワールドUp）
      const auto* gravityBody = owner.GetComponent<GravityBody>();
      const Vector3 gravityUp = gravityBody && gravityBody->IsEnabled()
                                   ? gravityBody->GetTargetUpVector()
                                   : Vector3{0.0f, 1.0f, 0.0f};
      const float steerInput = input ? input->GetSteerInput() : 0.0f;
      const float rollInput = input ? input->GetRollInput() : 0.0f;
      const float pitchInput = input ? input->GetPitchInput() : 0.0f;
      const bool driftInput = input && input->IsDriftHeld();
      // 同じフレームに離陸した場合は、地上の操舵やドリフトを適用しない。
      const bool isGrounded = landing && landing->IsGrounded();
      mover->ApplyMovement(steerInput, rollInput, pitchInput, driftInput, isGrounded, landingContact != nullptr,
         gravityUp, deltaTime);
   }
}

#ifdef USE_IMGUI
void VehicleController::DrawInspector() {
   auto tr = GameEngine::LocalizeEditorText;
   const std::string header = GameEngine::MakeObjectComponentHeaderLabel(kTypeName);

   if (!ImGui::CollapsingHeader(header.c_str())) return;

   ImGui::Separator();
   ImGui::TextUnformatted(
      tr("入力は VehicleInputComponent から取得します", "Input is provided by VehicleInputComponent"));
}
#endif

nlohmann::json VehicleController::Serialize() const {
   return nlohmann::json::object();
}

void VehicleController::Deserialize(const nlohmann::json& data) {
   (void)data;
}

} // namespace App
