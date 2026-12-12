#pragma once

#include "GameProject/App/Component/Vehicle/VehicleEffectBinding.h"
#include <span>
#include <vector>

namespace GameEngine {
class Object;
class ParticleEmitterComponent;
}

namespace App {

/// @brief 飛行煙とトレイルの放出を切り替え、放出中のスロットを車両ごとに追跡する。
class VehicleFlightEffects {
public:
   /// @brief 飛行状態からトレイルの長さと煙の発生位置を更新する。
   /// @param owner 速度と車体形状を参照する車両。
   /// @param emitter 煙の放出先。未装着でもトレイルは更新する。
   /// @param bindings 飛行煙を含む現在のスロットの割り当て。
   /// @param isAirborne 車両が飛行中なら真。偽なら両方の放出を止める。
   /// @param useTrail 飛行中にトレイルを選択する場合は真。
   void Update(GameEngine::Object& owner, GameEngine::ParticleEmitterComponent* emitter,
      std::span<const VehicleEffectBinding> bindings, bool isAirborne, bool useTrail);

   /// @brief シーン再読み込み時などに、既存の粒子を消さずに飛行煙の放出を止める。
   void StopSmoke(GameEngine::ParticleEmitterComponent* emitter);

private:
   std::vector<std::int32_t> activeSmokeSlots_; ///< 発生中の飛行煙のスロット番号。
};

} // namespace App
