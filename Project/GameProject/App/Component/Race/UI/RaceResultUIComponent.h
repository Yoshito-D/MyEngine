#pragma once

#ifdef USE_IMGUI
#include "GameEngine/Editor/IEditorInspectable.h"
#endif

#include "GameEngine/Object/Component/Base/IObjectComponent.h"
#include <string>

namespace App {
class RaceManagerComponent;

/// @brief ゴールタイムとベスト3を表示し、タイトル・リスタートの選択を処理する。
/// @details リザルト画面をゴール時に生成し、初期選択と入力は画面の設定に従う。
class RaceResultUIComponent final : public GameEngine::IObjectComponent
#ifdef USE_IMGUI
   , public GameEngine::IEditorInspectable
#endif
{
public:
   static constexpr const char* kTypeName = "RaceResultUIComponent"; ///< コンポーネント型名。
   /// @brief エディターに表示する日本語名と英語名。
   static constexpr GameEngine::ComponentDisplayName kDisplayName{"レース結果UI", "Race Result UI"};

   /// @brief コンポーネント型名を取得する。
   const char* GetTypeName() const override { return kTypeName; }

   /// @brief RaceManager参照を解決し、リザルト選択状態を初期化する。
   void OnSceneLoaded(GameEngine::SceneWorld& sceneWorld) override;

   /// @brief 表示対象のRaceManagerをIDから解決する。
   void OnReferencesChanged(GameEngine::SceneWorld& sceneWorld) override;

   /// @brief 結果表示、選択移動、決定入力を処理して演出を通知する。
   void Update(float deltaTime) override;

   /// @brief 画面とボタンのコールバックを解除する。
   void OnDisable() override;

   /// @brief シーンへの非所有参照を破棄する。
   void OnDetach() override;

   /// @brief シーン全体の更新フェーズを返す。
   GameEngine::ObjectUpdatePhase GetUpdatePhase() const override { return GameEngine::ObjectUpdatePhase::Presentation; }

   /// @brief RaceManager参照とタイトルへの遷移先をJSONへ保存する。
   nlohmann::json Serialize() const override;

   /// @brief JSONからRaceManager参照とタイトルへの遷移先を読み込む。
   void Deserialize(const nlohmann::json& data) override;

   /// @brief シーン固有の参照と実行履歴を除く、共有可能な設定JSONを返す。
   nlohmann::json GetSharedParameters() const override;

   /// @brief 実行履歴を維持したまま共有設定を適用する。
   /// @param data 適用する共有設定JSON。
   void ApplySharedParameters(const nlohmann::json& data) override;

#ifdef USE_IMGUI
   /// @brief 参照状態をインスペクターへ表示する。
   void DrawInspector() override;
#endif

private:
   void ReadParameters(const nlohmann::json& data);

   void ShowResult();
   void CloseResult();
   void UpdateMessage();
   void ConfirmSelection(bool restart);

   GameEngine::SceneWorld* world_ = nullptr;
   std::string screenId_;
   std::string selectedElementId_;
   bool transitionFailed_ = false;
   std::string raceManagerId_;                   ///< レース進行を参照する管理Objectの安定Entity ID。
   std::string titleScene_ = "Title";            ///< タイトルへ戻るときに読み込む登録シーン名。
   RaceManagerComponent* raceManager_ = nullptr; ///< 参照解決済みレース管理コンポーネントへの非所有参照。
};

} // namespace App
