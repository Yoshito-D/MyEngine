#include "GameEngine/pch.h"
#ifdef USE_IMGUI
#include "GameEngine/Editor/Renderer/EditorSceneActions.h"
#include "GameEngine/Editor/EditorSceneContext.h"
#include "GameEngine/Framework/EngineContext.h"
#include "GameEngine/Editor/ImGui/ImGuiHelper.h"
#include "GameEngine/Scene/Scene.h"
#include "GameEngine/Editor/EditorSceneSession.h"
#include "GameEngine/Assets/ParameterAssetStore.h"
#include "GameEngine/Scene/SceneManager.h"
#include "GameEngine/Utility/Logger.h"
#include "imgui.h"

namespace GameEngine {
namespace {
const char* Tr(const char* japanese, const char* english) {
   return ImGuiHelper::Localize({japanese, english});
}
}

void EditorSceneActions::RequestSceneOpen(const std::string& name, bool reload) {
   if (EngineContext::IsSceneTransitioning() || !EngineContext::IsPlayModeEdit()) return;
   const auto* scene = EngineContext::GetCurrentScene();
   editorPendingSceneName_ = name;
   editorPendingAction_ =
      reload || (scene && name == scene->GetDefinition().name) ? PendingAction::ReloadScene : PendingAction::OpenScene;
   editorUnsavedDialogRequested_ = true;
}

void EditorSceneActions::RequestApplicationClose() {
   if (editorPendingAction_ == PendingAction::SaveAfterPlayStop) return;

   editorPendingAction_ = PendingAction::CloseApplication;
   editorUnsavedDialogRequested_ = true;
}

void EditorSceneActions::ApplyPendingAction() {
   if (editorPendingAction_ == PendingAction::CloseApplication) {
      PostQuitMessage(0);
      return;
   }
   auto* manager = EngineContext::GetSceneManager();
   if (!manager) return;
   const auto status = editorPendingAction_ == PendingAction::ReloadScene
                          ? manager->RequestReload()
                          : manager->RequestSceneChange(editorPendingSceneName_);
   if (status != SceneRequestStatus::Accepted) {
      Logger::Error("Scene request rejected: " + manager->GetLastRequestError(), Logger::LogChannel::Editor);
   }
}

void EditorSceneActions::Draw(EditorSceneSession* session, const std::function<void(EditorSceneContext&)>& finish) {
   if (EngineContext::IsSceneTransitioning()) return;
   if (!session || !session->GetContext()) {
      if (editorUnsavedDialogRequested_ && editorPendingAction_ == PendingAction::CloseApplication) PostQuitMessage(0);
      return;
   }
   auto& context = *session->GetContext();
   if (editorUnsavedDialogRequested_) {
      editorUnsavedDialogRequested_ = false;
      editorSaveError_.clear();

      if (EngineContext::IsPlayModeEdit()) {
         finish(context);
         session->FinishViewportEdits();
      }

      const bool closing = editorPendingAction_ == PendingAction::CloseApplication;
      if (!session->HasUnsavedScene() && (!closing || EngineContext::GetParameterAssetStore().GetDirtyIds().empty())) {
         ApplyPendingAction();
         return;
      }

      ImGui::OpenPopup("Unsaved Scene");
   }

   if (!ImGui::BeginPopupModal("Unsaved Scene", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

   const bool restoreRequested = editorPendingAction_ == PendingAction::SaveAfterPlayStop;

   if (restoreRequested) {
      editorPendingAction_ = PendingAction::CloseApplication;

      if (EngineContext::IsInPlayMode()) {
         editorSaveError_ = EngineContext::GetSceneManager()->GetLastResult().message;
      }
   }

   const bool closing = editorPendingAction_ == PendingAction::CloseApplication;
   ImGui::TextWrapped("%s", closing
                               ? Tr("終了前にシーンと共通設定の変更を保存しますか？",
                                    "Save scene and shared settings changes before exiting?")
                               : Tr("シーンを開く前に変更を保存しますか？", "Save changes before opening the scene?"));

   const bool save = ImGui::Button(Tr("保存", "Save")) || (restoreRequested && EngineContext::IsPlayModeEdit());

   if (save && SavePendingChanges(context, *session)) {
      ApplyPendingAction();
      ImGui::CloseCurrentPopup();
   }

   ImGui::SameLine();

   if (ImGui::Button(Tr("破棄", "Discard"))) {
      ApplyPendingAction();
      ImGui::CloseCurrentPopup();
   }

   ImGui::SameLine();

   if (ImGui::Button(Tr("キャンセル", "Cancel"))) {
      ImGui::CloseCurrentPopup();
   }

   if (!editorSaveError_.empty()) {
      ImGui::TextWrapped("%s", editorSaveError_.c_str());
   }

   ImGui::EndPopup();
}

bool EditorSceneActions::SavePendingChanges(EditorSceneContext& context, EditorSceneSession& session) {
   if (session.HasUnsavedScene()) {
      if (EngineContext::IsInPlayMode()) {
         // 再生中のワールドを保存しないよう、開始時の編集シーンが復元された次のフレームまで待つ。
         EngineContext::RequestPlayModeStop();
         editorPendingAction_ = PendingAction::SaveAfterPlayStop;
         return false;
      }

      if (!context.Save()) {
         editorSaveError_ = context.GetLastStatusMessage();
         return false;
      }
   }

   // シーン切替をまたいで保持される共通設定は、アプリ終了時にまとめて保存する。
   auto& parameters = EngineContext::GetParameterAssetStore();

   if (editorPendingAction_ == PendingAction::CloseApplication && !parameters.SaveAll()) {
      editorSaveError_ = parameters.GetLastError();
      return false;
   }

   return true;
}

} // namespace GameEngine
#endif
