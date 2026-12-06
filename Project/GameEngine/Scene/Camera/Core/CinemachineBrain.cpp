#include "GameEngine/pch.h"
#include <cstdint>
#include "GameEngine/Scene/Camera/Core/CinemachineBrain.h"
#include "GameEngine/Scene/Camera/Camera.h"
#include "GameEngine/Utility/Logger.h"
#include <algorithm>
#include <cmath>

namespace GameEngine {

CinemachineBrain::CinemachineBrain(std::unique_ptr<Camera> outputCamera) : outputCamera_(std::move(outputCamera)) {
}

CinemachineBrain::~CinemachineBrain() = default;

void CinemachineBrain::SetCameraMotionPaused(bool paused, float resumeBlendSeconds, BlendEasing resumeBlendEasing) {
   if (cameraMotionPaused_ == paused) return;

   cameraMotionPaused_ = paused;

   if (paused) {
      activeBlend_.reset();
      return;
   }

   auto* selectedCamera = FindHighestPriorityCamera();

   // 同じVirtualCameraでも停止解除直後の追従計算で姿勢が変わるため、
   // 計算前の表示状態を始点に固定し、毎フレーム更新される追従先へ補間する。
   if (selectedCamera && std::isfinite(resumeBlendSeconds) && resumeBlendSeconds > 0.0f) {
      activeCamera_ = selectedCamera;
      activeBlend_ = BlendLayer{currentState_, selectedCamera, resumeBlendSeconds, 0.0f, resumeBlendEasing};
   }
}

void CinemachineBrain::Update(float deltaTime) {
   if (cameraMotionPaused_) {
      // 停止中も優先度による選択は反映するが、追従計算や時間補間は進めない。
      // Cutで残っているブレンドも破棄し、シーンに保存された状態を固定出力する。
      Cut(FindHighestPriorityCamera());

      ApplyStateToOutputCamera();
      return;
   }

   // 選択中だけでなく全候補を先に更新し、優先度が切り替わった瞬間にも
   // 新しいカメラの追従状態がそのフレームのターゲット位置へ追いついているようにする。
   // 登録済みVirtualCameraを全てUpdate
   for (VirtualCamera* vcam : virtualCameras_) {
      if (vcam && vcam->IsActive()) {
         vcam->Update(deltaTime);
      }
   }

   // 最高優先度のカメラを検索
   VirtualCamera* highestPriority = FindHighestPriorityCamera();

   // アクティブカメラが変更された場合、ブレンド開始
   if (!highestPriority) {
      Cut(nullptr);
   } else if (highestPriority != activeCamera_) {
      BlendToCamera(highestPriority);
   }

   // ブレンド処理
   if (activeBlend_) {
      UpdateBlend(deltaTime);
   } else if (activeCamera_) {
      currentState_ = activeCamera_->GetState();
   }

   // 出力カメラに適用
   ApplyStateToOutputCamera();
}

void CinemachineBrain::UpdateEditorPreview(float deltaTime, VirtualCamera* editorDrivenCamera) {
   if (editorDrivenCamera && editorDrivenCamera->IsActive()) {
      // Edit/Paused中はゲーム用VirtualCameraの追従処理を止め、
      // シーン閲覧に必要なDebugCameraだけ入力を反映する。
      editorDrivenCamera->Update(deltaTime);
   }

   // 登録済みカメラのstateは更新せず、現在の優先度だけで出力先を選ぶ。
   VirtualCamera* highestPriority = FindHighestPriorityCamera();

   if (highestPriority != activeCamera_) {
      // 停止中のプレビューでは時間経過ブレンドを進めず、編集対象の姿勢を即座に確認できるようにする。
      Cut(highestPriority);
   } else if (activeCamera_) {
      // ブレンド中にPausedへ入った場合は現在の見た目を保持し、通常時だけ編集後のstateを出力へ反映する。
      if (!activeBlend_) {
         currentState_ = activeCamera_->GetState();
      }
   }

   ApplyStateToOutputCamera();
}

VirtualCamera* CinemachineBrain::FindHighestPriorityCamera() const {
   VirtualCamera* highest = nullptr;

   // 同一優先度では先に登録されたカメラを維持し、毎フレーム選択が揺れないよう厳密な > で比較する。
   for (VirtualCamera* vcam : virtualCameras_) {
      if (vcam && vcam->IsActive() && (!highest || vcam->GetPriority() > highest->GetPriority())) {
         highest = vcam;
      }
   }

   return highest;
}

void CinemachineBrain::BlendToCamera(VirtualCamera* newCamera) {
   if (newCamera == nullptr) return;

   if (activeCamera_ != nullptr && defaultBlendTime_ > 0.0f) {
      // 最新要求で置き換える。完了後に古い切り替えが再開しないよう、
      // 現在表示中の姿勢だけを始点として保持する。
      activeBlend_ = BlendLayer{currentState_, newCamera, defaultBlendTime_, 0.0f};
   } else {
      // 前のカメラがないかブレンド時間が0の場合は即座に切り替え
      currentState_ = newCamera->GetState();
      activeBlend_.reset();
   }

   activeCamera_ = newCamera;
}

void CinemachineBrain::UpdateBlend(float deltaTime) {
   if (!activeBlend_ || !activeCamera_) return;

   // 最後に要求された切り替えだけを、要求時に表示していたstateから進める。
   BlendLayer& layer = *activeBlend_;
   layer.progress += deltaTime / layer.duration;

   if (layer.progress >= 1.0f) {
      // このレイヤーのブレンド完了
      currentState_ = layer.toCamera->GetState();
      activeBlend_.reset();
   } else {
      const float t = std::clamp(layer.progress, 0.0f, 1.0f);
      float easedT = t;

      // 位置・姿勢・画角に同じ曲線を適用し、演出全体の到着タイミングを揃える。
      switch (layer.easing) {
         case BlendEasing::EaseIn:
            easedT = Easing::EaseInCubic(0.0f, 1.0f, t);
            break;
         case BlendEasing::EaseOut:
            easedT = Easing::EaseOutCubic(0.0f, 1.0f, t);
            break;
         case BlendEasing::EaseInOut:
            // Smoothstepで始端・終端の速度を0にし、カメラ切り替え時の速度段差を抑える。
            easedT = t * t * (3.0f - 2.0f * t);
            break;
         case BlendEasing::Linear:
         default:
            break;
      }

      currentState_ = CameraState::Lerp(layer.fromState, layer.toCamera->GetState(), easedT);
   }
}

void CinemachineBrain::ApplyStateToOutputCamera() {
   if (outputCamera_ == nullptr) return;

   outputCamera_->ApplyState(currentState_);
}

void CinemachineBrain::RegisterVirtualCamera(VirtualCamera* vcam, std::optional<size_t> position) {
   if (vcam == nullptr) return;

   if (position && *position > virtualCameras_.size()) {
      Logger::Fail("Invalid virtual camera registration position: " + vcam->GetId());
   }

   auto it = std::find(virtualCameras_.begin(), virtualCameras_.end(), vcam);

   if (it == virtualCameras_.end()) {
      virtualCameras_.insert(virtualCameras_.begin() + position.value_or(virtualCameras_.size()), vcam);
   }
}

void CinemachineBrain::UnregisterVirtualCamera(VirtualCamera* vcam) {
   virtualCameras_.erase(std::remove(virtualCameras_.begin(), virtualCameras_.end(), vcam), virtualCameras_.end());

   // fromStateは値だが切り替え先は非所有参照なので、所有者が破棄する前に外す。
   // 無関係なカメラの解除では、現在進行中のブレンドを維持する。
   if (activeBlend_ && activeBlend_->toCamera == vcam) {
      activeBlend_.reset();
   }

   // 選択中の候補が消えた場合は残りから即座に選び直し、破棄済みポインターを保持しない。
   if (activeCamera_ == vcam) {
      activeCamera_ = FindHighestPriorityCamera();
   }
}

void CinemachineBrain::Cut(VirtualCamera* vcam) {
   // 選択解除時も古い補間を破棄する。候補がなければ最後に出力した姿勢を維持する。
   activeCamera_ = vcam;
   activeBlend_.reset();

   if (vcam) {
      currentState_ = vcam->GetState();
   }
}

} // namespace GameEngine

namespace GameEngine {

std::vector<const VirtualCamera*> CinemachineBrain::GetVirtualCameras() const {
   return {virtualCameras_.begin(), virtualCameras_.end()};
}

} // namespace GameEngine
