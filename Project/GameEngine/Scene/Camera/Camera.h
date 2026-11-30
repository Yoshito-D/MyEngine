#pragma once

#include "GameEngine/Math/VectorMath.h"
#include "GameEngine/Window/Window.h"
#include "GameEngine/Graphics/Device/GraphicsDevice.h"
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl.h>

namespace GameEngine {

/// @brief カメラクラス（GPUリソース管理とマトリックス計算）
struct CameraState;

class Camera {
public:
   /// @brief GPU定数を確保する前のカメラを構築する。
   Camera() = default;

   /// @brief 視点定数バッファの暗黙な共有を禁止する。
   Camera(const Camera&) = delete;

   /// @brief 異なる姿勢から同じGPU定数を書き換えるコピー代入を禁止する。
   Camera& operator=(const Camera&) = delete;

   /// @brief 透視投影カメラの既定垂直FOV（ラジアン）
   static constexpr float kDefaultFovY = 0.45f;

   /// @brief 透視投影で設定できる最小垂直FOV（度）。
   static constexpr float kMinFovDegrees = 1.0f;

   /// @brief 透視投影で設定できる最大垂直FOV（度）。
   static constexpr float kMaxFovDegrees = 179.0f;

   /// @brief カメラの既定ニアクリップ距離
   static constexpr float kDefaultNearClip = 0.01f;

   /// @brief カメラの既定ファークリップ距離
   static constexpr float kDefaultFarClip = 100.0f;

   /// @brief シェーダーが参照するカメラ定数
   struct GpuCameraData {
      Vector3 worldPosition; ///< カメラのワールド位置
   };

   /// @brief プロジェクションタイプ
   enum class ProjectionType {
      Perspective, ///< 透視投影
      Orthographic ///< 平行投影
   };

   /// @brief 初期化
   /// @param transform カメラのトランスフォーム
   /// @param projectionType プロジェクションタイプ
   void Initialize(
      GraphicsDevice& device, const Transform& transform = Transform(), ProjectionType projectionType = ProjectionType::Perspective);

   /// @brief 更新（ビュープロジェクション行列を再計算）
   void Update();

   /// @brief 計算済みの姿勢・投影設定・ビュー上書きを検証して行列とGPUへ一括反映する。
   void ApplyState(const CameraState& state);

   /// @brief カメラの位置・回転・拡縮をまとめて設定する
   /// @param transform 新しいトランスフォーム
   void SetTransform(const Transform& transform);

   /// @brief カメラのトランスフォームを取得する
   /// @return 現在のトランスフォーム
   const Transform& GetTransform() const { return transform_; }

   /// @brief カメラのワールド位置を設定する
   /// @param position ワールド位置
   void SetPosition(const Vector3& position);

   /// @brief カメラのワールド位置を取得する
   /// @return ワールド位置
   Vector3 GetPosition() const { return transform_.translation; }

   /// @brief カメラ回転をEuler角で設定する
   /// @param rotation XYZ回転（ラジアン）
   void SetRotation(const Vector3& rotation);

   /// @brief カメラ回転をEuler角で取得する
   /// @return XYZ回転（ラジアン）
   Vector3 GetRotation() const { return transform_.GetActiveEuler(); }

   /// @brief カメラ回転をQuaternionで設定する
   /// @param quaternion ワールド回転
   void SetQuaternion(const Quaternion& quaternion);

   /// @brief カメラ回転をQuaternionで取得する
   /// @return ワールド回転
   Quaternion GetQuaternion() const { return transform_.GetActiveQuaternion(); }

   /// @brief カメラのスケールを設定する
   /// @param scale 各軸のスケール
   void SetScale(const Vector3& scale);

   /// @brief カメラのスケールを取得する
   /// @return 各軸のスケール
   Vector3 GetScale() const { return transform_.scale; }

   // 投影設定

   /// @brief 透視投影の垂直 FOV を設定する
   /// @param fovY 垂直視野角（ラジアン）
   /// @details 無効値や負値で射影行列が壊れないよう、安全な角度範囲へ丸める。
   void SetFovY(float fovY);

