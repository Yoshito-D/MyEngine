#include "GameProject/App/Component/Race/RaceManagerComponent.h"

#include <cstdint>

#include "GameEngine/Utility/JsonValue.h"
#include "GameEngine/Utility/Logger.h"
#include "GameEngine/Framework/EngineContext.h"
#include "GameEngine/Object/Component/Audio/AudioSourceComponent.h"
#include "GameEngine/Object/Component/Audio/BgmComponent.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Scene/Camera/Core/CinemachineBrain.h"
#include "GameEngine/Scene/SceneManager.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <utility>

namespace {


float ReadRaceDuration(const nlohmann::json& data, const char* key, float current) {
   const float seconds = GameEngine::JsonValue::ReadFloat(data, key, current);

   if (seconds < 0.0f) {
      Logger::Fail(std::string("Race duration must be non-negative: ") + key, Logger::LogChannel::Game);
   }

   return seconds;
}
}

namespace App {

const RaceManagerComponent::StartPresentation& RaceManagerComponent::GetStartPresentation(StartMode mode) {
   const auto entry = std::ranges::find(kStartModes, mode, &StartPresentation::mode);
   return entry != std::end(kStartModes) ? *entry : kStartModes[static_cast<size_t>(StartMode::Gate)];
}

RaceManagerComponent::RaceManagerComponent() {
   ConfigureStates();
}

void RaceManagerComponent::ConfigureStates() {
   stateMachine_.AddState(State::Waiting, {.onEnter = [this]() {
      presentation_.SetCameraMotionPaused(
         GameEngine::EngineContext::GetActiveBrain(), false, startCameraBlendSeconds_, startCameraBlendEasing_);
      presentation_.SetPlayerLocked(false);
      Logger::GameInfo("Race waiting for start gate: " + recordKey_);
   }});
   stateMachine_.AddState(State::Intro,
      {.onEnter =
            [this]() {
               presentation_.BeginIntro(GameEngine::EngineContext::GetActiveBrain(), introSettings_);
               Logger::GameInfo("Race intro started: " + recordKey_);

               if (HasOwner()) {
                  if (auto* source = GetOwner().GetComponent<GameEngine::AudioSourceComponent>()) {
                     source->Restart("jingle");
                  }
               }
            },
         .onUpdate = [this](float seconds) { UpdateIntro(seconds); },
         .onExit =
            [this]() {
               if (HasOwner()) {
                  if (auto* source = GetOwner().GetComponent<GameEngine::AudioSourceComponent>()) {
                     source->Stop("jingle");
                  }
               }

               presentation_.CancelIntro(GameEngine::EngineContext::GetActiveBrain());
               GameEngine::EngineContext::SetCameraTransition(0.0f, 0.0f);
            }});
   stateMachine_.AddState(State::Countdown, {.onEnter = [this]() { EnterCountdown(); },
                                               .onUpdate =
                                                  [this](float seconds) {
                                                     countdownRemaining_ -= seconds;
                                                     if (countdownRemaining_ <= 0.0f) {
                                                        showStartBannerOnEntry_ = true;
                                                        stateMachine_.RequestState(State::Running);
                                                     }
                                                  }});
   stateMachine_.AddState(State::Running, {.onEnter = [this]() { EnterRunning(); },
                                             .onUpdate =
                                                [this](float seconds) {
                                                   progress_.Advance(seconds);
                                                   startBannerRemaining_ =
                                                      std::max(startBannerRemaining_ - seconds, 0.0f);
                                                }});
   stateMachine_.AddState(State::Finished,
      {.onEnter = [this]() { EnterFinished(); }, .onUpdate = [this](float seconds) { UpdateFinished(seconds); }});
   stateMachine_.SetTransitionRule(State::Waiting, {State::Running});
   stateMachine_.SetTransitionRule(State::Intro, {State::Countdown});
   stateMachine_.SetTransitionRule(State::Countdown, {State::Running});
   stateMachine_.SetTransitionRule(State::Running, {State::Finished});
   stateMachine_.SetTransitionRule(State::Finished, {});
}

void RaceManagerComponent::PrepareGameplayFrame() {
   if (runtimeInitialized_) return;

   // 編集シーンを変更せず、最初の操作・物理フェーズより前にロックを適用する。
   runtimeInitialized_ = true;
   Restart();
   startedThisFrame_ = true;
}

void RaceManagerComponent::Update(float deltaTime) {
   const auto previousState = GetState();

   // 初期化フレームの経過時間にはシーン読込時間が含まれることがある。
   if (!std::exchange(startedThisFrame_, false)) {
      stateMachine_.Update(deltaTime);
   }

   if (restartAfterUpdate_) {
      restartAfterUpdate_ = false;
      Restart();
      return;
   }

   // 判定に使った姿勢と同じフレームの走行時間を記録してから、ゲート通過を反映する。
   ApplyGateEvents(previousState);
   stateMachine_.ResolveRequests();
}

void RaceManagerComponent::UpdateIntro(float deltaTime) {
   if (!introSettings_.enabled || startMode_ != StartMode::Countdown) {
      restartAfterUpdate_ = true;
      return;
   }

   // 車両入力はロック中なので、通知は物理入力の押下とUIの決定アクションから受け取る。
   using GameEngine::EngineContext;
   const auto playerSlot = presentation_.GetPlayerSlot();
   const auto& confirm = EngineContext::GetInputActionState(
      RacePresentation::kIntroInputMap, RacePresentation::kIntroSkipAction, playerSlot);
   auto* brain = EngineContext::GetActiveBrain();
   const auto frame = presentation_.UpdateIntro(brain, deltaTime, EngineContext::HasInputTrigger(playerSlot),
      confirm.triggered, EngineContext::IsSceneTransitioning());

   presentation_.ShowIntroOverlay(frame, introSettings_);

   if (frame.switchToCountdown && useCountdownCameraPose_) {
      presentation_.ApplyCountdownCameraPose(
         brain, countdownCameraPosition_, countdownCameraRotation_, countdownCameraFov_);
   }

   if (frame.completed) {
      stateMachine_.RequestState(State::Countdown);
   }
}

void RaceManagerComponent::UpdateFinished(float deltaTime) {
   // リスタートを選んだ場合は自動遷移より優先し、二重のシーン要求を防ぐ。
   restartRequested_ = restartRequested_ && GameEngine::EngineContext::IsSceneTransitioning();
   if (restartRequested_ || nextScene_.empty() || autoSceneChange_) return;

   finishElapsed_ += deltaTime;

   if (finishElapsed_ < finishDelay_ || GameEngine::EngineContext::IsSceneTransitioning()) return;

   auto* manager = GameEngine::EngineContext::GetSceneManager();
   if (!manager) {
      Logger::Fail("Scene manager unavailable for race transition to " + nextScene_, Logger::LogChannel::Game);
   }
   autoSceneChange_ = manager->RequestTrackedSceneChange(nextScene_);
}

bool RaceManagerComponent::HasAutoSceneChangeFailed() const {
   return autoSceneChange_ && autoSceneChange_->status == GameEngine::SceneLoadStatus::Rejected;
}

void RaceManagerComponent::OnReferencesChanged(GameEngine::SceneWorld& sceneWorld) {
   presentation_.Resolve(sceneWorld, playerObjectId_);
}

void RaceManagerComponent::OnSceneLoaded(GameEngine::SceneWorld& sceneWorld) {
   OnReferencesChanged(sceneWorld);
   runtimeInitialized_ = false;
   presentation_.CaptureInitialState();
   if (!records_.LoadBestTimes(recordFile_, recordKey_)) {
      Logger::Fail("Cannot load race records for " + recordKey_ + ": " + recordFile_, Logger::LogChannel::Game);
   }
   Restart();
}

void RaceManagerComponent::OnDisable() {
   if (!runtimeInitialized_) return;

   StopRaceAudio();
   auto* brain = GameEngine::EngineContext::GetActiveBrain();
   presentation_.CancelIntro(brain);
   presentation_.RestoreEffects();
   presentation_.SetPlayerLocked(false);
   presentation_.SetCameraMotionPaused(brain, false, 0.0f, startCameraBlendEasing_);
   GameEngine::EngineContext::SetCameraTransition(0.0f, 0.0f);
   stateMachine_.Stop();
   runtimeInitialized_ = false;
   previewState_ = State::Waiting;
}

void RaceManagerComponent::NotifyStart() {
   progress_.Events().start = true;
}

void RaceManagerComponent::NotifyCheckpoint(size_t checkpointIndex) {
   progress_.Events().checkpoints.push_back(checkpointIndex);
}

void RaceManagerComponent::NotifyFinish() {
   progress_.Events().finish = true;
}

void RaceManagerComponent::ApplyGateEvents(State previousState) {
   const auto before = progress_.NextCheckpoint();
   const auto next = progress_.Consume(previousState, checkpointCount_);
   for (size_t index = before; index < progress_.NextCheckpoint(); ++index) {
      Logger::GameInfo(std::format("Race {} checkpoint {}/{}", recordKey_, index + 1, checkpointCount_));
   }
   if (next == previousState) return;
   if (next == State::Running) showStartBannerOnEntry_ = true;
   stateMachine_.RequestState(next);
}

void RaceManagerComponent::EnterFinished() {
   startBannerRemaining_ = 0.0f;
   finishElapsed_ = 0.0f;
   recordUpdateFailed_ =
      progress_.Elapsed() != 0.0f && !records_.AddBestTime(progress_.Elapsed(), recordFile_, recordKey_);

   if (lockPlayerOnFinish_) {
      presentation_.SetPlayerLocked(true);
   }

   presentation_.ShowFinish(finishCameraId_);
   Logger::GameInfo(std::format("Race finished: {} ({:.3f} s)", recordKey_, progress_.Elapsed()));
}

void RaceManagerComponent::NotifyStartFinish() {
   progress_.Events().startFinish = true;
}

void RaceManagerComponent::NotifyStartGateExit() {
   progress_.Events().startExit = true;
}

void RaceManagerComponent::Restart() {
   // 再開始は通常の遷移規則と分け、新しいセッションとして任意の開始方式へ戻す。
   stateMachine_.Stop();
   progress_ = {};
   countdownRemaining_ = countdownSeconds_;
   startBannerRemaining_ = 0.0f;
   finishElapsed_ = 0.0f;
   autoSceneChange_.reset();
   recordUpdateFailed_ = false;
   restartRequested_ = false;
   restartAfterUpdate_ = false;
   const auto& start = GetStartPresentation(startMode_);
   showStartBannerOnEntry_ = start.showBanner;

   // 編集時の読み込みは状態の準備だけに留め、カメラやプレイヤーへ実行時の変更を加えない。
   previewState_ = start.preview;

   if (!runtimeInitialized_) return;

   StopRaceAudio();
   presentation_.CancelIntro(GameEngine::EngineContext::GetActiveBrain());
   GameEngine::EngineContext::SetCameraTransition(0.0f, 0.0f);
   presentation_.RestoreEffects();
   const State initial = start.initial == State::Countdown && introSettings_.enabled ? State::Intro : start.initial;
   stateMachine_.Start(initial);

   stateMachine_.ResolveRequests();
}

bool RaceManagerComponent::RequestRestart() {
   if (GetState() != State::Finished || restartRequested_ || restartScene_.empty()) {
      return false;
   }

   restartRequested_ =
      GameEngine::EngineContext::RequestSceneChange(restartScene_) == GameEngine::SceneRequestStatus::Accepted;

   if (restartRequested_) {
      Logger::GameInfo("Race restart queued: " + restartScene_);
   }

   return restartRequested_;
}

nlohmann::json RaceManagerComponent::Serialize() const {
   const auto entry = std::ranges::find(kStartModes, startMode_, &StartPresentation::mode);
   const char* startModeName = entry != std::end(kStartModes) ? entry->name : "Countdown";

   return nlohmann::json{{"startMode", startModeName}, {"countdownSeconds", countdownSeconds_},
      {"intro", introSettings_.Serialize()}, {"useCountdownCameraPose", useCountdownCameraPose_},
      {"countdownCameraPosition", GameEngine::JsonValue::WriteVector3(countdownCameraPosition_)},
      {"countdownCameraRotation", GameEngine::JsonValue::WriteVector3(countdownCameraRotation_)},
      {"countdownCameraFov", countdownCameraFov_}, {"startCameraBlendSeconds", startCameraBlendSeconds_},
      {"startCameraBlendEasing", kCameraBlendEasingNames[static_cast<size_t>(startCameraBlendEasing_)]},
      {"startTextDuration", startTextDuration_}, {"checkpointCount", checkpointCount_},
      {"playerObjectId", playerObjectId_}, {"finishCameraId", finishCameraId_}, {"restartScene", restartScene_},
      {"recordKey", recordKey_}, {"recordFile", recordFile_}, {"lockPlayerDuringCountdown", lockPlayerDuringCountdown_},
      {"lockPlayerOnFinish", lockPlayerOnFinish_}, {"nextScene", nextScene_}, {"finishDelay", finishDelay_}};
}

nlohmann::json RaceManagerComponent::GetSharedParameters() const {
   return ExtractSharedParameters(
      {"playerObjectId", "finishCameraId", "restartScene", "nextScene", "recordKey", "recordFile", "intro"});
}

void RaceManagerComponent::Deserialize(const nlohmann::json& data) {
   ReadParameters(data);
}

void RaceManagerComponent::ApplySharedParameters(const nlohmann::json& data) {
   ReadParameters(data);
}

void RaceManagerComponent::ReadParameters(const nlohmann::json& data) {
   if (!data.is_object()) return;

   const float countdownSeconds = ReadRaceDuration(data, "countdownSeconds", countdownSeconds_);
   const float startCameraBlendSeconds = ReadRaceDuration(data, "startCameraBlendSeconds", startCameraBlendSeconds_);
   const float startTextDuration = ReadRaceDuration(data, "startTextDuration", startTextDuration_);
   const float finishDelay = ReadRaceDuration(data, "finishDelay", finishDelay_);

   if (data.contains("intro")) {
      introSettings_.Deserialize(data.at("intro"));
   }

   useCountdownCameraPose_ = GameEngine::JsonValue::ReadBool(data, "useCountdownCameraPose", useCountdownCameraPose_);

   if (data.contains("countdownCameraPosition")) {
      countdownCameraPosition_ = GameEngine::JsonValue::ReadVector3(data.at("countdownCameraPosition"));
   }

   if (data.contains("countdownCameraRotation")) {
      countdownCameraRotation_ = GameEngine::JsonValue::ReadVector3(data.at("countdownCameraRotation"));
   }

   countdownCameraFov_ = std::clamp(
      GameEngine::JsonValue::ReadFloat(data, "countdownCameraFov", countdownCameraFov_), 0.017453292f, 3.12413936f);

   if (data.contains("startCameraBlendEasing")) {
      const auto name = GameEngine::JsonValue::ReadString(data, "startCameraBlendEasing", "");
      const auto easing = std::find(kCameraBlendEasingNames.begin(), kCameraBlendEasingNames.end(), name);

      if (easing == kCameraBlendEasingNames.end()) {
         Logger::Fail("Invalid race camera blend easing: " + name, Logger::LogChannel::Game);
      }

      startCameraBlendEasing_ = static_cast<GameEngine::CinemachineBrain::BlendEasing>(easing - kCameraBlendEasingNames.begin());
   }

   if (data.contains("startMode")) {
      const auto startMode = GameEngine::JsonValue::ReadString(data, "startMode", "");

      const auto parsed = std::ranges::find_if(kStartModes, [&](const auto& entry) { return startMode == entry.name; });

      if (parsed == std::end(kStartModes)) {
         Logger::Fail("Invalid race start mode: " + startMode, Logger::LogChannel::Game);
      }

      startMode_ = parsed->mode;
   }

   if (data.contains("checkpointCount") && data.at("checkpointCount").is_number_unsigned()) {
      checkpointCount_ = data.at("checkpointCount").get<size_t>();
   }

   if (data.contains("playerObjectId") && data.at("playerObjectId").is_string()) {
      playerObjectId_ = data.at("playerObjectId").get<std::string>();
   }

   if (data.contains("finishCameraId") && data.at("finishCameraId").is_string()) {
      finishCameraId_ = data.at("finishCameraId").get<std::string>();
   }

   if (data.contains("restartScene") && data.at("restartScene").is_string()) {
      restartScene_ = data.at("restartScene").get<std::string>();
   }

   if (data.contains("recordKey") && data.at("recordKey").is_string()) {
      recordKey_ = data.at("recordKey").get<std::string>();
   }

   if (data.contains("recordFile") && data.at("recordFile").is_string()) {
      recordFile_ = data.at("recordFile").get<std::string>();
   }

   if (data.contains("lockPlayerDuringCountdown") && data.at("lockPlayerDuringCountdown").is_boolean()) {
      lockPlayerDuringCountdown_ = data.at("lockPlayerDuringCountdown").get<bool>();
   }

   if (data.contains("lockPlayerOnFinish") && data.at("lockPlayerOnFinish").is_boolean()) {
      lockPlayerOnFinish_ = data.at("lockPlayerOnFinish").get<bool>();
   }

   if (data.contains("nextScene") && data.at("nextScene").is_string()) {
      nextScene_ = data.at("nextScene").get<std::string>();
   }

   countdownSeconds_ = countdownSeconds;
   startCameraBlendSeconds_ = startCameraBlendSeconds;
   startTextDuration_ = startTextDuration;
   finishDelay_ = finishDelay;
}

void RaceManagerComponent::EnterCountdown() {
   auto* brain = GameEngine::EngineContext::GetActiveBrain();
   presentation_.CancelIntro(brain);
   GameEngine::EngineContext::SetCameraTransition(0.0f, 0.0f);
   presentation_.RestoreEffects();
   countdownRemaining_ = countdownSeconds_;

   if (useCountdownCameraPose_) {
      presentation_.ApplyCountdownCameraPose(
         brain, countdownCameraPosition_, countdownCameraRotation_, countdownCameraFov_);
   }

   presentation_.SetCameraMotionPaused(brain, true, startCameraBlendSeconds_, startCameraBlendEasing_);
   presentation_.SetPlayerLocked(lockPlayerDuringCountdown_);

   if (countdownRemaining_ > 0.0f && HasOwner()) {
      if (auto* source = GetOwner().GetComponent<GameEngine::AudioSourceComponent>()) {
         source->Restart("countdown");
      }
   }

   Logger::GameInfo(std::format("Race countdown started: {} ({:.3f} s)", recordKey_, countdownRemaining_));
}

void RaceManagerComponent::EnterRunning() {
   // シーンの自動再生を使わず、操作解放と計測開始の状態遷移にBGMの先頭を合わせる。
   if (HasOwner()) {
      if (auto* bgm = GetOwner().GetComponent<GameEngine::BgmComponent>()) {
         bgm->Restart();
      }
   }

   // カウントダウン時間は走行記録へ含めず、開始時点を0秒として計測し直す。
   presentation_.SetCameraMotionPaused(
      GameEngine::EngineContext::GetActiveBrain(), false, startCameraBlendSeconds_, startCameraBlendEasing_);
   progress_ = {};
   startBannerRemaining_ = showStartBannerOnEntry_ ? startTextDuration_ : 0.0f;
   presentation_.SetPlayerLocked(false);
   Logger::GameInfo("Race timer started: " + recordKey_);
}

void RaceManagerComponent::StopRaceAudio() {
   if (!HasOwner()) return;

   if (auto* source = GetOwner().GetComponent<GameEngine::AudioSourceComponent>()) {
      source->StopAll();
   }

   if (auto* bgm = GetOwner().GetComponent<GameEngine::BgmComponent>()) {
      bgm->Stop();
   }
}





} // namespace App
