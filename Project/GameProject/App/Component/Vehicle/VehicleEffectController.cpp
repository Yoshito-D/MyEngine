#include "GameProject/App/Component/Vehicle/VehicleEffectController.h"
#include "GameEngine/Editor/ParameterAssetEditor.h"
#include "GameEngine/Object/Component/Effects/ParticleEmitterComponent.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Utility/JsonValue.h"
#include "GameEngine/Utility/Logger.h"
#include "GameProject/App/Component/Gravity/MotionStop.h"
#include "GameProject/App/Component/Vehicle/VehicleGroundMover.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

#ifdef USE_IMGUI
#include "GameEngine/Editor/ImGui/ImGuiManager.h"
#endif

namespace App {
namespace {
enum class Playback {
   Continuous,
   EmissionOnly,
   Event,
   TurboFlame,
   LandingFailure,
   External
};
enum class ContactUse {
   None,
   WhenAvailable,
   Required
};

struct EffectDefinition {
   VehicleEffectRole role;
   const char* name;
   Playback playback;
   bool VehicleEventChanges::* event = nullptr;
   ContactUse contact = ContactUse::None;
   bool usesDrift = false;
};

constexpr EffectDefinition kEffects[] = {
   {.role = VehicleEffectRole::DriftDust, .name = "DriftDust", .playback = Playback::Continuous, .usesDrift = true},
   {.role = VehicleEffectRole::TurboReady, .name = "TurboReady", .playback = Playback::EmissionOnly},
   {.role = VehicleEffectRole::TurboBurst,
      .name = "TurboBurst",
      .playback = Playback::Event,
      .event = &VehicleEventChanges::miniTurbo},
   {.role = VehicleEffectRole::TurboFlame, .name = "TurboFlame", .playback = Playback::TurboFlame},
   {.role = VehicleEffectRole::Landing,
      .name = "Landing",
      .playback = Playback::Event,
      .event = &VehicleEventChanges::landed,
      .contact = ContactUse::WhenAvailable},
   {.role = VehicleEffectRole::LandingFailure, .name = "LandingFailure", .playback = Playback::LandingFailure},
   {.role = VehicleEffectRole::LandingExplosion,
      .name = "LandingExplosion",
      .playback = Playback::Event,
      .event = &VehicleEventChanges::failedLanding,
      .contact = ContactUse::Required},
   {.role = VehicleEffectRole::Jump,
      .name = "Jump",
      .playback = Playback::Event,
      .event = &VehicleEventChanges::tookOff},
   {.role = VehicleEffectRole::LandingDebris,
      .name = "LandingDebris",
      .playback = Playback::Event,
      .event = &VehicleEventChanges::landed,
      .contact = ContactUse::Required},
   {.role = VehicleEffectRole::JumpDebris,
      .name = "JumpDebris",
      .playback = Playback::Event,
      .event = &VehicleEventChanges::tookOff,
      .contact = ContactUse::Required},
   {.role = VehicleEffectRole::DriveDust, .name = "DriveDust", .playback = Playback::Continuous},
   {.role = VehicleEffectRole::DriveDebris, .name = "DriveDebris", .playback = Playback::Continuous},
   {.role = VehicleEffectRole::FlightSmoke, .name = "FlightSmoke", .playback = Playback::External},
};

// 添字と役割のずれや通知の指定漏れを、プレイ中に別の演出が出る前に検出する。
static_assert(std::size(kEffects) == static_cast<size_t>(VehicleEffectRole::Count));
static_assert([] {
   for (size_t index = 0; index < std::size(kEffects); ++index) {
      const auto& effect = kEffects[index];

      if (static_cast<size_t>(effect.role) != index || (effect.playback == Playback::Event && !effect.event)) {
         return false;
      }
   }

   return true;
}());

constexpr auto kRoleNames = [] {
   std::array<const char*, std::size(kEffects)> names{};
   std::ranges::transform(kEffects, names.begin(), &EffectDefinition::name);
   return names;
}();

constexpr float kContactEffectLift = 0.08f;   ///< 地表との交差を抑える発生点の持ち上げ量（m）。
constexpr float kDriveEffectsMinSpeed = 1.0f; ///< 停止付近での放出を抑える最低走行速度（m/s）。

GameEngine::Quaternion AlignUpToNormal(const GameEngine::Vector3& normal) {
   const GameEngine::Vector3 localUp{0.0f, 1.0f, 0.0f};
   const auto surfaceNormal = normal.Normalize();
   const float dot = localUp.Dot(surfaceNormal);

   // 真下だけは回転軸が一意に決まらないため、X軸周りの180度回転を使う。
   if (dot < -0.9999f) {
      return {1.0f, 0.0f, 0.0f, 0.0f};
   }

   const auto axis = localUp.Cross(surfaceNormal);
   return GameEngine::Quaternion{axis.x, axis.y, axis.z, 1.0f + dot}.Normalize();
}

void UpdateTurboFlame(GameEngine::ParticleEmitterComponent& emitter, std::int32_t slot, bool grounded, bool miniTurbo) {
   if (!grounded) {
      // 空中へ移った時点で既存粒子も消し、車体に追従して見え続けるのを防ぐ。
      emitter.EnableEmission(slot, false);

      if (emitter.IsPlaying(slot) || emitter.HasLivingParticles(slot)) {
         emitter.Stop(slot);
      }
   } else if (miniTurbo) {
      emitter.EnableEmission(slot, true);
      emitter.Play(slot);
   }
}

void UpdateFailureSmoke(
   GameEngine::ParticleEmitterComponent& emitter, std::int32_t slot, bool accelerationBlocked, bool failedLanding) {
   if (!emitter.IsEnabled()) return;

   const bool playing = emitter.IsPlaying(slot);

   if (accelerationBlocked && (failedLanding || !playing)) {
      // 故障を示す煙の発生元は車体に追従させ、地面に残る着地の土煙と区別する。
      emitter.EnableEmission(slot, true);
      emitter.Play(slot);
      return;
   }

   if (!playing) return;

   if (!accelerationBlocked) {
      // 加速が戻ったら新規放出を止め、残った煙が消えてからループを停止する。
      emitter.EnableEmission(slot, false);

      if (!emitter.HasLivingParticles(slot)) {
         emitter.Stop(slot);
         return;
      }
   }

   emitter.Resume(slot);
}

void PlayEventEffect(GameEngine::ParticleEmitterComponent& emitter, std::int32_t slot, const EffectDefinition& effect,
   const VehicleEventSnapshot& snapshot, const GameEngine::Vector3& scale) {
   if (effect.contact != ContactUse::None) {
      const bool isTakeoff = effect.event == &VehicleEventChanges::tookOff;
      const bool hasContact = isTakeoff ? snapshot.hasTakeoffContact : snapshot.hasLandingContact;

      // 岩は専用の陰影入りテクスチャを使い、接触点が確定したときだけ地表から放出する。
      if (!hasContact && effect.contact == ContactUse::Required) return;

      if (hasContact) {
         // 車体中心ではなく、踏み切り・着地の確定済み接触点と法線へ演出を配置する。
         const auto& point = isTakeoff ? snapshot.takeoffPoint : snapshot.landingPoint;
         const auto& normal = isTakeoff ? snapshot.takeoffNormal : snapshot.landingNormal;
         emitter.SetSlotWorldTransform(slot, point + normal * kContactEffectLift, AlignUpToNormal(normal), scale);
      }
   }

   // 接触点を使わない砂埃は上昇する車体を発生元とし、放出済みの粒子は空中へ残す。
   emitter.Play(slot);
}
} // namespace

void VehicleEffectController::OnSceneLoaded(GameEngine::SceneWorld&) {
   OnEnable();

   if (HasOwner()) {
      flightEffects_.StopSmoke(GetOwner().GetComponent<GameEngine::ParticleEmitterComponent>());
   }
}

void VehicleEffectController::OnEnable() {
   const auto* events = HasOwner() ? GetOwner().GetComponent<VehicleEvents>() : nullptr;
   eventCursor_.Reset(events ? events->GetSnapshot() : VehicleEventSnapshot{});
   wasDriftDustActive_ = false;
   wasDriveEffectsActive_ = false;
}

void VehicleEffectController::OnDisable() {
   if (!HasOwner()) return;

   auto* emitter = GetOwner().GetComponent<GameEngine::ParticleEmitterComponent>();
   flightEffects_.Update(GetOwner(), emitter, bindings_, false, useFlightTrail_);

   if (!emitter) return;

   for (const auto& binding : bindings_) {
      const auto playback = kEffects[static_cast<size_t>(binding.role)].playback;
      const bool stop = playback == Playback::TurboFlame || playback == Playback::LandingFailure;

      if (stop || playback == Playback::Continuous || playback == Playback::EmissionOnly) {
         emitter->EnableEmission(binding.slot, false);
      }

      if (stop) {
         emitter->Stop(binding.slot);
      }
   }
}

void VehicleEffectController::Update(float) {
   if (!HasOwner()) return;

   const auto* events = GetOwner().GetComponent<VehicleEvents>();
   // ゴールや説明中は停止直前の速度やドリフト状態が残るため、演出には停止状態を渡す。
   const bool stopped = IsMotionStopped(GetOwner());
   static constexpr VehicleEventSnapshot kIdle{};
   const auto& snapshot = events && !stopped ? events->GetSnapshot() : kIdle;
   const bool isAirborne = events && events->IsEnabled() && snapshot.isAirborne;
   auto* emitter = GetOwner().GetComponent<GameEngine::ParticleEmitterComponent>();
   flightEffects_.Update(GetOwner(), emitter, bindings_, isAirborne, useFlightTrail_);

   if (!emitter || !events) return;

   // 停止中の通知も既読にして、再開時に単発演出を遅れて再生しない。
   const auto received = eventCursor_.Read(events->GetSnapshot());
   const auto changes = stopped ? VehicleEventChanges{} : received;

   const bool driftDustActive = snapshot.isDrifting && snapshot.isGrounded;
   const bool driveEffectsActive = snapshot.isGrounded && std::abs(snapshot.groundSpeed) > kDriveEffectsMinSpeed;
   const auto* groundMover = GetOwner().GetComponent<VehicleGroundMover>();
   const bool accelerationBlocked =
      !stopped && groundMover && groundMover->IsEnabled() && groundMover->IsAccelerationBlocked();

   for (const auto& binding : bindings_) {
      const auto* slot = emitter->DescribeSlot(binding.slot);

      if (!slot) {
         continue;
      }

      const auto& effect = kEffects[static_cast<size_t>(binding.role)];

      switch (effect.playback) {
         case Playback::External:
            break;
         case Playback::Continuous: {
            const bool active = effect.usesDrift ? driftDustActive : driveEffectsActive;
            const bool wasActive = effect.usesDrift ? wasDriftDustActive_ : wasDriveEffectsActive_;
            emitter->EnableEmission(binding.slot, active);

            if (active && (!wasActive || changes.landed || !emitter->IsPlaying(binding.slot))) {
               // 開始バーストを出し、空中・停止中の距離履歴を次の放出へ持ち越さない。
               emitter->Play(binding.slot);
            }
            break;
         }
         case Playback::EmissionOnly:
            emitter->EnableEmission(binding.slot, snapshot.miniTurboReady && !snapshot.isAirborne);
            break;
         case Playback::TurboFlame:
            UpdateTurboFlame(*emitter, binding.slot, snapshot.isGrounded, changes.miniTurbo);
            break;
         case Playback::LandingFailure:
            UpdateFailureSmoke(*emitter, binding.slot, accelerationBlocked, changes.failedLanding);
            break;
         case Playback::Event:
            if (changes.*effect.event) {
               PlayEventEffect(*emitter, binding.slot, effect, snapshot, slot->attachConfig.scaleOffset);
            }

            break;
      }
   }

   wasDriftDustActive_ = driftDustActive;
   wasDriveEffectsActive_ = driveEffectsActive;
}

nlohmann::json VehicleEffectController::Serialize() const {
   auto bindings = nlohmann::json::array();

   for (const auto& binding : bindings_) {
      bindings.push_back({{"role", kRoleNames[static_cast<size_t>(binding.role)]}, {"slot", binding.slot}});
   }

   return {{"bindings", std::move(bindings)}, {"useFlightTrail", useFlightTrail_}};
}

void VehicleEffectController::Deserialize(const nlohmann::json& data) {
   ApplySharedParameters(data);
}

void VehicleEffectController::ApplySharedParameters(const nlohmann::json& data) {
   if (!data.is_object()) {
      Logger::Fail("VehicleEffectController settings must be a JSON object", Logger::LogChannel::Game);
   }

   const bool useFlightTrail = GameEngine::JsonValue::ReadBool(data, "useFlightTrail", useFlightTrail_);

   if (const auto entries = data.find("bindings"); entries != data.end()) {
      if (!entries->is_array()) {
         Logger::Fail("VehicleEffectController.bindings must be an array", Logger::LogChannel::Game);
      }

      std::vector<VehicleEffectBinding> parsed;
      parsed.reserve(entries->size());

      for (const auto& entry : *entries) {
         if (!entry.is_object() || !entry.contains("role") || !entry.at("role").is_string() ||
             !entry.contains("slot") || !entry.at("slot").is_number_integer()) {
            Logger::Fail(
               "VehicleEffectController.bindings: expected a role and integer slot", Logger::LogChannel::Game);
         }

         const auto roleName = entry.at("role").get<std::string>();
         const auto role = std::find(kRoleNames.begin(), kRoleNames.end(), roleName);
         const auto& slot = entry.at("slot");

         if (role == kRoleNames.end() || (!slot.is_number_unsigned() && slot.get<std::int64_t>() < 0) ||
             slot.get<std::uint64_t>() > std::numeric_limits<std::int32_t>::max()) {
            Logger::Fail("Invalid VehicleEffectController.bindings entry: " + entry.dump(), Logger::LogChannel::Game);
         }

         const VehicleEffectBinding binding{
            static_cast<VehicleEffectRole>(std::distance(kRoleNames.begin(), role)), slot.get<std::int32_t>()};

         if (std::find(parsed.begin(), parsed.end(), binding) == parsed.end()) {
            parsed.push_back(binding);
         }
      }

      bindings_ = std::move(parsed);
   }

   useFlightTrail_ = useFlightTrail;
}

#ifdef USE_IMGUI
void VehicleEffectController::DrawInspector() {
   const std::string header = GameEngine::MakeObjectComponentHeaderLabel(kTypeName);

   if (!GameEngine::DrawParameterInspectorHeader(header.c_str())) return;

   ImGui::Checkbox(
      GameEngine::LocalizeEditorText("飛行演出をトレイルにする", "Use Trail for Flight"), &useFlightTrail_);

   for (size_t index = 0; index < bindings_.size(); ++index) {
      auto& binding = bindings_[index];
      ImGui::PushID(static_cast<std::int32_t>(index));
      auto role = static_cast<std::int32_t>(binding.role);

      if (ImGui::Combo("Role", &role, kRoleNames.data(), static_cast<std::int32_t>(kRoleNames.size()))) {
         binding.role = static_cast<VehicleEffectRole>(role);
      }

      ImGui::InputInt("Emitter Slot", &binding.slot);
      binding.slot = std::max(binding.slot, std::int32_t{0});
      const bool remove = ImGui::SmallButton("Remove");
      ImGui::PopID();

      if (remove) {
         bindings_.erase(bindings_.begin() + index);
         break;
      }
   }

   if (ImGui::Button("Add Effect Binding")) {
      bindings_.push_back({});
   }
}
#endif

} // namespace App
