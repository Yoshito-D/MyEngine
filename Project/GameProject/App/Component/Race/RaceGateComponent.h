#pragma once

#ifdef USE_IMGUI
#include "GameEngine/Editor/IEditorInspectable.h"
#endif

#include "GameEngine/Object/Component/Base/IObjectComponent.h"
#include <cstddef>
#include <string>

namespace App {

class RaceManagerComponent;

/// @brief TriggerVolumeの侵入をレース進行へ変換するゴール／ゲート
class RaceGateComponent final : public GameEngine::IObjectComponent
#ifdef USE_IMGUI
   , public GameEngine::IEditorInspectable
#endif
{
public:
   /// @brief ゲートの役割
   enum class GateType {
      Start,
      Checkpoint,
      Finish,
      StartFinish,
   };

   static constexpr const char* kTypeName = "RaceGateComponent"; ///< コンポーネント型名。
   /// @brief エディターに表示する日本語名と英語名。
   static constexpr GameEngine::ComponentDisplayName kDisplayName{"レースゴール／ゲート", "Race Goal / Gate"};

   /// @brief コンポーネント型名を取得する
   /// @return RaceGateComponent
   const char* GetTypeName() const override { return kTypeName; }

   /// @brief 実行時にレース管理とシーンに設定されたトリガーを検証する。
   /// @param sceneWorld ゲートと参照先が所属するシーン。
   void OnSceneLoaded(GameEngine::SceneWorld& sceneWorld) override;

   /// @brief レース管理コンポーネントへの参照を解決する
   /// @param sceneWorld 所属するシーンワールド
   void OnReferencesChanged(GameEngine::SceneWorld& sceneWorld) override;

   /// @brief 同じオブジェクトのTriggerVolumeが進入・退出を更新した後に通知する。
   GameEngine::ObjectUpdatePhase GetUpdatePhase() const override { return GameEngine::ObjectUpdatePhase::TriggerEvents; }

   /// @brief トリガーの侵入・退出をレース管理へ通知する
   /// @param deltaTime 未使用
   void Update(float deltaTime) override;

   /// @brief ゲート設定をJSONへ保存する
   /// @return 保存用JSON
   nlohmann::json Serialize() const override;

   /// @brief JSONからゲート設定を読み込む
   /// @param data ゲート設定JSON
   void Deserialize(const nlohmann::json& data) override;

   /// @brief レースゲートの共有可能な調整値をJSONで取得する。
   /// @return レース管理参照とチェックポイント番号を除いたゲート種別を含む共有設定JSON。
   nlohmann::json GetSharedParameters() const override;

   /// @brief レースゲートの共有設定を既存コンポーネントへ反映する。
   /// @param data レース管理参照とチェックポイント番号を除いたゲート種別を含む共有設定JSON。
   void ApplySharedParameters(const nlohmann::json& data) override;

#ifdef USE_IMGUI

   /// @brief ゲート設定をインスペクターへ表示する
   void DrawInspector() override;
#endif

private:
   void ReadParameters(const nlohmann::json& data);

   std::string raceManagerId_ = "race_manager";  ///< レース進行を参照する管理Objectの安定Entity ID。
   GateType gateType_ = GateType::Finish;        ///< スタート・チェックポイント・ゴールなどのゲートの役割。
   size_t checkpointIndex_ = 0;                  ///< このゲートに割り当てたチェックポイント番号。
   RaceManagerComponent* raceManager_ = nullptr; ///< 参照解決済みレース管理コンポーネントへの非所有参照。
};

} // namespace App
