#pragma once

#ifdef USE_IMGUI
#include "GameEngine/Editor/IEditorInspectable.h"
#endif

#include <cmath>
#include <algorithm>

#include "GameEngine/Object/Component/Base/IObjectComponent.h"

namespace GameEngine {

/// @brief Objectの自動描画可否と描画空間を設定する
class RenderComponent final : public IObjectComponent
#ifdef USE_IMGUI
   , public GameEngine::IEditorInspectable
#endif
{
public:
   /// @brief シーン保存とファクトリ検索で使うコンポーネント型名。
   static constexpr const char* kTypeName = "RenderComponent";
   static constexpr ComponentDisplayName kDisplayName{"描画", "Render"}; ///< エディターに表示する日本語名と英語名。

   /// @brief 自動描画時に使用する座標空間
   enum class RenderSpace {
      World, ///< アクティブな3Dカメラでワールド空間に描画する
      Screen ///< Renderer内部のUIカメラでスクリーン空間に描画する
   };

   /// @brief 保存データとコンポーネント検索に使う型名を返す。
   /// @return 「RenderComponent」を表す固定文字列。
   const char* GetTypeName() const override;

   /// @brief 描画制御の保存対象設定をJSONへ変換する。
   /// @return 表示可否・自動描画・ポストプロセス適用・描画空間を含む設定JSON。
   nlohmann::json Serialize() const override;

   /// @brief 保存JSONから描画制御の設定を復元する。
   /// @param data 表示可否・自動描画・ポストプロセス適用・描画空間を含む設定JSON。
   void Deserialize(const nlohmann::json& data) override;

   /// @brief 描画制御の共有可能な調整値をJSONで取得する。
   /// @return 表示可否・自動描画・ポストプロセス適用・描画空間を含む共有設定JSON。
   nlohmann::json GetSharedParameters() const override;

   /// @brief 描画制御の共有設定を既存コンポーネントへ反映する。
   /// @param data 表示可否・自動描画・ポストプロセス適用・描画空間を含む共有設定JSON。
   void ApplySharedParameters(const nlohmann::json& data) override;

#ifdef USE_IMGUI

   /// @brief 描画制御の表示可否・自動描画・ポストプロセス適用・描画空間をインスペクターで表示・編集する。
   void DrawInspector() override;
#endif

   /// @brief 自動描画で使用する描画空間
   /// @brief 保存・編集用の設定値。実行状態や所有ポインターを含まない。
   struct Settings {
      bool visible = true;          ///< Objectを描画対象として表示するか
      bool autoRender = true;       ///< Rendererの自動収集対象に含めるか
      bool applyPostProcess = true; ///< ポストプロセス前の描画キューへ投入するか

      /// @brief 自動描画で使用する描画空間
      RenderSpace renderSpace = RenderSpace::World;
   };

   /// @brief 表示・編集用の設定値をコピーする。
   Settings DescribeSettings() const;

   /// @brief 関連する設定を検証して一括適用する。保存値とInspectorもこの境界を通す。
   void Configure(const Settings& requested);

private:
   void ReadParameters(const nlohmann::json& data, bool initializeRuntime);

   bool visible = true;                          ///< Objectを描画対象として表示するか
   bool autoRender = true;                       ///< Rendererの自動収集対象に含めるか
   bool applyPostProcess = true;                 ///< ポストプロセス前の描画キューへ投入するか
   RenderSpace renderSpace = RenderSpace::World; ///< 自動描画で使用する描画空間。
};
}
