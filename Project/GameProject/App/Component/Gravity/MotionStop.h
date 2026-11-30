#pragma once

namespace GameEngine {
class Object;
}

namespace App {

/// @brief 同じオブジェクト上のコンポーネントに走行停止状態を公開する。
class IMotionStopSource {
public:
   /// @brief 派生型を基底型経由で安全に破棄できるようにする。
   virtual ~IMotionStopSource() = default;

   /// @brief 操作と位置積分を停止する要求が残っているかを返す。
   virtual bool IsMotionStopped() const = 0;
};

/// @brief オブジェクトの現在の走行停止状態を返す。要求元がなければ走行可能とする。
/// @param object 停止状態を照会するオブジェクト。
bool IsMotionStopped(const GameEngine::Object& object);

} // namespace App
