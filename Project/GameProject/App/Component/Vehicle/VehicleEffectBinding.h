#pragma once

#include <cstdint>

namespace App {

/// @brief 車両の通知や状態をパーティクル操作へ対応させる命令の種類。
enum class VehicleEffectRole {
   DriftDust,
   TurboReady,
   TurboBurst,
   TurboFlame,
   Landing,
   LandingFailure,
   LandingExplosion,
   Jump,
   LandingDebris,
   JumpDebris,
   DriveDust,
   DriveDebris,
   FlightSmoke,
   Count
};

/// @brief アセット名から独立した、車両演出の命令とエミッタースロットの対応。
struct VehicleEffectBinding {
   VehicleEffectRole role = VehicleEffectRole::DriftDust; ///< 実行する演出の役割。
   std::int32_t slot = 0;                                 ///< 操作対象のエミッタースロット番号。

   /// @brief 同じ役割とスロットの対応か比較する。
   bool operator==(const VehicleEffectBinding&) const = default;
};

} // namespace App
