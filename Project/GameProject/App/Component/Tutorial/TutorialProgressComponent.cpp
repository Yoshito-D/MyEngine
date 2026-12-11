#include "GameProject/App/Component/Tutorial/TutorialProgressComponent.h"
#include "GameProject/App/Component/Tutorial/TutorialStagePlacement.h"
#include "GameEngine/Editor/ParameterAssetEditor.h"
#include "GameEngine/Framework/EngineContext.h"
#include "GameEngine/Math/Functions/QuaternionOperations.h"
#include "GameEngine/Object/Component/Base/TransformComponent.h"
#include "GameEngine/Object/Component/Collision/TriggerVolumeComponent.h"
#include "GameEngine/Object/Component/Rendering/MaterialComponent.h"
#include "GameEngine/Object/Component/Rendering/RenderComponent.h"
#include "GameEngine/Object/Component/UI/UITextComponent.h"
#include "GameEngine/Object/Model/Model.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Object/Sprite/Sprite.h"
#include "GameEngine/Scene/SceneWorld.h"
#include "GameEngine/Utility/Logger.h"
#include "GameEngine/Utility/JsonValue.h"
#include "GameEngine/Scene/SceneManager.h"
#include "GameProject/App/Component/Character/CharacterJump.h"
#include "GameProject/App/Component/Character/CharacterLanding.h"
#include "GameProject/App/Component/Gravity/GravityBody.h"
#include "GameProject/App/Component/Gravity/PlanetSwitcher.h"
#include "GameProject/App/Component/Gravity/SphericalGravityAttractor.h"
#include "GameProject/App/Component/Race/RaceGoalDirectionWorldComponent.h"
#include "GameProject/App/Component/Race/UI/RaceMinimapHUDComponent.h"
#include "GameProject/App/Component/Gravity/MotionStop.h"
#include "GameProject/App/Component/Vehicle/VehicleDrift.h"
#include "GameProject/App/Component/Vehicle/VehicleInputComponent.h"
#include "GameProject/App/Component/Vehicle/VehicleLandingBoost.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#ifdef USE_IMGUI
#include "GameEngine/Editor/EditorReferenceWidgets.h"
#include "GameEngine/Editor/ImGui/ImGuiManager.h"
#endif

