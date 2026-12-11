#include "GameProject/App/Component/Vehicle/VehicleInputComponent.h"

#include "GameEngine/Utility/Logger.h"
#include "GameEngine/Object/Object.h"
#include "GameProject/App/Component/Vehicle/VehicleDrift.h"
#include "GameProject/App/Component/Gravity/MotionStop.h"
#include <cstdint>

#include "GameEngine/Input/InputActionService.h"
#include "GameEngine/Framework/EngineContext.h"
#include <algorithm>

#ifdef USE_IMGUI
#include "GameEngine/Editor/ImGui/ImGuiManager.h"
#endif

namespace App {
namespace {

constexpr const char* kGameplayActionMap = "Gameplay";
constexpr const char* kSteerAction = "Vehicle.Steer";
constexpr const char* kPitchAction = "Vehicle.Pitch";
constexpr const char* kRollAction = "Vehicle.Roll";
constexpr const char* kJumpAction = "Vehicle.Jump";
constexpr const char* kDriftAction = "Vehicle.Drift";
constexpr const char* kCameraLookAction = "Camera.Look";
constexpr const char* kNextCameraAction = "Camera.Next";
constexpr const char* kUiActionMap = "UI";
constexpr const char* kConfirmAction = "UI.Confirm";

} // namespace

GameEngine::InputPrompt VehicleControlLabels::DriftPrompt() const {
   using GameEngine::FormatInputPrompt;
   auto prompt = FormatInputPrompt(steer, usesDriftButton ? "旋回" : "ドリフト");

   if (usesDriftButton) {
      prompt.AppendLine(FormatInputPrompt(drift, "ドリフト"));
   }

   return prompt;
}

GameEngine::InputPrompt VehicleControlLabels::JumpPrompt() const {
   return GameEngine::FormatInputPrompt(jump, "ジャンプ");
}

GameEngine::InputPrompt VehicleControlLabels::GroundPrompts() const {
   auto prompt = DriftPrompt();
   prompt.AppendLine(JumpPrompt());
   return prompt;
}

GameEngine::InputPrompt VehicleControlLabels::AirPrompts() const {
   auto prompt = GameEngine::FormatInputPrompt(pitch, "ピッチ");
   prompt.AppendLine(GameEngine::FormatInputPrompt(roll, "ロール"));
   return prompt;
}

VehicleControlLabels VehicleInputComponent::DescribeControlLabels(const VehicleInputComponent* input) {
   using GameEngine::EngineContext;
   const auto playerSlot = input ? input->DescribeSettings().playerSlot : 0u;
   const auto* drift = input && input->HasOwner() ? input->GetOwner().GetComponent<VehicleDrift>() : nullptr;
   const bool usesDriftButton = drift && drift->UsesDriftButton();
   return {.steer = EngineContext::GetInputActionPrompt(kGameplayActionMap, kSteerAction, playerSlot),
      .drift = usesDriftButton ? EngineContext::GetInputActionPrompt(kGameplayActionMap, kDriftAction, playerSlot)
                               : GameEngine::InputPrompt{},
      .usesDriftButton = usesDriftButton,
      .pitch = EngineContext::GetInputActionPrompt(kGameplayActionMap, kPitchAction, playerSlot),
      .roll = EngineContext::GetInputActionPrompt(kGameplayActionMap, kRollAction, playerSlot),
      .jump = EngineContext::GetInputActionPrompt(kGameplayActionMap, kJumpAction, playerSlot),
      .view = EngineContext::GetInputActionPrompt(kGameplayActionMap, kCameraLookAction, playerSlot),
      .confirm = EngineContext::GetInputActionPrompt(kUiActionMap, kConfirmAction, playerSlot)};
}

const GameEngine::InputActionState& VehicleInputComponent::GetActionState(const char* actionId) const {
   static const GameEngine::InputActionState emptyState{};

   if (!IsEnabled() || (HasOwner() && IsMotionStopped(GetOwner()))) {
      // 走行停止中は操作値を中立化する。UIの決定アクションは対象外。
      return emptyState;
   }

   return GameEngine::EngineContext::GetInputActionState(kGameplayActionMap, actionId, playerSlot);
}

float VehicleInputComponent::GetSteerInput() const {
   return GetActionState(kSteerAction).value.x;
}

float VehicleInputComponent::GetPitchInput() const {
   return GetActionState(kPitchAction).value.x;
}

float VehicleInputComponent::GetRollInput() const {
   return GetActionState(kRollAction).value.x;
}

GameEngine::Vector2 VehicleInputComponent::GetViewInput() const {
   return GameEngine::EngineContext::GetInputActionState(kGameplayActionMap, kCameraLookAction, playerSlot).value;
}

bool VehicleInputComponent::IsJumpTriggered() const {
   return jumpBlocks_.empty() && !jumpAwaitingRelease_ && GetActionState(kJumpAction).triggered;
}

const GameEngine::InputActionState& VehicleInputComponent::GetConfirmState() const {
   static const GameEngine::InputActionState emptyState{};
   return IsEnabled() ? GameEngine::EngineContext::GetInputActionState(kUiActionMap, kConfirmAction, playerSlot)
                      : emptyState;
}

void VehicleInputComponent::SetJumpBlocked(const GameEngine::IObjectComponent& requester, bool blocked) {
   if (blocked) {
      jumpBlocks_.insert(&requester);
   } else if (jumpBlocks_.erase(&requester) && jumpBlocks_.empty()) {
      // 説明を閉じた決定入力をジャンプへ持ち越さない。
      jumpAwaitingRelease_ = true;
   }
}

void VehicleInputComponent::Update(float deltaTime) {
   (void)deltaTime;

   if (!GameEngine::EngineContext::GetInputActionState(kGameplayActionMap, kJumpAction, playerSlot).held) {
      jumpAwaitingRelease_ = false;
   }
}

bool VehicleInputComponent::IsDriftHeld() const {
   return GetActionState(kDriftAction).held;
}

bool VehicleInputComponent::IsNextCameraTriggered() const {
#ifdef MYPROJECT_NON_RELEASE
   return GetActionState(kNextCameraAction).triggered;
#else
   return false;
#endif
}

nlohmann::json VehicleInputComponent::Serialize() const {
   return nlohmann::json{{"playerSlot", playerSlot}};
}

void VehicleInputComponent::Deserialize(const nlohmann::json& data) {
   if (!data.is_object()) {
      Logger::Fail("VehicleInputComponent settings must be a JSON object", Logger::LogChannel::Game);
   }

   const auto slot = data.find("playerSlot");

   if (slot == data.end()) return;

   // 固定プレイヤー配列の範囲を、整数型を狭める前に確認する。
   if (!slot->is_number_integer() || (!slot->is_number_unsigned() && slot->get<std::int64_t>() < 0) ||
       slot->get<std::uint64_t>() >= GameEngine::InputActionService::kMaxPlayers) {
      Logger::Fail("Invalid VehicleInputComponent.playerSlot", Logger::LogChannel::Game);
   }

   Configure({.playerSlot = slot->get<std::uint32_t>()});
}

#ifdef USE_IMGUI
void VehicleInputComponent::DrawInspector() {
   const std::string header = GameEngine::MakeObjectComponentHeaderLabel(kTypeName);

   if (!ImGui::CollapsingHeader(header.c_str())) return;

   std::int32_t slot = static_cast<std::int32_t>(playerSlot);

   if (ImGui::SliderInt(GameEngine::LocalizeEditorText("プレイヤースロット", "Player Slot"), &slot, 0,
          static_cast<std::int32_t>(GameEngine::InputActionService::kMaxPlayers - 1))) {
      Configure({.playerSlot = static_cast<std::uint32_t>(slot)});
   }
}
#endif

} // namespace App

namespace App {

VehicleInputComponent::Settings VehicleInputComponent::DescribeSettings() const {
   Settings settings;
   settings.playerSlot = playerSlot;
   return settings;
}

void VehicleInputComponent::Configure(const Settings& requested) {
   if (requested.playerSlot >= GameEngine::InputActionService::kMaxPlayers) {
      Logger::Fail("Invalid VehicleInputComponent.playerSlot", Logger::LogChannel::Game);
   }

   playerSlot = requested.playerSlot;
}

} // namespace App
