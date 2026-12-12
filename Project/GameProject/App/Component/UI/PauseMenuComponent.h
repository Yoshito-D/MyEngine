#pragma once

#ifdef USE_IMGUI
#include "GameEngine/Editor/IEditorInspectable.h"
#endif

#include "GameEngine/Object/Component/Base/IObjectComponent.h"
#include <span>
#include <functional>
#include <initializer_list>
#include <string>

namespace GameEngine {
class Audio;
}

namespace App {
/// @brief ポーズ画面と、各シーンで共通の音量設定画面を接続する。
class PauseMenuComponent final : public GameEngine::IObjectComponent
#ifdef USE_IMGUI
   , public GameEngine::IEditorInspectable
#endif
{
public:
   static constexpr const char* kTypeName = "PauseMenuComponent";
   static constexpr GameEngine::ComponentDisplayName kDisplayName{"ポーズメニュー", "Pause Menu"};

   /// @brief 共通の音量設定を開く。表示要求が受理された場合はtrueを返す。
   bool OpenSettings();

   /// @brief 音量設定が表示中かを返す。閉じる演出中もtrueを返す。
   bool IsSettingsVisible() const;

   /// @brief 保存と検索に使う型名を返す。
   const char* GetTypeName() const override { return kTypeName; }

   /// @brief ポーズ中も操作を接続できるUI更新区分を返す。
   GameEngine::ObjectUpdateDomain GetUpdateDomain() const override { return GameEngine::ObjectUpdateDomain::UI; }

   /// @brief 所有ワールドを接続し、実行時だけ生成する画面の参照を初期化する。
   void OnSceneLoaded(GameEngine::SceneWorld& world) override;

   /// @brief ポーズ入力を受け付け、共通UIへ画面の表示を要求する。
   void Update(float deltaTime) override;

   /// @brief 生成した画面を除去し、ポーズ中に適用した演出を解除する。
   void OnDisable() override;

   /// @brief 切り離されたワールドへの参照を解除する。
   void OnDetach() override;

   /// @brief ポーズ時の遷移先と、設定画面だけを使うかどうかを保存する。
   nlohmann::json Serialize() const override;

   /// @brief ポーズ時の遷移先と、設定画面だけを使うかどうかを復元する。
   void Deserialize(const nlohmann::json& data) override;

#ifdef USE_IMGUI
   /// @brief ポーズメニューの使用有無とタイトルへの遷移先を編集する。
   void DrawInspector() override;
#endif

private:
   void SavePendingAudioSettings();
   bool settingsWereVisible_ = false;

   bool IsPresentationActive() const;
   bool CreatePauseScreen();
   void CloseTopScreen();
   void RequestSceneChange(bool restart);
   void BindButton(const std::string& rootId, const char* key, std::function<void()> callback);
   void BindVolumeSlider(const char* key, float volume, std::function<void(float)> callback);
   bool UpdateVolumeText(const std::string& key, float volume);
   void SetMenuContentVisible(bool visible);
   void SetDefaultFocus(const char* key);
   void UpdateSelectionVisuals(const std::string& screenId, std::span<const char* const> keys, float deltaTime);
   void UpdateSelectionSound(const std::string& screenId);
   void PlayUISound(const char* slot);

   GameEngine::SceneWorld* world_ = nullptr;
   std::string pauseScreenId_;
   std::string settingsScreenId_;
   std::string selectionScreenId_;
   std::string selectedElementId_;
   std::string titleScene_ = "Title";
   bool audioSettingsDirty_ = false;   ///< 設定画面を閉じるときに保存すべき変更があるか。
   bool presentationApplied_ = false; ///< このメニューがブラー・音量減衰を適用しているか。
   bool settingsOnly_ = false; ///< タイトルではポーズ入力を受け付けず、音量設定だけを表示する。
};
}
