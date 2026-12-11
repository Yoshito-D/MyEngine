#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace App {

/// @brief UVが流れる枠の辺を上から時計回りに扱うための名前。
constexpr std::array kFrameFlowSides{"Top", "Right", "Bottom", "Left"};

/// @brief ポーズとチュートリアルの枠を一周する時間（秒）。
constexpr float kFrameFlowLoopSeconds = 3.0f;

/// @brief 経過時間（秒）だけ枠の正規化UVを進め、0以上1未満に収める。
constexpr float AdvanceFrameFlow(float current, float deltaTime) {
   const float offset = current - std::max(deltaTime, 0.0f) / kFrameFlowLoopSeconds;
   return offset - std::floor(offset);
}

} // namespace App
