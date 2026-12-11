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
#include "GameEngine/Object/Component/Base/TransformComponent.h"
#include "GameEngine/Utility/JsonFile.h"
#endif

#include <algorithm>
#include <fstream>

namespace GameEngine {

#ifdef USE_IMGUI
namespace {
constexpr std::int32_t kSceneJsonIndentSize = 3;

bool PatchObjectComponentData(nlohmann::json& objectData, const std::string& objectId,
   const std::string& componentTypeName, const nlohmann::json& componentData, const std::string& parentEntityId) {
   if (!objectData.is_object()) {
      return false;
   }

   const std::string serializedObjectId = objectData.value("id", "");

   if (serializedObjectId != objectId || !objectData.contains("components") ||
       !objectData.at("components").is_array()) {
      return false;
   }

   // 対象Componentの型固有dataだけを差し替え、他Componentと有効状態はPlay開始時の値を保つ。
   for (auto& componentEntry : objectData["components"]) {
      if (!componentEntry.is_object() || componentEntry.value("typeName", "") != componentTypeName) {
         continue;
      }

      // enabledはゲーム進行中に一時変更されるため、保存開始時の値を維持する。
      componentEntry["data"] = componentData;

      if (componentTypeName == TransformComponent::kTypeName) {
         // Object直下の親IDは復元時にTransformの値より後から適用されるため、両方を同期する。
         objectData["parentId"] = parentEntityId;
      }

      return true;
   }

   return false;
}

bool PatchSceneComponentData(nlohmann::json& sceneData, const std::string& objectId,
   const std::string& componentTypeName, const nlohmann::json& componentData, const std::string& parentEntityId) {
   if (!sceneData.is_object() || !sceneData.contains("objects") || !sceneData.at("objects").is_array()) {
      return false;
   }

   for (auto& object : sceneData["objects"]) {
      if (PatchObjectComponentData(object, objectId, componentTypeName, componentData, parentEntityId)) {
         return true;
      }
   }

   return false;
}

bool LoadSceneJsonFile(const std::filesystem::path& filePath, nlohmann::json& sceneData) {
   std::ifstream file(filePath);

   if (!file.is_open()) {
      return false;
   }

   try {
      file >> sceneData;
   } catch (...) {
      return false;
   }
   return sceneData.is_object();
}

} // namespace
#endif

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

   const IObjectComponent* component = object.GetComponentByTypeName(componentTypeName);

   if (!component) {
      return reportFailure("component is not attached to Entity " + object.GetEntityId());
   }

   // 停止時の復元元はコピー上で先に試し、Serialize/Patch失敗時に現在のSnapshotを汚さない。
   nlohmann::json componentData;
   nlohmann::json patchedSnapshot = editorSceneSnapshot_;
   try {
      componentData = component->GetSceneParameters();

      if (!PatchSceneComponentData(
             patchedSnapshot, object.GetEntityId(), componentTypeName, componentData, object.GetParentEntityId())) {
         return reportFailure("component was not present when play mode started");
      }
   } catch (...) {
      return reportFailure("component serialization failed");
   }

   Scene* scene = EngineContext::GetCurrentScene();
   EditorSceneContext* editorContext = EngineContext::GetEditorSceneContext();

   if (!scene || !editorContext) {
      return reportFailure("editor scene context is not available");
   }

   if (scene->GetDefinition().name != playStartDefinition_.name) {
      return reportFailure("current scene differs from the play mode starting scene");
   }

   // ディスクはPlay開始後に外部編集された可能性があるため、開始時Snapshotを丸ごと保存せず、
   // 最新ファイルへ対象Componentだけをパッチする。
   const std::filesystem::path sceneFilePath = editorContext->GetSceneFilePath();
   nlohmann::json savedSceneData;

   if (!LoadSceneJsonFile(sceneFilePath, savedSceneData)) {
      return reportFailure("could not load " + sceneFilePath.generic_string());
   }

   try {
      if (!PatchSceneComponentData(
             savedSceneData, object.GetEntityId(), componentTypeName, componentData, object.GetParentEntityId())) {
         return reportFailure("component was not found in " + sceneFilePath.generic_string());
      }
      // 再生中だけの親や外部編集で生じた循環を、ディスクと停止時の復元元の両方で拒否する。
      if (!SceneWorld::IsValidSnapshot(patchedSnapshot) || !SceneWorld::IsValidSnapshot(savedSceneData)) {
         return reportFailure("invalid scene after patching " + sceneFilePath.generic_string() + ", object=" +
                              object.GetEntityId() + ", parent=" + object.GetParentEntityId());
      }
   } catch (...) {
      return reportFailure("saved scene data is invalid");
   }

   if (!SaveJsonFileAtomically(sceneFilePath, savedSceneData, kSceneJsonIndentSize)) {
      return reportFailure("could not write " + sceneFilePath.generic_string());
   }

   // ディスク保存が成功してから停止時の復元元を更新し、両者の不整合を避ける。
   editorSceneSnapshot_ = std::move(patchedSnapshot);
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
   if (Scene* scene = sceneManager.GetCurrentScene()) {
      if (EditorSceneContext* editorContext = EngineContext::GetEditorSceneContext()) {
         editorSceneSnapshot_ = editorContext->SerializeToJson();
         hasEditorSceneSnapshot_ = editorSceneSnapshot_.is_object();
         playStartSceneWasDirty_ = editorContext->IsDirty();

         // UI演出やカメラ切替が変更する前に編集状態を退避しておく。
         editorContext->RefreshReferences(true);
         if (auto* session = EngineContext::GetEditorSceneSession()) {
            session->BeginPlay();
         }
      }
   }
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
