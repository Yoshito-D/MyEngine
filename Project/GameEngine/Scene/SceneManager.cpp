#include "GameEngine/pch.h"
#include "GameEngine/Scene/SceneManager.h"
#include "GameEngine/Audio/Audio.h"
#include "GameEngine/Graphics/Renderer/Renderer.h"
#include "GameEngine/Input/InputBinding.h"
#include "GameEngine/Object/Component/Audio/AudioSceneLifecycle.h"
#include "GameEngine/Utility/Logger.h"
#include <fstream>
#include <utility>

namespace GameEngine {
SceneManager::SceneManager(
   SceneCatalog& catalog, AssetManager& assets, Audio& audio, GraphicsDevice& device, CameraManager& cameras,
   Renderer& renderer)
   : assets_(assets), audio_(audio), device_(device), cameras_(cameras), renderer_(renderer), catalog_(catalog) {
   ConfigureTransitionStates();
   transitionMachine_.Start(TransitionState::Idle);
}

void SceneManager::ConfigureTransitionStates() {
   transitionMachine_.AddState(TransitionState::Idle, {.onEnter = [this]() {
      elapsed_ = opacity_ = 0.0f;
      renderer_.SetSceneTransitionOpacity(opacity_);
   }});

   StateMachine<TransitionState>::State fadingOut = {
      .onEnter =
         [this]() {
            elapsed_ = opacity_ * kTransitionDuration;
            transitionUpdateTime_ = std::chrono::steady_clock::now();
         },
      .onUpdate = [this](float seconds) { UpdateFade(seconds, true); },
   };
   transitionMachine_.AddState(TransitionState::FadingOut, std::move(fadingOut));
   transitionMachine_.AddState(TransitionState::WaitingForCommit, {});
   transitionMachine_.AddState(TransitionState::PreparingFadeIn, {.onEnter = [this]() {
      elapsed_ = 0.0f;
      opacity_ = 1.0f;
      renderer_.SetSceneTransitionOpacity(opacity_);
   }});

   StateMachine<TransitionState>::State fadingIn = {
      .onEnter =
         [this]() {
            elapsed_ = 0.0f;
            transitionUpdateTime_ = std::chrono::steady_clock::now();
         },
      .onUpdate = [this](float seconds) { UpdateFade(seconds, false); },
   };
   transitionMachine_.AddState(TransitionState::FadingIn, std::move(fadingIn));
   transitionMachine_.SetTransitionRule(
      TransitionState::Idle, {TransitionState::FadingOut, TransitionState::PreparingFadeIn});
   transitionMachine_.SetTransitionRule(TransitionState::FadingOut, {TransitionState::WaitingForCommit});
   transitionMachine_.SetTransitionRule(TransitionState::WaitingForCommit, {});
   transitionMachine_.SetTransitionRule(TransitionState::PreparingFadeIn, {TransitionState::FadingIn});
   transitionMachine_.SetTransitionRule(TransitionState::FadingIn, {TransitionState::Idle});
}

void SceneManager::UpdateFade(float deltaTime, bool fadingOut) {
   elapsed_ += deltaTime;
   const float progress = std::clamp(elapsed_ / kTransitionDuration, 0.0f, 1.0f);
   opacity_ = fadingOut ? progress : 1.0f - progress;
   renderer_.SetSceneTransitionOpacity(opacity_);

   if (progress >= 1.0f) {
      Logger::Debug(fadingOut ? "Scene fade-out complete" : "Scene fade-in complete");
      transitionMachine_.RequestState(fadingOut ? TransitionState::WaitingForCommit : TransitionState::Idle);
   }
}

SceneManager::~SceneManager() {
   // 例外による終了時は、アプリケーション所有の通知先が先に破棄されている可能性がある。
   beforeReplace_ = {};
   Finalize();
}

void SceneManager::SetLifecycleCallbacks(std::function<void()> before,
   std::function<void(Scene&, const SceneSnapshot&)> after) {
   beforeReplace_ = std::move(before);
   afterReplace_ = std::move(after);
}

std::string SceneManager::GetCurrentSceneName() const {
   return currentScene_ ? currentScene_->GetDefinition().name : std::string{};
}

bool SceneManager::IsSceneTransitioning() const {
   return replacing_ || pending_.has_value() || transitionMachine_.GetCurrentState() != TransitionState::Idle;
}

SceneLoadResult SceneManager::Report(SceneLoadStatus status, std::string message) {
   lastRequestError_.clear();
   lastResult_ = {status, std::move(message)};

   if (status == SceneLoadStatus::Succeeded) {
      Logger::Info(lastResult_.message);
   } else {
      Logger::Error(lastResult_.message);
   }

   return lastResult_;
}

bool SceneManager::ReadScene(const std::string& name, SceneSnapshot& snapshot, std::string& failure) {
   try {
      if (!catalog_.Reload()) {
         throw std::runtime_error(catalog_.GetLastError());
      }
      const auto* definition = catalog_.Find(name);

      if (!definition) {
         throw std::runtime_error("Scene is not registered: " + name);
      }

      Logger::Debug("Reading scene " + name + ": " + definition->filePath.generic_string());
      std::ifstream file(definition->filePath);

      if (!file) {
         throw std::runtime_error("Could not open scene: " + definition->filePath.generic_string());
      }
      snapshot.definition = *definition;
      file >> snapshot.data;

      if (!SceneWorld::IsValidSnapshot(snapshot.data)) {
         throw std::runtime_error("Invalid scene structure or component registration: " + name);
      }
      return true;
   } catch (const std::exception& error) {
      failure = error.what();
      return false;
   }
}

SceneLoadResult SceneManager::LoadInitialScene(const std::string& name) {
   if (currentScene_ || replacing_) {
      return Report(SceneLoadStatus::Rejected, "Startup scene is already loaded");
   }
   SceneSnapshot snapshot;

   std::string failure;

   if (!ReadScene(name, snapshot, failure)) {
      return Report(SceneLoadStatus::Fatal, std::move(failure));
   }
   return Replace(snapshot);
}

SceneRequestStatus SceneManager::RequestSceneChange(const std::string& name) {
   if (!currentScene_ || lastResult_.status == SceneLoadStatus::Fatal) {
      lastRequestError_ = "Scene manager is unavailable";
      return SceneRequestStatus::Unavailable;
   }

   if (IsSceneTransitioning()) {
      lastRequestError_ = "Scene transition is already pending";
      return SceneRequestStatus::Busy;
   }

   SceneSnapshot snapshot;

   if (!ReadScene(name, snapshot, lastRequestError_)) {
      Logger::Error(lastRequestError_);
      return SceneRequestStatus::InvalidTarget;
   }

   // 予約時に読込と検証を済ませ、暗転後のフレーム境界では確定済みスナップショットを適用する。
   pending_ = std::move(snapshot);
   lastRequestError_.clear();
   Logger::Info("Scene change queued: " + GetCurrentSceneName() + " -> " + name);
   return SceneRequestStatus::Accepted;
}

std::shared_ptr<const SceneLoadResult> SceneManager::RequestTrackedSceneChange(const std::string& name) {
   auto result = std::make_shared<SceneLoadResult>();
   if (RequestSceneChange(name) == SceneRequestStatus::Accepted) {
      result->status = SceneLoadStatus::Pending;
      pendingResult_ = result;
   } else {
      *result = {SceneLoadStatus::Rejected, lastRequestError_};
   }
   return result;
}

SceneRequestStatus SceneManager::RequestReload() {
   return RequestSceneChange(GetCurrentSceneName());
}

SceneLoadResult SceneManager::RestoreSnapshot(const SceneSnapshot& snapshot) {
   if (replacing_) {
      return Report(SceneLoadStatus::Rejected, "Scene replacement is already running");
   }
   return Replace(snapshot);
}

SceneLoadResult SceneManager::Replace(const SceneSnapshot& snapshot) {
   if (replacing_) {
      return Report(SceneLoadStatus::Rejected, "Reentrant scene replacement");
   }

   replacing_ = true;
   struct ReplacementScope {
      bool& replacing;
      ~ReplacementScope() { replacing = false; }
   } replacement{replacing_};

   const auto failureStatus = currentScene_ ? SceneLoadStatus::Rejected : SceneLoadStatus::Fatal;
   auto candidate = std::make_unique<Scene>(snapshot.definition, assets_, device_, *renderer_.GetPipelineManager());
   auto& postProcess = *renderer_.GetPostProcessManager();
   nlohmann::json previousRenderSettings;

   try {
      Logger::Debug("Preparing scene assets and world: " + snapshot.definition.name);
      // 構築・参照解決が失敗しても、現在のワールドとカメラは接続したままにする。
      if (!Scene::PrepareAssets(snapshot.data, assets_) || !candidate->Initialize(snapshot.data)) {
         return Report(failureStatus, "Could not prepare scene: " + snapshot.definition.name);
      }

      previousRenderSettings = postProcess.SerializeSceneState();

      if (!postProcess.ApplySceneState(snapshot.data.value("renderSettings", nlohmann::json::object()))) {
         return Report(failureStatus, "Invalid render settings for scene: " + snapshot.definition.name);
      }
   } catch (const std::exception& error) {
      return Report(failureStatus, "Could not prepare scene " + snapshot.definition.name + ": " + error.what());
   }

   auto previous = std::exchange(currentScene_, std::move(candidate));
   cameras_.SetActiveBrain(currentScene_->GetSceneWorld().GetCameraBrain());

   renderer_.SetCameraTransition(0.0f, 0.0f, {}, {}, 0.0f);
   renderer_.SetOverlayBackgroundBlur(0.0f);

   try {
      Logger::Debug("Activating scene: " + snapshot.definition.name);
      currentScene_->Activate();
   } catch (const std::exception& error) {
      currentScene_.reset();
      currentScene_ = std::move(previous);
      cameras_.SetActiveBrain(currentScene_ ? currentScene_->GetSceneWorld().GetCameraBrain() : nullptr);

      if (!postProcess.ApplySceneState(previousRenderSettings)) {
         return Report(SceneLoadStatus::Fatal, "Could not restore the previous scene's render settings");
      }

      return Report(failureStatus, "Could not activate scene " + snapshot.definition.name + ": " + error.what());
   }

   CancelTransition();
   audio_.StopPreviews();
   const bool sceneAudioAvailable = audio_.IsAvailable();

   if (sceneAudioAvailable) {
      // 旧シーンのBGM所有者の解放だけで再生を打ち切らず、新シーンの要求を確認する。
      audio_.BeginBgmSceneChange();
   }

   try {
      if (previous && beforeReplace_) {
         beforeReplace_();
      }

      previous.reset();

      if (afterReplace_) {
         afterReplace_(*currentScene_, snapshot);
      }
   } catch (const std::exception& error) {
      if (sceneAudioAvailable) {
         audio_.EndBgmSceneChange(false);
      }

      return Report(SceneLoadStatus::Fatal, "Could not reconnect scene " + snapshot.definition.name + ": " + error.what());
   }

   if (sceneAudioAvailable) {
      audio_.EndBgmSceneChange(HasSceneBgmRequest(currentScene_->GetSceneWorld()));
   }

#ifndef USE_IMGUI
   // 旧シーンのポーズを引き継ぐと、新しいシーンのBGMや自動再生SEの生成が拒否される。
   audio_.SetGamePaused(false, false);
   BeginSceneAudio(currentScene_->GetSceneWorld());
#endif

   BeginFadeIn();
   return Report(SceneLoadStatus::Succeeded, "Loaded scene: " + snapshot.definition.name);
}

void SceneManager::UpdateTransitionFade() {
   const auto state = transitionMachine_.GetCurrentState();

   if (state != TransitionState::FadingOut && state != TransitionState::FadingIn) return;

   // フレームのデルタタイムには開始前のシーン読込も含まれるため、フェード自身の基準時刻から計測する。
   const auto now = std::chrono::steady_clock::now();
   const float deltaTime = std::chrono::duration<float>(now - transitionUpdateTime_).count();
   transitionUpdateTime_ = now;
   transitionMachine_.Update(deltaTime);
   transitionMachine_.ResolveRequests();
}

void SceneManager::CommitPendingSceneChange() {
   if (replacing_) return;

   // 最初の描画で発生する資源準備も暗転中に済ませ、表示できる状態になってから復帰時間を計測する。
   if (transitionMachine_.GetCurrentState() == TransitionState::PreparingFadeIn) {
      transitionMachine_.RequestState(TransitionState::FadingIn);
      transitionMachine_.ResolveRequests();
      Logger::Debug("Scene fade-in started: " + GetCurrentSceneName());
   }

   // 暗転完了と予約の両方が揃ったフレーム境界でのみ、シーンの実体を入れ替える。
   if (transitionMachine_.GetCurrentState() == TransitionState::WaitingForCommit && pending_) {
      auto snapshot = std::move(*pending_);
      pending_.reset();
      // 置換が旧シーンを破棄しても結果を確定できるよう、この予約の通知先を保持する。
      auto completion = std::move(pendingResult_);
      const auto result = Replace(snapshot);
      if (completion) {
         *completion = result;
      }

      if (result.status == SceneLoadStatus::Rejected) {
         CancelTransition();
         BeginFadeIn();
      }
   } else if (pending_ && transitionMachine_.GetCurrentState() == TransitionState::Idle) {
      transitionMachine_.RequestState(TransitionState::FadingOut);
      transitionMachine_.ResolveRequests();
      Logger::Debug("Scene fade-out started: " + GetCurrentSceneName());
   }
}

void SceneManager::CancelTransition() {
   if (pendingResult_) {
      *pendingResult_ = {SceneLoadStatus::Rejected, "Scene change cancelled: " + pending_->definition.name};
      pendingResult_.reset();
   }
   pending_.reset();
   // 取消は通常の遷移規則にかかわらず、予約と表示を初期状態へ戻す。
   transitionMachine_.Stop();
   transitionMachine_.Start(TransitionState::Idle);
}

void SceneManager::BeginFadeIn() {
   transitionMachine_.RequestState(TransitionState::PreparingFadeIn);
   transitionMachine_.ResolveRequests();
}

void SceneManager::Finalize() {
   CancelTransition();

   if (currentScene_ && beforeReplace_) {
      beforeReplace_();
   }
   cameras_.SetActiveBrain(nullptr);
   currentScene_.reset();
}
}
