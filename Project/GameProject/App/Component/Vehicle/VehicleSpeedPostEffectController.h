#pragma once

#ifdef USE_IMGUI
#include "GameEngine/Editor/IEditorInspectable.h"
#endif

#include <cstdint>
#include <cmath>
#include <algorithm>

#include "GameEngine/Object/Component/Base/IObjectComponent.h"
#include "GameProject/App/Component/Vehicle/VehicleEvents.h"

namespace App {

/// @brief 車両速度とミニターボ発動をスピードライン・放射ブラーへ反映するコンポーネント。
class VehicleSpeedPostEffectController final : public GameEngine::IObjectComponent
#ifdef USE_IMGUI
   , public GameEngine::IEditorInspectable
#endif
{
public:
   /// @brief 依存する状態の更新後に処理するためのフェーズを返す。
   GameEngine::ObjectUpdatePhase GetUpdatePhase() const override { return GameEngine::ObjectUpdatePhase::Presentation; }

   /// @brief シーン保存とファクトリ検索で使うコンポーネント型名。
   static constexpr const char* kTypeName = "VehicleSpeedPostEffectController";
   /// @brief エディターに表示する日本語名と英語名。
   static constexpr GameEngine::ComponentDisplayName kDisplayName{
      "車両速度ポストエフェクト", "Vehicle Speed Post Effect Controller"};

   /// @brief コンポーネントの保存・検索に使う型名を返す。
   const char* GetTypeName() const override { return kTypeName; }

   /// @brief 所有中の共有ポストエフェクト状態を中立値へ戻して破棄する
   ~VehicleSpeedPostEffectController() override;

   /// @brief シーン読み込み前の通知を既読にし、ミニターボ演出を初期化する。
   void OnSceneLoaded(GameEngine::SceneWorld& sceneWorld) override;

   /// @brief 無効中の通知を既読にし、ミニターボ演出を初期化する。
   void OnEnable() override;

   /// @brief 現在速度とミニターボ発動に応じて画面演出を更新する。
   void Update(float deltaTime) override;

   /// @brief 所有オブジェクトから外れる際に、適用中の速度演出を解除する。
   void OnDetach() override;

   /// @brief 無効化される際に、適用中の速度演出を解除する。
   void OnDisable() override;

#ifdef USE_IMGUI

   /// @brief 設定と実行状態をインスペクターへ表示する。
   void DrawInspector() override;
#endif

   /// @brief 保存対象の設定をJSONで返す。
   nlohmann::json Serialize() const override;

   /// @brief 指定されたJSONから設定を復元する。
   void Deserialize(const nlohmann::json& data) override;

   /// @brief 共有できる設定をJSONで返す。
   nlohmann::json GetSharedParameters() const override;

   /// @brief 実行履歴を保ち、指定した共有設定を適用する。
   void ApplySharedParameters(const nlohmann::json& data) override;

   /// @brief 保存・編集用の設定値。実行状態や所有ポインターを含まない。
   struct Settings {

      /// @brief この速度に達すると SpeedLine 演出が出始める
      float minimumEffectSpeed = 16.0f;

      /// @brief この速度で SpeedLine 演出量が最大になる
      float maximumEffectSpeed = 40.0f;

      /// @brief 演出量の追従速度（1/s）
      float responseSpeed = 100.0f;

      /// @brief この演出量未満では SpeedLine を無効化する
      float visibleThreshold = 0.015f;

      /// @brief 最低速度付近の内側半径。ほぼ画面端なので見えない
      float idleInnerRadius = 0.98f;

      /// @brief 最高速演出時の内側半径。小さいほど中心側まで線が入る
      float activeInnerRadius = 0.4f;

      /// @brief SpeedLine の外側半径
      float outerRadius = 2.5f;

      /// @brief 最大演出時の明るさ
      float maxIntensity = 0.8f;

      /// @brief 最低速度付近の流速
      float idleFlowSpeed = 10.0f;

      /// @brief 最大演出時の流速
      float activeFlowSpeed = 20.0f;
      float lineDensity = 140.0f; ///< 画面内に生成する放射線の密度
      float thickness = 0.8f;     ///< 放射線の太さ
      float randomSeed = 1.0f;    ///< 放射線パターンを選ぶ乱数シード

      /// @brief 最大演出時の放射ブラー強度
      float radialBlurMaxStrength = 0.05f;

      /// @brief 放射ブラーのサンプル数
      std::int32_t radialBlurSampleCount = 16;

      /// @brief この演出量未満では RadialBlur を無効化する
      float radialBlurVisibleThreshold = 0.02f;

      /// @brief ミニターボ発動直後に上乗せする放射ブラー強度（無次元、0で無効）。
      float miniTurboRadialBlurStrength = 0.08f;

      /// @brief ミニターボの追加ブラーが通常値へ戻るまでの時間（s、0で無効）。
      float miniTurboRadialBlurDuration = 0.6f;
   };

   /// @brief 表示・編集用の設定値をコピーする。
   Settings DescribeSettings() const;

   /// @brief 関連する設定を検証して一括適用する。保存値とInspectorもこの境界を通す。
   void Configure(const Settings& requested);

private:
   void ReadParameters(const nlohmann::json& data, bool initializeRuntime);

   float minimumEffectSpeed = 16.0f;         ///< この速度に達すると SpeedLine 演出が出始める。
   float maximumEffectSpeed = 40.0f;         ///< この速度で SpeedLine 演出量が最大になる。
   float responseSpeed = 100.0f;             ///< 演出量の追従速度（1/s）。
   float visibleThreshold = 0.015f;          ///< この演出量未満では SpeedLine を無効化する。
   float idleInnerRadius = 0.98f;            ///< 最低速度付近の内側半径。ほぼ画面端なので見えない。
   float activeInnerRadius = 0.4f;           ///< 最高速演出時の内側半径。小さいほど中心側まで線が入る。
   float outerRadius = 2.5f;                 ///< 線を描き終える外側半径。
   float maxIntensity = 0.8f;                ///< 最大演出時の明るさ。
   float idleFlowSpeed = 10.0f;              ///< 最低速度付近の流速。
   float activeFlowSpeed = 20.0f;            ///< 最大演出時の流速。
   float lineDensity = 140.0f;               ///< 画面内に生成する放射線の密度
   float thickness = 0.8f;                   ///< 放射線の太さ
   float randomSeed = 1.0f;                  ///< 放射線パターンを選ぶ乱数シード
   float radialBlurMaxStrength = 0.05f;      ///< 最大演出時の放射ブラー強度。
   std::int32_t radialBlurSampleCount = 16;  ///< 放射ブラーのサンプル数。
   float radialBlurVisibleThreshold = 0.02f; ///< この演出量未満では RadialBlur を無効化する。
   float miniTurboRadialBlurStrength = Settings{}.miniTurboRadialBlurStrength; ///< 発動時の追加ブラー強度（無次元）。
   float miniTurboRadialBlurDuration = Settings{}.miniTurboRadialBlurDuration; ///< 追加ブラーの減衰時間（s）。

private:
   void ApplyNeutralEffect();
   void ResetEvents();

   GameEngine::SceneWorld* effectWorld_ = nullptr; ///< 画面効果を変更できる現在の所属ワールド。
   VehicleEventCursor eventCursor_; ///< 他の演出と独立したミニターボ通知の既読位置。
   float miniTurboRadialBlurTimeRemaining_ = 0.0f; ///< 追加ブラーが通常値へ戻るまでの残り時間（s）。
   float effectAmount_ = 0.0f; ///< 速度に応じて補間した画面演出の現在の適用量。
   float time_ = 0.0f;         ///< クリップ先頭からの時刻（秒）。
};

} // namespace App
