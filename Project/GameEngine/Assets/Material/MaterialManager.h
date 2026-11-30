#pragma once

#include <string>
#include <unordered_map>
#include <memory>
#include <vector>
#include "GameEngine/Graphics/Resources/Material.h"

namespace GameEngine {

/// @brief マテリアルマネージャークラス
class MaterialManager {
public:
   /// @brief マテリアルマネージャーの初期化
   /// @param device グラフィックスデバイス
   void Initialize(ID3D12Device* device);

   /// @brief マテリアルを作成
   /// @param name 作成するマテリアルの名前
   /// @param color マテリアルの色。デフォルトは0xffffffff（白、不透明）
   /// @param enableLighting ライティングを有効にするかどうか。デフォルトはtrue（有効）
   /// @param uvTransform UV座標に適用する変換行列。デフォルトは単位行列
   Material* CreateMaterial(const std::string& name, uint32_t color = 0xffffffff,
      int32_t lightingMode = Material::LightingMode::HALFLAMBERT, const Matrix4x4& uvTransform = MakeIdentity4x4());

   /// @brief 共有アセットと同じデバイスを使う、未初期化の個体用マテリアルを生成する。
   std::unique_ptr<Material> CreateInstance() const;

   /// @brief マテリアルを取得
   /// @param name 取得するマテリアルの名前
   Material* GetMaterial(const std::string& name) const;

   /// @brief マテリアルを全削除
   void Clear();

   /// @brief マテリアル名一覧を取得
   std::vector<std::string> GetMaterialNames() const;

private:
   ID3D12Device* device_ = nullptr; ///< GPUリソースや描画コマンドの生成に使うデバイスへの参照。
   /// @brief 名前またはスロットごとのマテリアルデータ。
   std::unordered_map<std::string, std::unique_ptr<Material>> materials_;
};
}
