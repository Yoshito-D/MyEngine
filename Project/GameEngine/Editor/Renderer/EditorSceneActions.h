#pragma once
#ifdef USE_IMGUI
#include <string>
#include <functional>

namespace GameEngine {
class EditorSceneContext;
class EditorSceneSession;

/// @brief 未保存の編集を確認し、シーン切り替えと終了要求を確定する。
class EditorSceneActions {
public:
   /// @brief 指定したシーンを開く。現在のシーンなら再読み込みを要求する。
   void RequestSceneOpen(const std::string& name, bool reload);
   /// @brief 終了確認を予約する。
   void RequestApplicationClose();
   /// @brief 編集を確定してから必要に応じて保存確認を表示する。
   void Draw(EditorSceneSession* session, const std::function<void(EditorSceneContext&)>& finish);

private:
   enum class PendingAction {
      OpenScene,
      ReloadScene,
      CloseApplication,
      SaveAfterPlayStop
   };
   void ApplyPendingAction();
   bool SavePendingChanges(EditorSceneContext& context, EditorSceneSession& session);
   std::string editorPendingSceneName_;                           ///< 未保存確認後に読み込む予定のシーン名。
   PendingAction editorPendingAction_ = PendingAction::OpenScene; ///< 保存確認後に実行する操作。
   std::string editorSaveError_;                                  ///< 保存または編集シーンの復元に失敗した理由。
   bool editorUnsavedDialogRequested_ = false;                    ///< 未保存の変更を扱う確認ダイアログの表示要求。
};
} // namespace GameEngine
#endif