   /// @brief 透視投影の垂直視野角を取得する
   /// @return 垂直視野角（ラジアン）
   float GetFovY() const { return fovY_; }

   /// @brief 投影面のアスペクト比を設定する
   /// @param aspectRatio 幅を高さで割った比率
   void SetAspectRatio(float aspectRatio);

   /// @brief 投影面のアスペクト比を取得する
   /// @return 幅を高さで割った比率
   float GetAspectRatio() const { return aspectRatio_; }

   /// @brief ニアクリップ距離を設定する
   /// @param nearClip カメラから近平面までの距離
   void SetNearClip(float nearClip);

   /// @brief ニアクリップ距離を取得する
   /// @return カメラから近平面までの距離
   float GetNearClip() const { return nearClip_; }

   /// @brief ファークリップ距離を設定する
   /// @param farClip カメラから遠平面までの距離
   void SetFarClip(float farClip);

   /// @brief ファークリップ距離を取得する
   /// @return カメラから遠平面までの距離
   float GetFarClip() const { return farClip_; }

   /// @brief 透視投影または平行投影へ切り替える
   /// @param type 使用する投影方式
   void SetProjectionType(ProjectionType type);

   /// @brief 現在の投影方式を取得する
   /// @return 透視投影または平行投影
   ProjectionType GetProjectionType() const { return projectionType_; }

   /// @brief 平行投影の投影サイズを設定する
   /// @param width 投影幅
   /// @param height 投影高さ
   void SetOrthographicSize(float width, float height);

   /// @brief 現在のビュー・プロジェクション合成行列を取得する
   /// @return ビュープロジェクション行列
   Matrix4x4 GetViewProjectionMatrix() const { return viewProjectionMatrix_; }

   /// @brief 現在のビュー行列を取得する
   /// @return ワールドからカメラ空間への行列
   Matrix4x4 GetViewMatrix() const { return viewMatrix_; }

   /// @brief ImGuizmoへ渡す変更可能なCameraのビュー行列値を取得する
   /// @return ワールドからカメラ空間への行列
   Matrix4x4 GetViewMatrixForImGuizmo() { return viewMatrix_; }

   /// @brief 現在の設定から投影行列を構築する
   /// @return 投影方式に対応するプロジェクション行列
   Matrix4x4 GetProjectionMatrix() const;

   /// @brief カメラのワールド前方ベクトルを取得する
   /// @return 正規化された前方方向
   Vector3 GetForward() const;

   /// @brief カメラ定数を保持するGPUリソースを取得する
   /// @return GpuCameraData用定数バッファ
   ID3D12Resource* GetCameraResource() const { return cameraResource_.Get(); }

   /// @brief 現在のワールド位置をGPU定数バッファへ反映する

private:
   void UpdateGpuCameraData();
   Transform transform_;                                                      ///< カメラのトランスフォーム。
   float fovY_ = kDefaultFovY;                                                ///< 透視投影の垂直視野角（ラジアン）。
   float aspectRatio_ = 0.0f;                                                 ///< 投影面のアスペクト比。
   float nearClip_ = kDefaultNearClip;                                        ///< ニアクリップ距離。
   float farClip_ = kDefaultFarClip;                                          ///< ファークリップ距離。
   float orthographicWidth_ = static_cast<float>(Window::kResolutionWidth);   ///< 平行投影で表示する空間の横幅。
   float orthographicHeight_ = static_cast<float>(Window::kResolutionHeight); ///< 平行投影で表示する空間の高さ。
   ProjectionType projectionType_ = ProjectionType::Perspective;              ///< 現在の投影方式。

   Matrix4x4 viewProjectionMatrix_{}; ///< 現在のビュー・プロジェクション合成行列。
   Matrix4x4 viewMatrix_{};           ///< 現在のビュー行列。

   /// @brief カメラの位置・投影設定を保持する所有GPUリソース。
   Microsoft::WRL::ComPtr<ID3D12Resource> cameraResource_ = nullptr;
   GpuCameraData* gpuCameraData_ = nullptr; ///< カメラ定数バッファの永続Map先。
};

} // namespace GameEngine
