#pragma once

#include "GameEngine/Scene/Camera/Core/CameraState.h"
#include "GameEngine/Scene/Camera/Core/VirtualCamera.h"
#include <vector>
#include <optional>
#include <memory>
#include <climits>

namespace GameEngine {

class Camera;

/// @brief Cinemachineのメイン制御クラス
/// 複数のVirtualCameraを管理し、最終的なカメラ状態を計算
class CinemachineBrain {
public:
   /// @brief カメラ移行の補間曲線。EaseIn/Outは3次曲線、EaseInOutはSmoothstepを使用する。
   enum class BlendEasing : std::int32_t {
      Linear,
      EaseIn,
      EaseOut,
      EaseInOut,
   };

   /// @brief 出力カメラの所有権を受け取り、Brainを構築する。
   /// @param outputCamera 状態を反映する出力先。所有権を移譲する。
   explicit CinemachineBrain(std::unique_ptr<Camera> outputCamera);

   /// @brief 所有出力カメラとブレンド状態を破棄する。
   ~CinemachineBrain();

   /// @brief 出力カメラを取得
   Camera* GetOutputCamera() { return outputCamera_.get(); }

   /// @brief const Brainからはカメラを読み取り専用で観測する。
   const Camera* GetOutputCamera() const { return outputCamera_.get(); }

   /// @brief 更新処理
   /// @param deltaTime フレーム時間
   void Update(float deltaTime);

   /// @brief エディタ停止中のプレビュー更新
   /// @param deltaTime フレーム時間
   /// @param editorDrivenCamera 入力操作だけを反映するエディタ用VirtualCamera
   void UpdateEditorPreview(float deltaTime, VirtualCamera* editorDrivenCamera);

   /// @brief 仮想カメラを登録する。同じ優先度では登録順に選択する。
   /// @param position 指定位置へ挿入し、省略時は末尾に追加する。
   void RegisterVirtualCamera(VirtualCamera* vcam, std::optional<size_t> position = {});

   /// @brief VirtualCameraの登録解除
   void UnregisterVirtualCamera(VirtualCamera* vcam);

   /// @brief 現在のカメラ状態を取得
   const CameraState& GetCurrentState() const { return currentState_; }

   /// @brief アクティブなVirtualCameraを取得
   VirtualCamera* GetActiveCamera() { return activeCamera_; }

   /// @brief const Brainからはカメラを読み取り専用で観測する。
   const VirtualCamera* GetActiveCamera() const { return activeCamera_; }

   /// @brief デフォルトのブレンド時間を設定
   void SetDefaultBlendTime(float seconds) { defaultBlendTime_ = seconds; }

   float GetDefaultBlendTime() const { return defaultBlendTime_; }

   /// @brief ランタイムの追従更新とカメラ間ブレンドを一時停止する
   /// @param paused trueの間は選択中カメラの保存状態をそのまま出力する
   /// @param resumeBlendSeconds 停止解除時に表示中の姿勢から追従状態へ移る秒数。0なら即時反映。
   /// @param resumeBlendEasing 停止解除時の補間曲線。
   void SetCameraMotionPaused(
      bool paused, float resumeBlendSeconds = 0.5f, BlendEasing resumeBlendEasing = BlendEasing::EaseInOut);

   /// @brief ランタイムのカメラ更新が一時停止中か取得する
   /// @return 追従更新とブレンドを停止している場合はtrue
   bool IsCameraMotionPaused() const { return cameraMotionPaused_; }

   /// @brief 補間を解除し、指定のカメラの姿勢へ即座に切り替える。
   /// @param vcam 切替先。nullptrの場合は選択を解除し、最後に出力した姿勢を保つ。
   void Cut(VirtualCamera* vcam);

   /// @brief 登録されているVirtualCameraの数を取得
   size_t GetVirtualCameraCount() const { return virtualCameras_.size(); }

   /// @brief 登録されているVirtualCamera一覧を取得
   std::vector<VirtualCamera*> GetVirtualCameras() { return virtualCameras_; }

   /// @brief 登録配列を公開せず、constカメラの一覧を作る。
   std::vector<const VirtualCamera*> GetVirtualCameras() const;

private:
   /// @brief ブレンド中の1層を表す構造体
   struct BlendLayer {
      CameraState fromState;                       // ブレンド開始時の状態
      VirtualCamera* toCamera;                     // ブレンド先カメラ
      float duration;                              // ブレンド時間
      float progress;                              // 進行度 [0, 1]
      BlendEasing easing = BlendEasing::EaseInOut; // この移行に使う補間曲線
   };

   VirtualCamera* FindHighestPriorityCamera() const;
   void BlendToCamera(VirtualCamera* newCamera);
   void UpdateBlend(float deltaTime);
   void ApplyStateToOutputCamera();

   std::vector<VirtualCamera*> virtualCameras_;     ///< 登録されているVirtualCamera一覧。
   std::unique_ptr<Camera> outputCamera_ = nullptr; ///< 選択・合成した仮想カメラ状態を反映する所有出力カメラ。

   VirtualCamera* activeCamera_ = nullptr; ///< アクティブなVirtualCamera。

   CameraState currentState_; ///< 現在のカメラ状態。

   /// @brief 現在の表示状態から最新の切り替え先へ進むブレンド
   std::optional<BlendLayer> activeBlend_;

   float defaultBlendTime_ = 0.5f;   ///< 仮想カメラの切り替えに使う既定の補間時間（秒）。
   bool cameraMotionPaused_ = false; ///< ランタイムのカメラ更新が一時停止中かどうかする。
};

} // namespace GameEngine
