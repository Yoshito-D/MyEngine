#pragma once

#include "GameEngine/Object/Component/Base/IObjectComponent.h"
#include <unordered_set>

namespace App {

/// @brief オブジェクトの移動停止要求を管理する。停止要求はシーンに保存しない。
class MotionStop final : public GameEngine::IObjectComponent {
public:
   static constexpr const char* kTypeName = "MotionStop"; ///< シーン保存に使う型名。
   static constexpr GameEngine::ComponentDisplayName kDisplayName{"移動停止", "Motion Stop"}; ///< エディター表示名。

   /// @brief シーン保存とコンポーネント検索に使う型名を返す。
   const char* GetTypeName() const override { return kTypeName; }

   /// @brief 発行元の要求を追加または解除し、最初の停止要求で物理速度を消去する。
   /// @param requester 解除まで生存する要求元の識別子。ポインターは参照しない。
   /// @param stopped 停止を要求する場合はtrue、発行元自身の要求を解除する場合はfalse。
   void SetStopped(const void* requester, bool stopped);

   /// @brief このオブジェクトの移動を停止する要求が残っているかを返す。
   bool IsStopped() const { return !requests_.empty(); }

   /// @brief 実行時の停止要求を保存せず、空の設定を返す。
   nlohmann::json Serialize() const override { return nlohmann::json::object(); }

   /// @brief 保存設定を持たないため、読み込む項目はない。
   void Deserialize(const nlohmann::json&) override {}

private:
   std::unordered_set<const void*> requests_;
};

/// @brief オブジェクトに移動停止要求があるかを返す。移動停止コンポーネントがなければfalse。
/// @param object 状態を照会するオブジェクト。
bool IsMotionStopped(const GameEngine::Object& object);

} // namespace App
