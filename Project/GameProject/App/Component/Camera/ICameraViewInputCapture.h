#pragma once

namespace GameEngine {
class Object;
}

namespace App {

/// @brief プレイヤーの視点入力をカメラと共有する機能の照会先。
class ICameraViewInputCapture {
public:
   /// @brief 派生型を基底型経由で安全に破棄できるようにする。
   virtual ~ICameraViewInputCapture() = default;

   /// @brief 指定プレイヤーの視点入力を現在受け持つかを返す。
   /// @param player 視点入力を使うプレイヤー。
   virtual bool HandlesViewInputFor(const GameEngine::Object& player) const = 0;
};

} // namespace App
