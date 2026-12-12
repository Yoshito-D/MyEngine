#pragma once

#ifdef USE_IMGUI
#include "GameEngine/Editor/IEditorInspectable.h"
#endif
#include "GameProject/App/Component/UI/MenuNavigation.h"
#include <array>
#include "GameEngine/Utility/NamedValue.h"

#include "GameEngine/Object/Component/Base/IObjectComponent.h"
#include "GameEngine/Math/Types/Vector2.h"
#include "GameEngine/Utility/StateMachine.h"
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace GameEngine {
class UITextComponent;
}

namespace App {
class MenuSelectionAnimationComponent;

/// @brief タイトル画面のメインメニュー、開始経路選択、音量設定、終了を制御する。
class TitleStartComponent final : public GameEngine::IObjectComponent
#ifdef USE_IMGUI
   , public GameEngine::IEditorInspectable
#endif
{
public:
   /// @brief メニュー操作・決定演出待ち・遷移要求の状態と遷移規則を登録する。
   TitleStartComponent();

   static constexpr const char* kTypeName = "TitleStartComponent"; ///< コンポーネント型名。
   /// @brief エディターに表示する日本語名と英語名。
   static constexpr GameEngine::ComponentDisplayName kDisplayName{"タイトル開始UI", "Title Start UI"};

   /// @brief コンポーネント型名を取得する。
   const char* GetTypeName() const override { return kTypeName; }

   /// @brief 選択と入力ラッチを初期化し、タイトルの登場演出から再生する。
   void OnSceneLoaded(GameEngine::SceneWorld& sceneWorld) override;

   /// @brief 選択・決定入力を処理し、演出を通知してシーン遷移を要求する。
   void Update(float deltaTime) override;

   /// @brief 登場演出や設定画面で変更したタイトル名を元の表示状態に戻す。
   void OnDetach() override;

   /// @brief 選択肢の遷移先、タイトル名の参照と登場演出の設定をJSONへ保存する。
   nlohmann::json Serialize() const override;

   /// @brief JSONから選択肢の遷移先、タイトル名の参照と登場演出の設定を読み込む。
   void Deserialize(const nlohmann::json& data) override;

#ifdef USE_IMGUI
   /// @brief タイトル開始設定をインスペクターへ表示する。
   void DrawInspector() override;
#endif

private:
   enum class State {
      Intro,
      Main,
      StartSelection,
      OpeningStartMenu,
      OpeningSettings,
      Settings,
      Quitting,
      StartingScene,
      Exiting
   };

   enum class MenuInput {
      None,
      Confirm,
      Cancel
   };

   void ConfigureStates();
   void UpdateIntro(float deltaTime);
   void UpdateMainMenu();
   void UpdateStartSelection();
   void OpenSettings();
   MenuInput ReadMenuInput(MenuSelectionAnimationComponent& animation);
   bool ConfirmSelection(MenuSelectionAnimationComponent& animation);
   void ExitApplication();
   MenuSelectionAnimationComponent* GetAnimation();
   GameEngine::UITextComponent* GetTitleText();
   void RestoreTitleText();
   std::span<const char* const> GetMenuLabels() const;
   void RevealMenu(MenuSelectionAnimationComponent& animation);
   void RefreshSelectionText(MenuSelectionAnimationComponent& animation);

   std::string titleTextId_;                       ///< 登場演出と音量設定で使うタイトル名のObject ID。
   float introDuration_ = 0.0f;                    ///< タイトル名の登場時間（秒）。0で演出を省略する。
   float introStartScale_ = 1.0f;                  ///< 登場開始時の基準サイズに対する倍率。
   float introElapsed_ = 0.0f;                     ///< 暗転解除後の登場演出の経過時間（秒）。
   std::optional<GameEngine::Vector2> titleScale_; ///< 登場演出前のタイトル名の平面スケール。
   std::optional<float> titleOpacity_;             ///< 登場演出または音量設定前のタイトル名の不透明度。
   GameEngine::StateMachine<State> stateMachine_;  ///< メニュー階層・演出待ち・要求済み状態を一元管理する。
   MenuNavigation navigation_;                     ///< 共通の選択位置と入力抑制。

   static constexpr GameEngine::NamedValue<State> kMainMenu[] = {
      {"はじめる", State::OpeningStartMenu},
      {"設定", State::OpeningSettings},
      {"やめる", State::Quitting},
   };

   struct StartOption {
      const char* label;
      const char* sceneKey;
      const char* defaultScene;
      const char* editorLabel;
   };

   static constexpr StartOption kStartMenu[] = {
      {"チュートリアルから", "tutorialScene", "Tutorial", "Tutorial Scene"},
      {"ステージから", "stageScene", "GameTest", "Stage Scene"},
   };
   std::array<std::string, std::size(kStartMenu)> startScenes_ = [] {
      std::array<std::string, std::size(kStartMenu)> scenes{};

      for (size_t index = 0; index < scenes.size(); ++index) {
         scenes[index] = kStartMenu[index].defaultScene;
      }

      return scenes;
   }();
};

} // namespace App
