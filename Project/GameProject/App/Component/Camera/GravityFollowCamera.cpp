#include "GameProject/App/Component/Camera/GravityFollowCamera.h"
#include "GameEngine/Scene/Camera/Core/CameraState.h"
#include "GameEngine/Scene/Camera/Core/VirtualCamera.h"
#include "GameEngine/Math/Functions/MatrixOperations.h"
#include "GameEngine/Math/Functions/VectorOperations.h"
#include "GameProject/App/Component/Camera/CameraMath.h"
#include <algorithm>
#include <cmath>

using namespace GameEngine;

namespace App {

const bool kRegistered =
   VirtualCamera::RegisterComponentFactory("GravityFollowCamera", [](VirtualCamera& camera) -> ICinemachineComponent* {
      if (auto* existing = camera.GetComponent<GravityFollowCamera>()) {
         return existing;
      }

      return camera.AddComponent<GravityFollowCamera>();
   });

// =============================================================================
// プライベートメソッド実装
// =============================================================================

/// @brief 角速度を制限しながら、カメラの基準Upを目標の重力Upへ回転させる。
/// @details 惑星の切り替えで重力Upが急変したときも、カメラのロール変化を抑える。
Vector3 GravityFollowCamera::SmoothGravityUp(float deltaTime) {
   // 目標 up を正規化
   Vector3 targetUp = gravityUp_;
   float targetLen = targetUp.Length();

   if (targetLen < 1e-6f) {
      targetUp = {0.0f, 1.0f, 0.0f};
   } else {
      targetUp = targetUp * (1.0f / targetLen);
   }

   // 現在 up も念のため正規化（数値誤差の蓄積を防ぐ）
   float curLen = currentGravityUp_.Length();

   if (curLen < 1e-6f) {
      currentGravityUp_ = targetUp;
   } else {
      currentGravityUp_ = currentGravityUp_ * (1.0f / curLen);
   }

   // 回転前の Up を保存しておく（後でデルタ回転を算出するため）
   Vector3 oldUp = currentGravityUp_;

   // 角速度制限付きで目標 Up へ追従（180°近傍でも破綻しない）
   float maxRadiansDelta = settings_.gravityUpLerpSpeed * std::max(0.0f, deltaTime);
   currentGravityUp_ = CameraMath::RotateTowardsUnit(oldUp, targetUp, maxRadiansDelta);

   // ─────────────────────────────────────────────────────────────
   // 【重要】今フレームの Up デルタ回転を flatForward_ にも適用する
   //
   // なぜこれが必要か：
   //   Up が変化しても flatForward_ を「重力平面へ投影」するだけでは
   //   "up.Cross(flatForward_)" の符号が Up の通過点で反転し、
   //   カメラの right 方向が瞬間に逆を向いてロールが跳ぶ。
   //
   //   Up の角変化（oldUp → currentGravityUp_）と同じ回転を
   //   flatForward_ に掛け合わせることで、カメラ全体が剛体のように
   //   回転し、right の符号が反転しない。
   // ─────────────────────────────────────────────────────────────
   float cosAngle = std::clamp(oldUp.Dot(currentGravityUp_), -1.0f, 1.0f);

   if (cosAngle < 0.9999f) {
      Vector3 rotAxis = oldUp.Cross(currentGravityUp_);
      float axisLen = rotAxis.Length();

      if (axisLen > 1e-6f) {
         rotAxis = rotAxis * (1.0f / axisLen);
         float deltaAngle = std::acos(cosAngle);
         flatForward_ = RotateAroundUnitAxis(flatForward_, rotAxis, deltaAngle);
         float fLen = flatForward_.Length();

         if (fLen > 1e-6f) {
            flatForward_ = flatForward_ * (1.0f / fLen);
         }
      }
   }

   return currentGravityUp_;
}

/// @brief flatForward_ を現在の重力平面へ再投影し、right 軸を再構築する
/// @details gravityUp が変化すると前フレームの flatForward_ が平面外にズレるため、
///          毎フレーム投影し直すことで水平基底を常に正しい面に保つ。
///          退化（up と forward が平行）した場合は代替軸から復元する。
/// @return 正規化済みの right 軸（= up × flatForward_）
Vector3 GravityFollowCamera::RebuildBasis(const Vector3& up) {
   // flatForward_ を重力平面へ投影して正規化
   TryProjectUnitDirection(flatForward_, up, flatForward_);

   // right = up × forward。退化判定を行い、退化時は代替軸から両軸を復元する
   Vector3 right = up.Cross(flatForward_);
   float rLen = right.Length();

   if (rLen > 1e-6f) {
      right = right * (1.0f / rLen);
   } else {
      // up と flatForward_ がほぼ平行（極付近など）→ 代替ベクトルから right を作り直す
      Vector3 tmp = (std::abs(up.x) < 0.9f) ? Vector3{1, 0, 0} : Vector3{0, 1, 0};
      right = up.Cross(tmp);
      right = right * (1.0f / right.Length());
      flatForward_ = right.Cross(up);
      flatForward_ = flatForward_ * (1.0f / flatForward_.Length());
   }

   return right;
}

/// @brief ピッチを加味した eye 位置と cameraUp を計算する
/// @details pitch_ は重力Up 方向を 0 として右方向（right）軸周りに回転させた角度。
///          ピッチ前方をそのまま反転した方向が eye←pivot ベクトルになる。
///          cameraUp もピッチ回転後の上方向を使うことでカメラのロールが自然になる。
void GravityFollowCamera::ComputeEyeAndUp(
   const Vector3& up, const Vector3& right, Vector3& outEye, Vector3& outCameraUp) const {
   // ピッチ後の前方方向（pivot から eye への逆方向）
   Vector3 pitchedForward = RotateAroundUnitAxis(flatForward_, right, pitch_);
   float pfLen = pitchedForward.Length();

   if (pfLen > 1e-6f) {
      pitchedForward = pitchedForward * (1.0f / pfLen);
   }

   // eye = pivot の後方（−前方）に distance 分離れた位置
   outEye = pivotTarget_ + pitchedForward * (-std::max(0.5f, distance_ * driftDistanceScale_)) +
            up * driftCameraHeightOffset_;

   // cameraUp = 重力Upをピッチ軸（right）周りに同量回転させたベクトル
   // ピッチに合わせて Up もチルトさせることで、カメラが自然な傾きを保つ
   outCameraUp = RotateAroundUnitAxis(up, right, pitch_);
   float cuLen = outCameraUp.Length();

   if (cuLen > 1e-6f) {
      outCameraUp = outCameraUp * (1.0f / cuLen);
   }
}

/// @brief LookAt 行列を構築してカメラ状態へ書き込み、キャッシュ軸を更新する
/// @details MakeLookAtMatrix は eye・target・up から右手系ビュー行列を作成する。
///          cachedRight_ / cachedUp_ は外部から GetCameraRight/GetCameraUp で
///          参照されるため、ここで確定させる。
void GravityFollowCamera::ApplyLookAt(CameraState& state, const Vector3& eye, const Vector3& cameraUp) {
   // z 軸 = pivot → eye 方向（ビュー前方）
   const Vector3 lookTarget = pivotTarget_ + currentGravityUp_ * driftLookTargetHeightOffset_;
   Vector3 zaxis = lookTarget - eye;
   float zLen = zaxis.Length();

   if (zLen > 1e-6f) {
      zaxis = zaxis * (1.0f / zLen);
   }

   // x 軸 = cameraUp × zaxis（right 方向）
   Vector3 xaxis = cameraUp.Cross(zaxis);
   float xLen = xaxis.Length();

   if (xLen > 1e-6f) {
      xaxis = xaxis * (1.0f / xLen);
   } else {
      xaxis = cachedRight_; // 極端な退化時は前フレームの値を保持
   }

   // キャッシュ更新（外部から参照される Right / Up を確定）
   cachedRight_ = xaxis;
   cachedUp_ = zaxis.Cross(xaxis);

   // カメラ位置とビュー行列をカメラ状態へ反映
   state.transform.translation = eye;
   state.SetViewMatrix(MakeLookAtMatrix(eye, lookTarget, cameraUp));
}

/// @brief プレイヤー速度に応じた FOV ブーストを補間し state.fov へ反映する
/// @details 速度が speedBoostThreshold を超えると FOV が fovDefault + fovBoostMax まで
///          線形に広がる。視野が広がると周辺視野に流れが生じ、加速感が増す。
///          速度が下がると fovLerpSpeed に従って徐々に通常 FOV に戻る。
void GravityFollowCamera::UpdateAccelerationEffect(CameraState& state, float deltaTime) {
   // 速度がどれだけ「加速帯域」に入っているかを [0,1] で算出
   float speedRange = settings_.speedBoostMax - settings_.speedBoostThreshold;
   float boostAlpha = 0.0f;

   if (speedRange > 1e-4f) {
      boostAlpha = std::clamp((playerSpeed_ - settings_.speedBoostThreshold) / speedRange, 0.0f, 1.0f);
   }

   const float speedDelta = speedSpring_.SampleKickDelta(playerSpeed_, autoSpeed_);

   if (speedDelta != 0.0f) {
      // ミニターボ相当の急激な速度変化を追加で扱う。
      constexpr float kTurboKickPerSpeedDelta = 0.2f;
      const float magnitude = std::abs(speedDelta);
      const float turboAlpha = std::clamp(magnitude * kTurboKickPerSpeedDelta, 0.0f, 1.0f);
      const float signedStiffness = speedDelta > 0.0f ? settings_.springStiffness : -settings_.springStiffness;

      struct Impulse {
         float perSpeedDelta;
         float turbo;
         float boostLimit;
         float& velocity;
      };

      const Impulse impulses[] = {
         {settings_.accelToFovKick, settings_.turboFovKickMax, settings_.fovBoostMax, speedSpring_.fovVelocity},
         {settings_.accelToDistanceKick, settings_.turboDistanceKickMax, settings_.distanceBoostMax,
            speedSpring_.distanceVelocity},
      };

      // Springがすぐに伸びるよう、キック量にばね係数を掛けた値を速度へ直接加算する。
      for (const auto& impulse : impulses) {
         const float value = magnitude * impulse.perSpeedDelta + turboAlpha * impulse.turbo;
         impulse.velocity += std::clamp(value, 0.0f, impulse.boostLimit + impulse.turbo) * signedStiffness;
      }
   }

   speedSpring_.Step(settings_.springStiffness, settings_.springDamping, deltaTime);

   // 目標 FOV = 通常FOV + 速度比例ブースト + Springキック
   float baseFov = CameraMath::ClampCameraFov(settings_.fovDefault);
   float targetFov = baseFov + std::max(0.0f, settings_.fovBoostMax) * boostAlpha + speedSpring_.fovOffset;
   targetFov = CameraMath::ClampCameraFov(targetFov);

   // 最終FOVは指数平滑で追従
   if (!std::isfinite(currentFov_)) {
      currentFov_ = baseFov;
   }

   float t = CameraMath::ExpSmoothingFactor(settings_.fovLerpSpeed, deltaTime);
   currentFov_ = currentFov_ + (targetFov - currentFov_) * t;
   currentFov_ = CameraMath::ClampCameraFov(currentFov_);

   state.fov = currentFov_;
}

/// @brief 目標 eye オフセット（ピボット相対）を lerp 補間し、ワールド eye 位置を返す
/// @details 【なぜ相対オフセットで補間するか】
///          絶対座標で補間すると、ピボット（プレイヤー）が移動するたびに
///          理想 eye も一緒にワールド空間を動く。この場合の補間パスは
///          「前フレームの eye（旧ピボット後方）→ 今フレームの eye（新ピボット後方）」
///          という直線を通るため、一瞬プレイヤーを突き抜けるルートになり得る。
///
///          ピボット相対のオフセット（= eye - pivot）を補間すると、
///          補間パスは常に「ピボットを原点とした後方の弧」を描くため
///          カメラがプレイヤーの前方に入り込むことがなくなる。
Vector3 GravityFollowCamera::SmoothEye(const Vector3& targetEye, float deltaTime) {
   // ピボットから見た理想オフセット
   Vector3 targetOffset = targetEye - pivotTarget_;

   // Springによる距離キックを後方方向へ加算
   float baseLen = targetOffset.Length();

   if (baseLen > 1e-6f) {
      Vector3 backDir = targetOffset * (1.0f / baseLen);
      targetOffset = targetOffset + backDir * speedSpring_.distanceOffset;
   }

   if (!isEyeInitialized_) {
      // 初回はスナップ（補間履歴なし）
      currentEyeOffset_ = targetOffset;
      isEyeInitialized_ = true;
      return pivotTarget_ + currentEyeOffset_;
   }

   // ピボット相対オフセットを補間する
   // → ピボットが動いてもオフセットの方向・長さが滑らかに変化するだけで
   //    補間パスがピボットを挟んで対側へ渡ることはない
   float t = CameraMath::ExpSmoothingFactor(settings_.positionLerpSpeed, deltaTime);
   currentEyeOffset_ = Vector3::Lerp(currentEyeOffset_, targetOffset, t);

   // ワールド座標に戻して返す
   return pivotTarget_ + currentEyeOffset_;
}

// =============================================================================
// パブリックメソッド実装
// =============================================================================

void GravityFollowCamera::MutateCameraState(CameraState& state, float deltaTime) {
   // ① 重力Up を目標値へ向けてスムーズに補間する
   //    → 惑星切り替え時の急激なロール変化を防ぐ
   Vector3 up = SmoothGravityUp(deltaTime);

   // ② 水平基底（flatForward_, right）を現在の重力平面に合わせて再構築する
   //    → gravityUp の変化に追従し、常に正しい水平軸を維持する
   Vector3 right = RebuildBasis(up);

   // ③ ピッチを加味した eye 位置と cameraUp を算出する
   Vector3 eye, cameraUp;
   ComputeEyeAndUp(up, right, eye, cameraUp);

   // ④ eye 位置を補間して急激なテレポートを防ぐ
   //    → ピボット（プレイヤー位置）が瞬間移動した場合や惑星切り替え時に
   //      カメラ位置が急変するのを positionLerpSpeed に従い滑らかに追従させる
   eye = SmoothEye(eye, deltaTime);

   // ⑤ LookAt 行列を構築してカメラ状態へ反映する（補間済み eye を使用）
   ApplyLookAt(state, eye, cameraUp);

   // ⑥ プレイヤー速度に応じた FOV ブーストを適用する（加速感の演出）
   UpdateAccelerationEffect(state, deltaTime);
}

void GravityFollowCamera::ApplyVehicleLookInput(const Vector2& input, float deltaTime) {
   if (input.x == 0.0f && input.y == 0.0f) return;

   // 正規化入力を既存のマウス感度（rad/pixel）で扱えるようピクセル相当量に換算する。
   constexpr float kLookPixelsPerSecond = 150.0f;
   ProcessInput({input.x * kLookPixelsPerSecond * deltaTime, input.y * kLookPixelsPerSecond * deltaTime}, 0, true);
}

void GravityFollowCamera::ProcessInput(const Vector2& mouseDelta, int32_t wheelDelta, bool isDragging) {
   // ドラッグ中はヨー（水平旋回）とピッチ（上下角）を更新する
   if (isDragging) {
      if (std::abs(mouseDelta.x) > 1e-6f) {
         // ヨー = 現在の補間済み重力Up 周りに flatForward_ を回転させる
         // currentGravityUp_ を使うことで補間中も自然な旋回になる
         Vector3 up = currentGravityUp_;
         float upLen = up.Length();

         if (upLen > 1e-6f) {
            up = up * (1.0f / upLen);
            flatForward_ = RotateAroundUnitAxis(flatForward_, up, mouseDelta.x * settings_.rotateSpeed);
            float len = flatForward_.Length();

            if (len > 1e-6f) {
               flatForward_ = flatForward_ * (1.0f / len);
            }
         }
      }

      // ピッチ = 上下入力で更新。過度な反転（真上・真下）を防ぐためにクランプする
      pitch_ -= mouseDelta.y * settings_.rotateSpeed;
      pitch_ = std::clamp(pitch_, 0.1f, 1.4f);
   }

   // ホイール入力でカメラ距離を更新（近すぎないようにクランプ）
   if (wheelDelta != 0) {
      distance_ -= wheelDelta * settings_.scrollSpeed;
      distance_ = std::max(1.0f, distance_);
   }
}

Vector3 GravityFollowCamera::GetCameraUp() const {
   return cachedUp_;
}

Vector3 GravityFollowCamera::GetCameraRight() const {
   return cachedRight_;
}

void GravityFollowCamera::ApplyVehicleFollowInput(const VehicleCameraFollowInput& input) {
   gravityUp_ = input.gravityUp;
   pivotTarget_ = input.target;
   playerSpeed_ = input.speed;
   autoSpeed_ = input.autoSpeed;
}

void GravityFollowCamera::ApplyVehicleEffectInput(const VehicleCameraEffectInput& input) {
   driftDistanceScale_ = std::clamp(std::isfinite(input.distanceScale) ? input.distanceScale : 1.0f, 0.5f, 1.0f);
   driftCameraHeightOffset_ = std::isfinite(input.cameraHeightOffset) ? input.cameraHeightOffset : 0.0f;
   driftLookTargetHeightOffset_ = std::isfinite(input.lookTargetHeightOffset) ? input.lookTargetHeightOffset : 0.0f;
}

} // namespace App
