#include "GameProject/App/Component/Vehicle/VehicleEvents.h"
#include "GameProject/App/Component/Character/CharacterLanding.h"
#include "GameProject/App/Component/Vehicle/VehicleDrift.h"
#include "GameProject/App/Component/Vehicle/VehicleGroundMover.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Utility/Logger.h"

namespace App {

void VehicleEventCursor::Reset(const VehicleEventSnapshot& snapshot) {
   takeoff_ = snapshot.takeoffCount;
   landing_ = snapshot.landingCount;
   miniTurbo_ = snapshot.miniTurboCount;
   driftEnd_ = snapshot.driftEndCount;
}

VehicleEventChanges VehicleEventCursor::Read(const VehicleEventSnapshot& snapshot) {
   const bool landed = snapshot.landingCount > landing_;
   const VehicleEventChanges changes{.tookOff = snapshot.takeoffCount > takeoff_,
      .landed = landed,
      .failedLanding = landed && snapshot.landingResult == LandingResult::Failure,
      .miniTurbo = snapshot.miniTurboCount > miniTurbo_,
      .driftEnded = snapshot.driftEndCount > driftEnd_};

   Reset(snapshot);
   return changes;
}

void VehicleEvents::OnSceneLoaded(GameEngine::SceneWorld&) {
   snapshot_ = {};
   PrepareGameplayFrame();

   if (HasOwner()) {
      RefreshMotionSnapshot(GetOwner().GetComponent<CharacterLanding>());
   }
}

void VehicleEvents::Update(float) {
   if (!HasOwner()) return;

   const auto* landing = GetOwner().GetComponent<CharacterLanding>();
   // 操作後に着地の通知を発行する。同じフレームの再ジャンプも両方の連番に残す。
   if (const auto* contact = landing ? landing->GetLandingThisFrame() : nullptr) {
      PublishLanding(*contact);
   }

   RefreshMotionSnapshot(landing);
}

void VehicleEvents::RefreshMotionSnapshot(const CharacterLanding* landing) {
   const auto* drift = GetOwner().GetComponent<VehicleDrift>();
   const auto* ground = GetOwner().GetComponent<VehicleGroundMover>();
   snapshot_.isGrounded = landing && landing->IsGrounded();
   snapshot_.isAirborne = !snapshot_.isGrounded;
   snapshot_.groundSpeed = ground && ground->IsEnabled() ? ground->GetCurrentSpeed() : 0.0f;
   snapshot_.isDrifting = drift && drift->IsEnabled() && drift->IsDrifting();
   snapshot_.miniTurboReady = drift && drift->CanFireMiniTurbo();
}

void VehicleEvents::PublishTakeoff(const SurfaceContact& contact) {
   snapshot_.takeoffPoint = contact.point;
   snapshot_.takeoffNormal = contact.normal;
   snapshot_.hasTakeoffContact = true;
   snapshot_.isAirborne = true;
   snapshot_.isGrounded = false;
   ++snapshot_.takeoffCount;
   Logger::Trace("Vehicle takeoff", Logger::LogChannel::Game);
}

void VehicleEvents::PublishLanding(const SurfaceContact& contact) {
   snapshot_.landingPoint = contact.point;
   snapshot_.landingNormal = contact.normal;
   snapshot_.hasLandingContact = true;
   snapshot_.landingResult = landingResult_;
   ++snapshot_.landingCount;
   Logger::Trace("Vehicle landed", Logger::LogChannel::Game);
}

void VehicleEvents::PublishDriftEnd(bool miniTurboFired) {
   ++snapshot_.driftEndCount;

   if (miniTurboFired) {
      ++snapshot_.miniTurboCount;
      Logger::Debug("Vehicle mini-turbo fired", Logger::LogChannel::Game);
   }
}

} // namespace App
