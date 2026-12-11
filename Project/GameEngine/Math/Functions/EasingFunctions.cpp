#include "GameEngine/pch.h"
#include <algorithm>
#include "GameEngine/Math/Functions/EasingFunctions.h"

namespace GameEngine::Easing {

float BounceOut(float t) {
   constexpr float kQuadraticCoefficient = 7.5625f;
   constexpr float kIntervalScale = 2.75f;

   struct BounceSegment {
      float upper;
      float timeOffset;
      float heightOffset;
   };

   // 各跳ね返りは同じ放物線を使い、頂点の時刻と高さだけを区間ごとにずらす。
   constexpr BounceSegment kSegments[] = {
      {1.0f / kIntervalScale, 0.0f, 0.0f},
      {2.0f / kIntervalScale, 1.5f / kIntervalScale, 0.75f},
      {2.5f / kIntervalScale, 2.25f / kIntervalScale, 0.9375f},
   };
   constexpr BounceSegment kLastSegment{1.0f, 2.625f / kIntervalScale, 0.984375f};
   const auto segment = std::ranges::find_if(kSegments, [t](const BounceSegment& entry) { return t < entry.upper; });
   const auto& factors = segment != std::end(kSegments) ? *segment : kLastSegment;
   const float local = t - factors.timeOffset;
   return kQuadraticCoefficient * local * local + factors.heightOffset;
}

} // namespace GameEngine::Easing
