#pragma once

#ifdef USE_IMGUI
#include "GameEngine/Editor/IEditorInspectable.h"
#endif

#include <cmath>
#include <algorithm>

#include "GameEngine/Object/Component/Base/IObjectComponent.h"
#include "GameProject/App/Component/Character/CharacterLanding.h"
#include <optional>

namespace App {

/// @brief 重力Up方向へジャンプ初速を付与するコンポーネント
class CharacterJump final : public GameEngine::IObjectComponent
#ifdef USE_IMGUI
   , public GameEngine::IEditorInspectable
#endif
{
public:
   /// @brief コンポーネント種別名
   static constexpr const char* kTypeName = "CharacterJump";
   /// @brief エディターに表示する日本語名と英語名。
   static constexpr GameEngine::ComponentDisplayName kDisplayName{"キャラクタージャンプ", "Character Jump"};

   /// @brief 型名を返す
   const char* GetTypeName() const override { return kTypeName; }

   /// @brief 有効な地表に接地している場合、地表法線に沿ってジャンプする。
   /// @return ジャンプが成立した踏み切り地点。成立しない場合は空。
   std::optional<SurfaceContact> Jump();

#ifdef USE_IMGUI

   /// @brief デバッグ表示（Inspector）
   void DrawInspector() override;
#endif

   /// @brief パラメータをシリアライズする
   nlohmann::json Serialize() const override;

   /// @brief パラメータをデシリアライズする
   void Deserialize(const nlohmann::json& data) override;

   /// @brief シーン固有の参照を除き、共有可能な設定をJSONで返す。
   nlohmann::json GetSharedParameters() const override;

   /// @brief 実行状態を維持したまま、統一単位の共有設定JSONを適用する。
   void ApplySharedParameters(const nlohmann::json& data) override;

   /// @brief 保存・編集用の設定値。実行状態や所有ポインターを含まない。
   struct Settings {

      /// @brief ジャンプ初速の強さ（m/s）
      float jumpStrength = 5.0f;
   };

   /// @brief 表示・編集用の設定値をコピーする。
   Settings DescribeSettings() const;

   /// @brief 関連する設定を検証して一括適用する。保存値とInspectorもこの境界を通す。
   void Configure(const Settings& requested);

private:
   void ReadParameters(const nlohmann::json& data);

   float jumpStrength = 5.0f; ///< ジャンプ初速の強さ（m/s）。

private:
   /// @brief ジャンプ中フラグ
};

} // namespace App
