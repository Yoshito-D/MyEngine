#include "GameProject/App/Component/Camera/CameraSpeedSpring.h"
#include "GameProject/App/Component/Camera/CameraMath.h"

namespace App {

float CameraSpeedSpring::SampleKickDelta(float playerSpeed, float autoSpeed) {
   const float delta = isSpeedInitialized ? playerSpeed - previousPlayerSpeed : 0.0f;
   previousPlayerSpeed = playerSpeed;
   isSpeedInitialized = true;

   // 減速時は自動前進速度を下回った場合だけ逆方向にキックし、ブースト後の自然回復中は発火しない。
   return delta > 0.0f || (delta < 0.0f && playerSpeed < autoSpeed) ? delta : 0.0f;
}

void CameraSpeedSpring::Step(float stiffness, float damping, float deltaTime) {
   // ─────────────────────────────────────────────────────────────
   // インパルス方式Spring による加速キック
   //
   // 【旧設計の問題点】
   //   目標値 = speedDelta として Spring に追従させると、翌フレームでは
   //   speedDelta が 0 に戻るため Spring が即座に逆向きに引き戻され、
   //   ミニターボ解放直後の演出がほぼ 1 フレームで消えてしまっていた。
   //
   // 【インパルス方式の考え方】
   //   Spring の目標は「常に 0（自然長）」に固定する。
   //   加速が検出されたフレームだけ Spring の速度（velocity）へ直接
   //   インパルス（瞬間的な蹴り）を与える。
   //   以降は Spring の復元力と減衰だけで自然に 0 へ収束するため、
   //   ミニターボ特有の「瞬間的に広がって徐々に戻る」演出が得られる。
   // ─────────────────────────────────────────────────────────────
   // 目標は常に 0（自然長）。Spring の復元力と減衰で収束させる。
   CameraMath::StepSpring1D(0.0f, stiffness, damping, deltaTime, fovOffset, fovVelocity);
   CameraMath::StepSpring1D(0.0f, stiffness, damping, deltaTime, distanceOffset, distanceVelocity);
}

} // namespace App
