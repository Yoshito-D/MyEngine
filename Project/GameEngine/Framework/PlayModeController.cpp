#include "GameEngine/pch.h"
#include "GameEngine/Utility/NamedValue.h"
#include <cstdint>
#include "GameEngine/Framework/PlayModeController.h"
#include "GameEngine/Object/Component/Audio/AudioSceneLifecycle.h"
#include "GameEngine/Audio/Audio.h"

#include "GameEngine/Framework/EngineContext.h"
#include "GameEngine/Scene/SceneManager.h"
#include "GameEngine/Scene/Scene.h"
#include "GameEngine/Utility/Logger.h"

#ifdef USE_IMGUI
#include "GameEngine/Editor/EditorSceneContext.h"
#include "GameEngine/Editor/EditorSceneSession.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Editor/ScenePersistence.h"
#endif

#include <algorithm>

namespace GameEngine {

const char* ToString(PlayMode mode) {
   constexpr GameEngine::NamedValue<PlayMode> kNames[] = {
      {"Playing", PlayMode::Playing},
      {"Paused", PlayMode::Paused},
      {"Edit", PlayMode::Edit},
   };
   return GameEngine::NameForValue(mode, kNames, "Edit");
}

void PlayModeController::RequestPlay() {
   // UIイベント中に直接モードを変えず、フレーム境界のProcessRequestsで状態遷移を確定する。
   if (mode_ == PlayMode::Paused) {
      resumeRequested_ = true;
      return;
   }

   playRequested_ = true;
}

void PlayModeController::RequestStop() {
   stopRequested_ = true;
}

void PlayModeController::RequestPause() {
   pauseRequested_ = true;
}

void PlayModeController::RequestResume() {
   resumeRequested_ = true;
}

void PlayModeController::RequestStep() {
   stepRequested_ = true;
}

#ifdef USE_IMGUI
bool PlayModeController::SaveComponent(Object& object, const std::string& componentTypeName) {
   auto reportFailure = [](const std::string& reason) {
      Logger::Error("Play mode component save failed: " + reason, Logger::LogChannel::Editor);
      return false;
   };

   if (mode_ == PlayMode::Edit || !hasEditorSceneSnapshot_) {
      return reportFailure("play mode snapshot is not available");
   }

   if (componentTypeName.empty() || object.GetEntityId().empty()) {
      return reportFailure("component type or Entity ID is empty");
   }

   Scene* scene = EngineContext::GetCurrentScene();
   EditorSceneContext* editorContext = EngineContext::GetEditorSceneContext();

   if (!scene || !editorContext) {
      return reportFailure("editor scene context is not available");
   }

   if (scene->GetDefinition().name != playStartDefinition_.name) {
      return reportFailure("current scene differs from the play mode starting scene");
   }

   try {
      SaveSceneComponent(editorContext->GetSceneFilePath(), editorSceneSnapshot_, object, componentTypeName);
   } catch (const std::exception& error) {
      return reportFailure(error.what());
   }
   Logger::Info(
      "Play mode component saved: " + object.GetEntityId() + "/" + componentTypeName, Logger::LogChannel::Editor);
   return true;
}
#endif

void PlayModeController::ProcessRequests(SceneManager& sceneManager, float realDeltaTime) {
#ifdef USE_IMGUI
   // ゲーム更新より前に削除・差し替え済みComponentへのキャッシュを切り離す。
   if (auto* scene = sceneManager.GetCurrentScene()) {
      if (auto* context = EngineContext::GetEditorSceneContext()) {
         context->RefreshReferences();
      }
   }
#endif
   // 毎フレーム既定値を「更新しない/時間0」に戻し、PlayingまたはStepが成立した場合だけ有効化する。
   shouldRunRuntimeUpdate_ = false;
   gameDeltaTime_ = 0.0f;
   const auto previousMode = mode_;

   // Stopは同フレームのPlay/Pause/Resumeより優先し、Snapshot復元後に別状態へ遷移しないようにする。
   if (stopRequested_) {
      StopPlaying(sceneManager);
      ClearTransitionRequests();
   } else {
      if (playRequested_) {
         if (mode_ == PlayMode::Edit) {
            StartPlaying(sceneManager);
         } else if (mode_ == PlayMode::Paused) {
            mode_ = PlayMode::Playing;
         }
      }

      if (pauseRequested_ && mode_ == PlayMode::Playing) {
         mode_ = PlayMode::Paused;
      }

      if (resumeRequested_ && mode_ == PlayMode::Paused) {
         mode_ = PlayMode::Playing;
      }
   }

   // Step要求はPaused時だけ一度消費する。Playing中の誤操作を後のPauseまで持ち越さない。
   const bool consumeStep = stepRequested_ && mode_ == PlayMode::Paused;
   ClearTransitionRequests();

   if (mode_ != previousMode) {
      Logger::Info(std::string("Playback mode: ") + ToString(previousMode) + " -> " + ToString(mode_) + " (" +
         sceneManager.GetCurrentSceneName() + ")", Logger::LogChannel::Editor);
   }

   if (mode_ == PlayMode::Playing) {
      // 通常再生は実フレーム時間、Stepは再現性のある固定時間を使い、どちらもtimeScaleを最後に適用する。
      gameDeltaTime_ = realDeltaTime * timeScale_;
      shouldRunRuntimeUpdate_ = true;
   } else if (consumeStep) {
      gameDeltaTime_ = stepDeltaTime_ * timeScale_;
      shouldRunRuntimeUpdate_ = true;
      Logger::Debug("Playback advanced one frame: " + sceneManager.GetCurrentSceneName(), Logger::LogChannel::Editor);
   }
}

void PlayModeController::SetTimeScale(float timeScale) {
   // 負の時間は各Componentが想定していないため0に制限し、一時停止相当として扱う。
   timeScale_ = std::max(0.0f, timeScale);
}

void PlayModeController::StopForSceneInitialization() {
   const PlayMode previousMode = mode_;
   mode_ = PlayMode::Edit;
   shouldRunRuntimeUpdate_ = false;
   gameDeltaTime_ = 0.0f;
   ClearTransitionRequests();
   EngineContext::SetGameDeltaTime(gameDeltaTime_);

   audio_.SetGamePaused(previousMode != PlayMode::Edit, previousMode != PlayMode::Edit);

   // シーン遷移は同じPlayセッションの一部。開始Snapshotは明示的なStopまで保持する。
   playRequested_ = previousMode != PlayMode::Edit;
   pauseRequested_ = previousMode == PlayMode::Paused;
}

void PlayModeController::StartPlaying(SceneManager& sceneManager) {
   if (mode_ != PlayMode::Edit) return;

   if (hasPlaySession_) {
      mode_ = PlayMode::Playing;

      audio_.SetGamePaused(false, false);

      if (auto* scene = sceneManager.GetCurrentScene()) {
         BeginSceneAudio(scene->GetSceneWorld());
      }
      return;
   }

   // 再生中の変更を破棄できるよう、開始シーン名・完全Snapshot・Dirty状態を一組で保存する。
   if (auto* scene = sceneManager.GetCurrentScene()) {
      playStartDefinition_ = scene->GetDefinition();
   }
   editorSceneSnapshot_ = nlohmann::json();
   hasEditorSceneSnapshot_ = false;
   playStartSceneWasDirty_ = false;

#ifdef USE_IMGUI
   if (sceneManager.IsSceneTransitioning()) return;

   auto* editorContext = EngineContext::GetEditorSceneContext();
   auto* session = EngineContext::GetEditorSceneSession();

   if (!editorContext || !session) return;

   session->FinishViewportEdits();

   if (!editorContext->PreparePlay(editorSceneSnapshot_)) return;

   hasEditorSceneSnapshot_ = true;
   playStartSceneWasDirty_ = editorContext->IsDirty();
   session->BeginPlay(editorSceneSnapshot_);
#endif

   hasPlaySession_ = true;

   // Snapshot取得後にPlayingへ移し、Serialize中の処理からはまだEdit状態として見えるようにする。
   mode_ = PlayMode::Playing;

   audio_.SetGamePaused(false, false);
   audio_.StopPreviews();

   if (auto* scene = sceneManager.GetCurrentScene()) {
      BeginSceneAudio(scene->GetSceneWorld());
   }
}

void PlayModeController::StopPlaying(SceneManager& sceneManager) {
   if (mode_ == PlayMode::Edit && !hasPlaySession_) return;

#ifdef USE_IMGUI
   if (!playStartDefinition_.name.empty() && hasEditorSceneSnapshot_) {
      // 復元時のライフサイクル通知に再生の再開を要求させない。準備が失敗した場合は元のモードへ戻す。
      const auto previousMode = mode_;
      mode_ = PlayMode::Edit;
      auto* session = EngineContext::GetEditorSceneSession();
      if (session) {
         session->SetRestoreEditingStateOnAttach(true);
      }

      const auto result = sceneManager.RestoreSnapshot({playStartDefinition_, editorSceneSnapshot_});
      if (result.status == SceneLoadStatus::Rejected) {
         if (session) {
            session->SetRestoreEditingStateOnAttach(false);
         }
         mode_ = previousMode;
         return;
      }

      if (result) {
         if (auto* context = EngineContext::GetEditorSceneContext()) {
            if (playStartSceneWasDirty_) {
               context->MarkDirty();
            } else {
               context->ClearDirty();
            }
         }
      }
   } else
#endif
   {
      sceneManager.CancelTransition();
      mode_ = PlayMode::Edit;
   }

   audio_.StopGameAudio();
   audio_.StopPreviews();
   ClearPlaySessionState();
}

void PlayModeController::ClearTransitionRequests() {
   playRequested_ = false;
   stopRequested_ = false;
   pauseRequested_ = false;
   resumeRequested_ = false;
   stepRequested_ = false;
}

void PlayModeController::ClearPlaySessionState() {
   hasPlaySession_ = false;
   playStartDefinition_.name.clear();
   editorSceneSnapshot_ = nlohmann::json();
   hasEditorSceneSnapshot_ = false;
   playStartSceneWasDirty_ = false;
}

} // namespace GameEngine