namespace App {

TutorialProgressComponent::TutorialProgressComponent() {
   ConfigurePhases();
}

void TutorialProgressComponent::OnReferencesChanged(GameEngine::SceneWorld& sceneWorld) {
   if (boundPlayerId_ != playerObjectId_) {
      ReleasePlayerRestrictions(sceneWorld);
      boundPlayerId_ = playerObjectId_;
   }
   playerObject_ = sceneWorld.FindObjectById(boundPlayerId_);
   targetPlanet_ = sceneWorld.FindObjectById(targetPlanetObjectId_);
   goalObject_ = sceneWorld.FindObjectById(goalObjectId_);
   characterJump_ = playerObject_ ? playerObject_->GetComponent<CharacterJump>() : nullptr;
   characterLanding_ = playerObject_ ? playerObject_->GetComponent<CharacterLanding>() : nullptr;
   gravityBody_ = playerObject_ ? playerObject_->GetComponent<GravityBody>() : nullptr;
   planetSwitcher_ = playerObject_ ? playerObject_->GetComponent<PlanetSwitcher>() : nullptr;
   motionStop_ = playerObject_ ? playerObject_->GetComponent<MotionStop>() : nullptr;
   vehicleInput_ = playerObject_ ? playerObject_->GetComponent<VehicleInputComponent>() : nullptr;
   vehicleDrift_ = playerObject_ ? playerObject_->GetComponent<VehicleDrift>() : nullptr;
   vehicleEvents_ = playerObject_ ? playerObject_->GetComponent<VehicleEvents>() : nullptr;
   landingBoost_ = playerObject_ ? playerObject_->GetComponent<VehicleLandingBoost>() : nullptr;
   const auto findText = [&sceneWorld](const std::string& id) {
      auto* object = sceneWorld.FindObjectById(id);
      return object ? object->GetComponent<GameEngine::UITextComponent>() : nullptr;
   };
   const auto findSprite = [&sceneWorld](const std::string& id) {
      return dynamic_cast<GameEngine::Sprite*>(sceneWorld.FindObjectById(id));
   };
   guideView_ = {.heading = findText(headingObjectId_),
      .body = HasOwner() ? GetOwner().GetComponent<GameEngine::UITextComponent>() : nullptr,
      .prompts = findText(promptObjectId_), .nextPrompt = findText(nextPromptObjectId_),
      .feedback = findText(feedbackObjectId_),
      .backdrop = findSprite(backdropObjectId_),
      .nextMeterTrack = findSprite(nextMeterTrackObjectId_), .nextMeterFill = findSprite(nextMeterFillObjectId_)};

   std::ranges::transform(backdropFrameObjectIds_, guideView_.backdropFrames.begin(), findSprite);
   auto* minimap = sceneWorld.FindObjectById(RaceMinimapHUDComponent::kObjectId);
   minimap_ = minimap ? minimap->GetComponent<RaceMinimapHUDComponent>() : nullptr;
   auto* arrow = sceneWorld.FindObjectById(RaceGoalDirectionWorldComponent::kObjectId);
   goalArrow_ = arrow ? arrow->GetComponent<RaceGoalDirectionWorldComponent>() : nullptr;
   if (IsEnabled() && phaseMachine_.GetCurrentState()) {
      ApplyPlayerRestrictions();
   }
}

void TutorialProgressComponent::OnSceneLoaded(GameEngine::SceneWorld& sceneWorld) {
   ReleasePlayerRestrictions(sceneWorld);
   phaseMachine_.Stop();
   OnReferencesChanged(sceneWorld);
   if (!HasRequiredReferences()) {
      Logger::Warning("Tutorial player, planet, goal, or HUD references are missing.", Logger::LogChannel::Game);
   }
}

void TutorialProgressComponent::PrepareGameplayFrame() {
   if (!HasRequiredReferences()) {
      Logger::Fail("Tutorial player, planet, goal, or HUD references are missing.", Logger::LogChannel::Game);
   }
   if (phaseMachine_.GetCurrentState()) return;

   // 編集シーンの保存値を保ち、初回のプレイフレームで表示・物理・入力を同時に開始する。
   miniTurboCount_ = 0;
   lastMiniTurboFireCount_ = vehicleEvents_->GetSnapshot().miniTurboCount;
   eventCursor_.Reset(vehicleEvents_->GetSnapshot());
   jumpStarted_ = false;
   airControlStartUp_ = {};
   airControlInputReceived_ = false;
   airRotationPerformed_ = false;
   frameInput_ = {};
   nextHeldSeconds_ = 0.0f;
   lastConfirmFrame_ = 0;
   advanceNeedsRelease_ = false;
   guidePresenter_.Reset(guideView_);
   SetTargetPlanetEnabled(false);
   phaseMachine_.Start(Phase::DrivingIntro);
   UpdatePresentation(0.0f);
}

void TutorialProgressComponent::UpdatePresentation(float deltaTime) {
   TutorialGuideState state;
   state.phase = GetPhase();
   state.transitionFailed =
      completionTransition_ && completionTransition_->status == GameEngine::SceneLoadStatus::Rejected;
   state.controls = VehicleInputComponent::DescribeControlLabels(vehicleInput_);
   state.nextHoldProgress = nextHeldSeconds_ / nextHoldDuration_;
   state.miniTurboCount = miniTurboCount_;
   state.requiredMiniTurbos = kRequiredMiniTurbos;
   state.canFireMiniTurbo = vehicleEvents_ && vehicleEvents_->GetSnapshot().miniTurboReady;
   state.isDrifting = vehicleEvents_ && vehicleEvents_->GetSnapshot().isDrifting;
   state.isAirborne = vehicleEvents_ && vehicleEvents_->GetSnapshot().isAirborne;
   state.airRotationPerformed = airRotationPerformed_;
   const auto* transform = playerObject_ ? playerObject_->GetComponent<GameEngine::TransformComponent>() : nullptr;
   if (transform && gravityBody_) {
      const auto up = GameEngine::RotateVector({0.0f, 1.0f, 0.0f}, playerObject_->GetWorldRotation());
      state.aligned = up.Dot(gravityBody_->GetTargetUpVector()) >= 0.95f;
   }
   guidePresenter_.Update(state, guideView_, deltaTime, guideFadeDuration_);
}

bool TutorialProgressComponent::HasRequiredReferences() const {
   const bool hasSprites = std::ranges::all_of(guideView_.SpriteElements(), [](const GameEngine::Sprite* sprite) {
      const auto* material = sprite ? sprite->GetComponent<GameEngine::MaterialComponent>() : nullptr;
      return material && material->GetMaterial();
   });
   const bool hasGuide = std::ranges::all_of(guideView_.TextElements(), [](const GameEngine::UITextComponent* text) {
      return text && text->GetOwner().GetComponent<GameEngine::TransformComponent>();
   });

   return hasSprites && hasGuide &&
          guideView_.nextMeterTrack->GetComponent<GameEngine::RenderComponent>() &&
          guideView_.nextMeterFill->GetComponent<GameEngine::RenderComponent>() &&
          playerObject_ && targetPlanet_ && goalObject_ &&
          characterJump_ && characterLanding_ && gravityBody_ && planetSwitcher_ && motionStop_ &&
          vehicleInput_ && vehicleDrift_ && vehicleEvents_ && landingBoost_ && minimap_ &&
          playerObject_->GetComponent<GameEngine::TransformComponent>() &&
          targetPlanet_->GetComponent<GameEngine::TransformComponent>() &&
          targetPlanet_->GetComponent<SphericalGravityAttractor>() &&
          goalObject_->GetComponent<GameEngine::TransformComponent>() &&
          goalObject_->GetComponent<GameEngine::TriggerVolumeComponent>();
}

bool TutorialProgressComponent::IsOnTargetPlanet() const {
   if (!planetSwitcher_ || !characterLanding_ || !characterLanding_->IsGrounded()) {
      return false;
   }

   GameEngine::Model* receiver = nullptr;
   GameEngine::Vector3 center{};
   float radius = 0.0f;
   return planetSwitcher_->TryGetLandingPlanet(receiver, center, radius) && receiver == targetPlanet_;
}

void TutorialProgressComponent::ConfigurePhases() {
   // 説明だけの課題は決定入力で進む共通処理を使い、練習固有の初期化は遷移先に閉じ込める。
   constexpr std::array kExplanationSteps = {
      ExplanationStep{Phase::DrivingIntro, Phase::DriftIntro},
      ExplanationStep{Phase::DriftIntro, Phase::DriftPractice},
      ExplanationStep{Phase::JumpIntro, Phase::JumpPractice},
      ExplanationStep{Phase::AirControlIntro, Phase::AirControlPractice},
      ExplanationStep{Phase::GoalGuidanceIntro, Phase::PlanetTransfer, true},
   };

   for (const auto& step : kExplanationSteps) {
      RegisterPhase(step.phase, {.goalGuidanceEnabled = step.goalGuidanceEnabled, .advanceOnHold = true},
         {.onUpdate = [this, nextPhase = step.nextPhase](float) {
            if (nextHeldSeconds_ >= nextHoldDuration_) {
               advanceNeedsRelease_ = true;
               phaseMachine_.RequestState(nextPhase);
            }
         }});
   }

   RegisterPhase(Phase::DriftPractice, {},
      {.onEnter =
            [this]() {
               miniTurboCount_ = 0;
               lastMiniTurboFireCount_ = vehicleEvents_ ? vehicleEvents_->GetSnapshot().miniTurboCount : 0;
            },
         .onUpdate = [this](float) { UpdateDriftPractice(); }});
   RegisterPhase(Phase::JumpPractice, {.jumpEnabled = true},
      {.onEnter = [this]() { jumpStarted_ = false; }, .onUpdate = [this](float) { UpdateJumpPractice(); }});
   RegisterPhase(Phase::AirControlPractice, {.jumpEnabled = true},
      {.onEnter =
            [this]() {
               airControlStartUp_ = {};
               airControlInputReceived_ = false;
               airRotationPerformed_ = false;
            },
         .onUpdate = [this](float) { UpdateAirControlPractice(); }});
   RegisterPhase(Phase::PlanetTransfer, {.jumpEnabled = true, .goalGuidanceEnabled = true},
      {.onUpdate = [this](float) { UpdateGoalApproach(); }});
   RegisterPhase(Phase::Goal, {.jumpEnabled = true, .goalGuidanceEnabled = true},
      {.onUpdate = [this](float) { UpdateGoalApproach(); }});
   RegisterPhase(Phase::Complete, {.playerPaused = true},
      {.onEnter =
            [this]() {
               completionElapsed_ = 0.0f;
               completionTransition_.reset();
            },
         .onUpdate = [this](float deltaTime) { UpdateComplete(deltaTime); }});

   // 全状態の登録後に規則を設定し、課題の飛び越しを状態マシン側でも防ぐ。
   for (const auto& step : kExplanationSteps) {
      phaseMachine_.SetTransitionRule(step.phase, {step.nextPhase});
   }

   phaseMachine_.SetTransitionRule(Phase::DriftPractice, {Phase::JumpIntro});
   phaseMachine_.SetTransitionRule(Phase::JumpPractice, {Phase::AirControlIntro});
   phaseMachine_.SetTransitionRule(Phase::AirControlPractice, {Phase::GoalGuidanceIntro});
   phaseMachine_.SetTransitionRule(Phase::PlanetTransfer, {Phase::Goal, Phase::Complete});
   phaseMachine_.SetTransitionRule(Phase::Goal, {Phase::PlanetTransfer, Phase::Complete});
   phaseMachine_.SetTransitionRule(Phase::Complete, {});
}

void TutorialProgressComponent::RegisterPhase(
   Phase phase, PhaseSettings settings, GameEngine::StateMachine<Phase>::State state) {
   state.onEnter = [this, settings, onEnter = std::move(state.onEnter)]() {
      phaseSettings_ = settings;

      if (settings.advanceOnHold && vehicleInput_ && vehicleInput_->GetConfirmState().held) {
         // 練習のジャンプなどで押したままの決定は、新しい説明を閉じる長押しに引き継がない。
         advanceNeedsRelease_ = true;
      }

      if (onEnter) {
         onEnter();
      }

      ApplyPhaseSettings();
      Logger::GameInfo(std::string("Tutorial phase: ") + GetPhaseName());
   };
   phaseMachine_.AddState(phase, std::move(state));
}

void TutorialProgressComponent::ApplyPhaseSettings() {
   // 説明中も自動走行を続け、ゴール到達後のクリア表示で停止する。
   ApplyPlayerRestrictions();
   SetGoalGuidanceEnabled(phaseSettings_.goalGuidanceEnabled);
}

void TutorialProgressComponent::Update(float deltaTime) {
   const auto& snapshot = vehicleEvents_->GetSnapshot();
   const auto changes = eventCursor_.Read(snapshot);
   const auto& confirm = vehicleInput_->GetConfirmState();
   UpdateAdvanceHold(confirm, deltaTime);
   frameInput_ = {
      .confirm = confirm.triggered && guidePresenter_.IsReady(),
      .isAirborne = snapshot.isAirborne,
      .tookOff = changes.tookOff,
      .landed = changes.landed,
      .driftEnded = changes.driftEnded,
   };
   phaseMachine_.Update(deltaTime);

   // 達成したフレームで入力許可と案内を切り替え、新しい課題の判定は次フレームから行う。
   // これにより一回の決定入力で複数の説明を飛ばさず、クリア時計も入場フレームには進めない。
   phaseMachine_.ResolveRequests();
   UpdatePresentation(deltaTime);
}

void TutorialProgressComponent::UpdateAdvanceHold(const GameEngine::InputActionState& confirm, float deltaTime) {
   // ポーズなどで更新を飛ばした区間を、連続した長押しとして加算しない。
   if (confirm.frameNumber != lastConfirmFrame_ + 1 || confirm.triggered) {
      nextHeldSeconds_ = 0.0f;
   }

   lastConfirmFrame_ = confirm.frameNumber;

   if (!confirm.held) {
      advanceNeedsRelease_ = false;
   }

   if (!phaseSettings_.advanceOnHold || !guidePresenter_.IsReady() || !confirm.held || advanceNeedsRelease_) {
      nextHeldSeconds_ = 0.0f;
      return;
   }

   const float elapsed = std::isfinite(deltaTime) ? std::max(deltaTime, 0.0f) : 0.0f;
   nextHeldSeconds_ = std::min(nextHeldSeconds_ + elapsed, nextHoldDuration_);
}

void TutorialProgressComponent::UpdateDriftPractice() {
   const auto fireCount = vehicleEvents_->GetSnapshot().miniTurboCount;

   if (fireCount > lastMiniTurboFireCount_) {
      const auto remaining = static_cast<std::uint64_t>(kRequiredMiniTurbos - miniTurboCount_);
      miniTurboCount_ += static_cast<std::int32_t>(std::min(fireCount - lastMiniTurboFireCount_, remaining));
      guidePresenter_.ShowDriftResult(true);
   } else if (frameInput_.driftEnded) {
      guidePresenter_.ShowDriftResult(false);
   }

   lastMiniTurboFireCount_ = fireCount;

   if (miniTurboCount_ >= kRequiredMiniTurbos) {
      phaseMachine_.RequestState(Phase::JumpIntro);
   }
}

void TutorialProgressComponent::UpdateJumpPractice() {
   jumpStarted_ = jumpStarted_ || frameInput_.tookOff;

   if (jumpStarted_ && frameInput_.landed) {
      guidePresenter_.ShowLandingResult(vehicleEvents_->GetSnapshot().landingResult);
      phaseMachine_.RequestState(Phase::AirControlIntro);
   }
}

void TutorialProgressComponent::UpdateAirControlPractice() {
   const auto up = GameEngine::RotateVector({0.0f, 1.0f, 0.0f}, playerObject_->GetWorldRotation());

   if (frameInput_.tookOff) {
      airControlStartUp_ = up;
      airControlInputReceived_ = false;
      airRotationPerformed_ = false;
   }

   if (frameInput_.isAirborne) {
      airControlInputReceived_ = airControlInputReceived_ ||
                                 std::abs(vehicleInput_->GetPitchInput()) > kAirControlInputThreshold ||
                                 std::abs(vehicleInput_->GetRollInput()) > kAirControlInputThreshold;

      // 自動的な姿勢変化や一瞬の入力だけでは達成せず、離陸時から30度以上の回転を体験させる。
      airRotationPerformed_ = airRotationPerformed_ ||
                              (airControlInputReceived_ && up.Dot(airControlStartUp_) <= kRequiredAirRotationCosine);
   }

   if (frameInput_.landed) {
      guidePresenter_.ShowLandingResult(vehicleEvents_->GetSnapshot().landingResult);

      if (airRotationPerformed_ && RevealTargetPlanet()) {
         phaseMachine_.RequestState(Phase::GoalGuidanceIntro);
      }
   }
}

void TutorialProgressComponent::UpdateGoalApproach() {
   const bool onTargetPlanet = IsOnTargetPlanet();

   if (frameInput_.landed) {
      guidePresenter_.ShowLandingResult(vehicleEvents_->GetSnapshot().landingResult);

      if (!onTargetPlanet) {
         guidePresenter_.ShowReturnToSource();
         phaseMachine_.RequestState(Phase::PlanetTransfer);
      }
   }

   if (!onTargetPlanet) return;

   // 滞在状態で判定し、着地とトリガー侵入の更新順による取りこぼしを避ける。
   // 到着とゴールが同じフレームならCompleteへ直接進み、Goalを挟むための一フレームを追加しない。
   if (goalObject_->GetComponent<GameEngine::TriggerVolumeComponent>()->IsInside()) {
      phaseMachine_.RequestState(Phase::Complete);
   } else if (GetPhase() != Phase::Goal) {
      phaseMachine_.RequestState(Phase::Goal);
   }
}

void TutorialProgressComponent::UpdateComplete(float deltaTime) {
   completionElapsed_ += deltaTime;

   if (nextScene_.empty() || completionElapsed_ < completionDelay_ ||
       GameEngine::EngineContext::IsSceneTransitioning()) return;

   // 初回だけ自動で進む。旧シーンへ復帰した場合は次の決定入力で再試行する。
   if (completionTransition_ &&
       (completionTransition_->status != GameEngine::SceneLoadStatus::Rejected || !frameInput_.confirm)) return;

   auto* manager = GameEngine::EngineContext::GetSceneManager();
   if (!manager) {
      Logger::Fail("Scene manager unavailable for tutorial transition to " + nextScene_, Logger::LogChannel::Game);
   }
   completionTransition_ = manager->RequestTrackedSceneChange(nextScene_);
}

void TutorialProgressComponent::ApplyPlayerRestrictions() {
   if (motionStop_) {
      motionStop_->SetStopped(this, phaseSettings_.playerPaused);
   }
   if (vehicleInput_) {
      vehicleInput_->SetJumpBlocked(*this, !phaseSettings_.jumpEnabled);
   }
}

void TutorialProgressComponent::OnEnable() {
   if (phaseMachine_.GetCurrentState()) {
      ApplyPlayerRestrictions();
   }
}

void TutorialProgressComponent::OnDisable() {
   nextHeldSeconds_ = 0.0f;
   advanceNeedsRelease_ = true;

   if (auto* world = HasOwner() ? GetOwner().GetWorld() : nullptr) {
      ReleasePlayerRestrictions(*world);
   }
}

void TutorialProgressComponent::ReleasePlayerRestrictions(GameEngine::SceneWorld& world) {
   // 破棄・再読込時は、古いプレイヤーへの非所有ポインターを使わずに解除する。
   if (auto* player = world.FindObjectById(boundPlayerId_)) {
      if (auto* motionStop = player->GetComponent<MotionStop>()) {
         motionStop->SetStopped(this, false);
      }
      if (auto* input = player->GetComponent<VehicleInputComponent>()) {
         input->SetJumpBlocked(*this, false);
      }
   }
}

void TutorialProgressComponent::SetTargetPlanetEnabled(bool enabled) {
   if (!targetPlanet_) return;

   if (auto* gravity = targetPlanet_->GetComponent<SphericalGravityAttractor>()) {
      gravity->SetEnabled(enabled);
   }

   if (auto* render = targetPlanet_->GetComponent<GameEngine::RenderComponent>()) {
      auto settings = render->DescribeSettings();
      settings.visible = enabled;
      render->Configure(settings);
   }
}

void TutorialProgressComponent::SetGoalGuidanceEnabled(bool enabled) {
   if (minimap_) {
      minimap_->SetGuidanceEnabled(enabled);
   }

   if (goalArrow_) {
      goalArrow_->SetGuidanceEnabled(enabled);
   }

   if (goalObject_) {
      if (auto* render = goalObject_->GetComponent<GameEngine::RenderComponent>()) {
         auto settings = render->DescribeSettings();
         // クリア時は誘導と到達判定だけを止め、ゴール本体はシーン遷移まで表示する。
         settings.visible = enabled || GetPhase() == Phase::Complete;
         render->Configure(settings);
      }

      if (auto* trigger = goalObject_->GetComponent<GameEngine::TriggerVolumeComponent>()) {
         trigger->SetEnabled(enabled);
      }
   }
}

bool TutorialProgressComponent::RevealTargetPlanet() {
   auto* playerTransform = playerObject_->GetComponent<GameEngine::TransformComponent>();
   auto* targetTransform = targetPlanet_->GetComponent<GameEngine::TransformComponent>();
   auto* goalTransform = goalObject_->GetComponent<GameEngine::TransformComponent>();
   GameEngine::Vector3 sourceCenter{};
   float sourceRadius = 0.0f;

   if (!playerTransform || !targetTransform || !goalTransform ||
       !planetSwitcher_->TryGetLandingPlanet(sourceCenter, sourceRadius)) {
      return false;
   }

   const auto targetSurface = PlanetSurface::From(*targetPlanet_);
   if (!targetSurface) {
      return false;
   }

   auto playerPose = playerTransform->GetLocalPose();
   playerPose.translation = GameEngine::TransformCoordinate({}, playerObject_->GetWorldMatrix());
   playerPose.SetRotationQuaternion(playerObject_->GetWorldRotation());
   auto targetPose = targetTransform->GetLocalPose();
   auto goalPose = goalTransform->GetLocalPose();
   if (!PlaceTutorialDestination(playerPose, sourceCenter, sourceRadius, targetSurface->radius, transferSurfaceGap_,
          targetPose, goalPose)) {
      return false;
   }

   // 旗が出現先の惑星の子孫なら、その親階層ごと移動する差分を先に除く。
   for (auto* parent = goalObject_->GetParent(); parent; parent = parent->GetParent()) {
      if (parent == targetPlanet_) {
         goalPose.translation -= targetPose.translation - targetSurface->center;
         break;
      }
   }
   targetPose.translation = GameEngine::TransformCoordinate(
      targetPose.translation, targetPlanet_->GetParentWorldMatrix().Inverse());
   goalPose.translation = GameEngine::TransformCoordinate(
      goalPose.translation, goalObject_->GetParentWorldMatrix().Inverse());
   if (const auto* parent = goalObject_->GetParent()) {
      goalPose.SetRotationQuaternion(parent->GetWorldRotation().Inverse() * goalPose.GetActiveQuaternion());
   }
   if (!targetPose.IsFinite() || !goalPose.IsFinite()) {
      Logger::Fail("Invalid parent transform for tutorial destination", Logger::LogChannel::Game);
   }
   targetTransform->ApplyLocalPose(targetPose);
   goalTransform->ApplyLocalPose(goalPose);
   guidePresenter_.ClearLandingFeedback();
   SetTargetPlanetEnabled(true);
   return true;
}

nlohmann::json TutorialProgressComponent::Serialize() const {
   return nlohmann::json{{"playerObjectId", playerObjectId_}, {"targetPlanetObjectId", targetPlanetObjectId_},
      {"goalObjectId", goalObjectId_}, {"headingObjectId", headingObjectId_}, {"feedbackObjectId", feedbackObjectId_},
      {"promptObjectId", promptObjectId_}, {"nextPromptObjectId", nextPromptObjectId_},
      {"nextMeterTrackObjectId", nextMeterTrackObjectId_}, {"nextMeterFillObjectId", nextMeterFillObjectId_},
      {"nextHoldDuration", nextHoldDuration_},
      {"backdropObjectId", backdropObjectId_},
      {"backdropFrameObjectIds", backdropFrameObjectIds_},
      {"nextScene", nextScene_}, {"completionDelay", completionDelay_}, {"guideFadeDuration", guideFadeDuration_},
      {"transferSurfaceGap", transferSurfaceGap_}};
}

nlohmann::json TutorialProgressComponent::GetSharedParameters() const {
   return ExtractSharedParameters({"playerObjectId", "targetPlanetObjectId", "goalObjectId", "headingObjectId",
      "feedbackObjectId", "promptObjectId", "nextPromptObjectId", "nextMeterTrackObjectId", "nextMeterFillObjectId",
      "backdropObjectId", "backdropFrameObjectIds", "nextScene"});
}

void TutorialProgressComponent::Deserialize(const nlohmann::json& data) {
   ReadParameters(data);
}

void TutorialProgressComponent::ApplySharedParameters(const nlohmann::json& data) {
   ReadParameters(data);
}

void TutorialProgressComponent::ReadParameters(const nlohmann::json& data) {
   if (!data.is_object()) return;

   auto readId = [&data](const char* key, std::string& value) {
      if (data.contains(key) && data.at(key).is_string()) {
         value = data.at(key).get<std::string>();
      }
   };
   readId("playerObjectId", playerObjectId_);
   readId("targetPlanetObjectId", targetPlanetObjectId_);
   readId("goalObjectId", goalObjectId_);
   readId("headingObjectId", headingObjectId_);
   readId("feedbackObjectId", feedbackObjectId_);
   readId("promptObjectId", promptObjectId_);
   readId("nextPromptObjectId", nextPromptObjectId_);
   readId("nextMeterTrackObjectId", nextMeterTrackObjectId_);
   readId("nextMeterFillObjectId", nextMeterFillObjectId_);
   readId("backdropObjectId", backdropObjectId_);
   readId("nextScene", nextScene_);

   if (data.contains("backdropFrameObjectIds")) {
      const auto& frames = data.at("backdropFrameObjectIds");

      if (!frames.is_array() || frames.size() != backdropFrameObjectIds_.size() ||
          !std::ranges::all_of(frames, [](const nlohmann::json& id) {
             return id.is_string() && !id.get_ref<const std::string&>().empty();
          })) {
         Logger::Fail("Tutorial backdropFrameObjectIds requires four sprite IDs.", Logger::LogChannel::Game);
      }

      backdropFrameObjectIds_ = frames.get<decltype(backdropFrameObjectIds_)>();
   }

   const float nextHoldDuration = GameEngine::JsonValue::ReadFloat(data, "nextHoldDuration", nextHoldDuration_);

   if (nextHoldDuration <= 0.0f) {
      Logger::Fail("Tutorial nextHoldDuration must be positive.", Logger::LogChannel::Game);
   }

   nextHoldDuration_ = nextHoldDuration;

   if (data.contains("completionDelay") && data.at("completionDelay").is_number()) {
      const float delay = data.at("completionDelay").get<float>();
      completionDelay_ = std::isfinite(delay) ? std::max(delay, 0.0f) : 2.5f;
   }

   if (data.contains("guideFadeDuration") && data.at("guideFadeDuration").is_number()) {
      const float duration = data.at("guideFadeDuration").get<float>();
      guideFadeDuration_ = std::isfinite(duration) ? std::max(duration, 0.0001f) : 0.2f;
   }

   if (data.contains("transferSurfaceGap") && data.at("transferSurfaceGap").is_number()) {
      const float gap = data.at("transferSurfaceGap").get<float>();
      transferSurfaceGap_ = std::isfinite(gap) ? std::max(gap, 10.0f) : 50.0f;
   }
}

const char* TutorialProgressComponent::GetPhaseName() const {
   switch (GetPhase()) {
      case Phase::DrivingIntro:
         return "DrivingIntro";
      case Phase::DriftIntro:
         return "DriftIntro";
      case Phase::DriftPractice:
         return "DriftPractice";
      case Phase::JumpIntro:
         return "JumpIntro";
      case Phase::JumpPractice:
         return "JumpPractice";
      case Phase::AirControlIntro:
         return "AirControlIntro";
      case Phase::AirControlPractice:
         return "AirControlPractice";
      case Phase::GoalGuidanceIntro:
         return "GoalGuidanceIntro";
      case Phase::PlanetTransfer:
         return "PlanetTransfer";
      case Phase::Goal:
         return "Goal";
      case Phase::Complete:
         return "Complete";
   }

   return "Unknown";
}

#ifdef USE_IMGUI
void TutorialProgressComponent::DrawInspector() {
   const std::string header = GameEngine::MakeObjectComponentHeaderLabel(kTypeName);

   if (!GameEngine::DrawParameterInspectorHeader(header.c_str())) return;

   GameEngine::EditorUI::ObjectReference("Player", playerObjectId_, "TransformComponent");
   GameEngine::EditorUI::ObjectReference("Target Planet", targetPlanetObjectId_, "SphericalGravityAttractor");
   GameEngine::EditorUI::ObjectReference("Goal", goalObjectId_, "TriggerVolumeComponent");
   GameEngine::EditorUI::ObjectReference("Guide Heading", headingObjectId_, "UITextComponent");
   GameEngine::EditorUI::ObjectReference("Feedback Text", feedbackObjectId_, "UITextComponent");
   GameEngine::EditorUI::ObjectReference("Prompt Text", promptObjectId_, "UITextComponent");
   GameEngine::EditorUI::ObjectReference("Next Prompt Text", nextPromptObjectId_, "UITextComponent");
   GameEngine::EditorUI::ObjectReference("Next Meter Track", nextMeterTrackObjectId_, "RenderComponent");
   GameEngine::EditorUI::ObjectReference("Next Meter Fill", nextMeterFillObjectId_, "RenderComponent");
   GameEngine::EditorUI::ObjectReference("Guide Backdrop", backdropObjectId_, "MaterialComponent");
   for (size_t side = 0; side < backdropFrameObjectIds_.size(); ++side) {
      const std::string label = std::string("Guide Frame ") + kFrameFlowSides[side];
      GameEngine::EditorUI::ObjectReference(label.c_str(), backdropFrameObjectIds_[side], "MaterialComponent");
   }

   GameEngine::EditorUI::SceneReference("Next Scene", nextScene_);
   ImGui::DragFloat("Completion Delay", &completionDelay_, 0.1f, 0.0f, 10.0f, "%.1f s");
   ImGui::DragFloat("Next Hold Duration", &nextHoldDuration_, 0.05f, 0.1f, 5.0f, "%.2f s", ImGuiSliderFlags_AlwaysClamp);
   ImGui::DragFloat("Guide Fade Duration", &guideFadeDuration_, 0.01f, 0.01f, 1.0f, "%.2f s");
   ImGui::DragFloat("Transfer Surface Gap", &transferSurfaceGap_, 0.5f, 10.0f, 150.0f);
   ImGui::Text("Phase: %s  Mini Turbo: %d / %d", GetPhaseName(), miniTurboCount_, kRequiredMiniTurbos);
   ImGui::Text("References: %s", HasRequiredReferences() ? "Ready" : "Missing");
}
#endif

} // namespace App
