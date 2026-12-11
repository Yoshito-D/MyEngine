#pragma once

#ifdef USE_IMGUI
#include "GameEngine/Editor/IEditorInspectable.h"
#endif

#include <unordered_set>

#include <cmath>
#include <algorithm>

#include "GameEngine/Input/InputBinding.h"
#include "GameEngine/Object/Component/Base/IObjectComponent.h"
#include "GameEngine/Math/Types/Vector2.h"
#include <cstdint>
#include <string>

namespace GameEngine {
struct InputActionState;
}

namespace App {

/// @brief 車両操作・視点操作・決定の案内用アイコンと現在の押下状態。
struct VehicleControlLabels {
   GameEngine::InputPrompt steer;          ///< 左右の旋回操作。
   GameEngine::InputPrompt drift;          ///< 専用ボタン方式のドリフト操作。
   bool usesDriftButton = false; ///< 専用ボタンを押しながら旋回する設定かどうか。
   GameEngine::InputPrompt pitch;   ///< 空中での前後姿勢操作。
   GameEngine::InputPrompt roll;    ///< 空中での左右姿勢操作。
   GameEngine::InputPrompt jump;    ///< ジャンプ操作。
   GameEngine::InputPrompt view;    ///< 視点を回転する操作。
   GameEngine::InputPrompt confirm; ///< 説明などを進める決定操作。

   /// @brief 車両のドリフト方式に合った操作案内を返す。
   GameEngine::InputPrompt DriftPrompt() const;

   /// @brief ジャンプ操作の共通案内を返す。
   GameEngine::InputPrompt JumpPrompt() const;

   /// @brief 地上の操作案内を、割り当てが存在する行だけにまとめる。
   GameEngine::InputPrompt GroundPrompts() const;

   /// @brief 空中の操作案内を、割り当てが存在する行だけにまとめる。
   GameEngine::InputPrompt AirPrompts() const;
};

/// @brief 車両と追従カメラが利用するゲーム固有入力を提供するコンポーネント
/// @details 物理キーやパッド番号を制御ロジックから隠し、アクションIDだけをこの境界で管理する。
class VehicleInputComponent final : public GameEngine::IObjectComponent
#ifdef USE_IMGUI
   , public GameEngine::IEditorInspectable
#endif
{
public:
   /// @brief 依存する状態の更新後に処理するためのフェーズを返す。
   GameEngine::ObjectUpdatePhase GetUpdatePhase() const override { return GameEngine::ObjectUpdatePhase::Input; }

   /// @brief コンポーネント種別名
   static constexpr const char* kTypeName = "VehicleInputComponent";
   /// @brief エディターに表示する日本語名と英語名。
   static constexpr GameEngine::ComponentDisplayName kDisplayName{"車両入力", "Vehicle Input"};

   /// @brief コンポーネント型名を取得する
   /// @return VehicleInputComponent
   const char* GetTypeName() const override { return kTypeName; }

   /// @brief 左右の操舵入力を取得する
   /// @return -1.0から1.0の操舵量
   float GetSteerInput() const;

   /// @brief 空中での前後姿勢入力を取得する
   /// @return -1.0から1.0の姿勢入力
   float GetPitchInput() const;

   /// @brief 空中での左右ロール入力を取得する
   /// @return -1.0から1.0のロール入力
   float GetRollInput() const;

   /// @brief このプレイヤーの視点入力を取得する。走行操作のロック中もミニマップから読める。
   /// @return Xが左右、Yが上下。ポーズなどでゲーム入力を遮断している場合はゼロ。
   GameEngine::Vector2 GetViewInput() const;

   /// @brief ジャンプがこのフレームに押されたかを取得する
   /// @return 押された瞬間ならtrue
   bool IsJumpTriggered() const;

   /// @brief 同じプレイヤーの決定アクションの押下・長押し状態を返す。
   const GameEngine::InputActionState& GetConfirmState() const;

   /// @brief プレイヤーの割り当て・接続状態・ドリフト方式から案内用の入力名を取得する。
   /// @param input 対象車両の入力部品。未指定時は先頭プレイヤーの継続操舵用案内を返す。
   static VehicleControlLabels DescribeControlLabels(const VehicleInputComponent* input);

   /// @brief 指定した所有者のジャンプ禁止だけを追加・解除する。
   /// @param requester 禁止を解除するまで生存する要求元。
   /// @param blocked 禁止する場合はtrue。
   void SetJumpBlocked(const GameEngine::IObjectComponent& requester, bool blocked);

   /// @brief ジャンプ再許可後のボタン解放を監視する。
   void Update(float deltaTime) override;

   /// @brief ドリフト入力が押されているかを取得する
   /// @return 押されている間はtrue
   bool IsDriftHeld() const;

   /// @brief 次のカメラへ切り替える入力が押されたかを取得する
   /// @return 押された瞬間ならtrue
   /// @brief 非Releaseビルドでカメラ切り替え入力が発生したかを返す
   bool IsNextCameraTriggered() const;

   /// @brief プレイヤースロットを保存する
   /// @return 保存用JSON
   nlohmann::json Serialize() const override;

   /// @brief プレイヤースロットを復元する
   /// @param data 入力コンポーネント設定
   void Deserialize(const nlohmann::json& data) override;

#ifdef USE_IMGUI

   /// @brief 入力対象のプレイヤースロットを編集する
   void DrawInspector() override;
#endif

   /// @brief 保存・編集用の設定値。実行状態や所有ポインターを含まない。
   struct Settings {

      /// @brief 入力を読み取るプレイヤースロット
      uint32_t playerSlot = 0;
   };

   /// @brief 表示・編集用の設定値をコピーする。
   Settings DescribeSettings() const;

   /// @brief 関連する設定を検証して一括適用する。保存値とInspectorもこの境界を通す。
   void Configure(const Settings& requested);

private:
   uint32_t playerSlot = 0;           ///< 入力を読み取るプレイヤースロット。
   std::unordered_set<const GameEngine::IObjectComponent*> jumpBlocks_; ///< ジャンプ入力を禁止している所有者。
   bool jumpAwaitingRelease_ = false; ///< 決定ボタンと共用するジャンプの押し直し待ち。

private:
   const GameEngine::InputActionState& GetActionState(const char* actionId) const;
};

} // namespace App
