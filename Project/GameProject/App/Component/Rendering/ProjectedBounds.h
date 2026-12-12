#pragma once

#include "GameEngine/Assets/Model/ModelAsset.h"
#include "GameEngine/Math/Functions/VectorOperations.h"
#include <array>
#include <cmath>

namespace App {

/// @brief モデルの境界箱を近平面で切り取り、透視除算前の各頂点をコールバックへ渡す。
/// @param model ローカル境界とルート変換を持つモデル。
/// @param objectToClip 親の変換を含み、モデルのルート変換を含まないワールド・ビュー・射影行列。
/// @param visit 有効な頂点のクリップ座標を受け取る処理。
/// @return 有効な頂点を一つ以上渡した場合はtrue。
template <class Visit>
bool VisitProjectedBounds(const GameEngine::ModelAsset& model, const GameEngine::Matrix4x4& objectToClip, Visit visit) {
   const auto& box = model.GetLocalBounds();
   const auto meshToClip = model.HasSkinningData() ? objectToClip : model.GetRootNode().localMatrix * objectToClip;
   constexpr auto kBoxAxes = std::array{1u, 2u, 4u};
   std::array<GameEngine::Vector4, 1u << kBoxAxes.size()> corners{};
   bool valid = false;
   const auto emit = [&](const GameEngine::Vector4& point) {
      if (point.w > 0.f && std::isfinite(point.w) && std::isfinite(point.x) && std::isfinite(point.y)) {
         visit(point);
         valid = true;
      }
   };

   for (std::size_t i = 0; i < corners.size(); ++i) {
      corners[i] = GameEngine::TransformVectorByMatrix(
         {(i & kBoxAxes[0]) ? box.max.x : box.min.x, (i & kBoxAxes[1]) ? box.max.y : box.min.y,
            (i & kBoxAxes[2]) ? box.max.z : box.min.z, 1.f},
         meshToClip);

      if (corners[i].z >= 0.f) {
         emit(corners[i]);
      }
   }

   // 近平面をまたぐ場合は交点も調べ、透視除算で画面上の範囲を過小評価しない。
   for (const auto axis : kBoxAxes) {
      for (std::size_t i = 0; i < corners.size(); ++i) {
         if (i & axis) {
            continue;
         }

         const auto& a = corners[i];
         const auto& b = corners[i | axis];

         if ((a.z < 0.f) != (b.z < 0.f)) {
            emit(a + (b - a) * (a.z / (a.z - b.z)));
         }
      }
   }

   return valid;
}

} // namespace App
