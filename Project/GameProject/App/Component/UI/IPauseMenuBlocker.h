#pragma once

namespace App {

/// @brief 演出中など、ポーズメニューを開けない状態を公開する。
class IPauseMenuBlocker {
public:
   /// @brief 派生型を基底型経由で安全に破棄できるようにする。
   virtual ~IPauseMenuBlocker() = default;

   /// @brief 現在ポーズメニューを開けないかを返す。
   virtual bool BlocksPauseMenu() const = 0;
};

} // namespace App
