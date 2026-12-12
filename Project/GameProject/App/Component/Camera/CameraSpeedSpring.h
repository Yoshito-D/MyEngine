#pragma once

namespace App {

/// @brief 加減速による画角と距離のばね。各カメラが自身の追従履歴を所有する。
struct CameraSpeedSpring {
   /// @brief 前回の速度を更新し、キックに使う符号付きの速度差（m/s）を返す。
   /// @param playerSpeed 現在の速度（m/s）。
   /// @param autoSpeed 減速演出の基準となる通常走行速度（m/s）。
   float SampleKickDelta(float playerSpeed, float autoSpeed);

   /// @brief 速度へインパルスを加えた後、両方のばねを自然長へ戻す。
   /// @param stiffness ばね剛性（1/s²）。
   /// @param damping 減衰係数（1/s）。
   /// @param deltaTime 経過時間（s）。
   void Step(float stiffness, float damping, float deltaTime);

   /// @brief Spring による FOV オフセット状態
   float fovOffset = 0.0f;

   /// @brief 画角キックの角速度（rad/s）。
   float fovVelocity = 0.0f;

   /// @brief Spring による距離オフセット状態
   float distanceOffset = 0.0f;

   /// @brief 距離キックの速度（m/s）。
   float distanceVelocity = 0.0f;

   /// @brief 速度変化量算出用の前フレーム速度
   float previousPlayerSpeed = 0.0f;

   /// @brief 初回の速度を取得済みか。
   bool isSpeedInitialized = false;
};

} // namespace App
