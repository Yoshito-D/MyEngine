#pragma once

namespace GameEngine {
class Camera;
class CinemachineBrain;

/// @brief カメラマネージャークラス
/// CameraUnit（Brain+Camera）を複数管理しRendererへ出力カメラを提供する
class CameraManager {
public:
   /// @brief 現在のシーンが所有する出力を選択する。シーンを破棄する前に参照を解除する。
   void SetActiveBrain(CinemachineBrain* brain) { activeBrain_ = brain; }

   /// @brief アクティブなBrainを取得（shortcut）
   CinemachineBrain* GetActiveBrain();

   /// @brief const Managerからはアクティブな出力を読み取り専用で観測する。
   const CinemachineBrain* GetActiveBrain() const;

   /// @brief アクティブなカメラを取得（Renderer用）
   Camera* GetActiveCamera();

   /// @brief const Managerからはアクティブな出力を読み取り専用で観測する。
   const Camera* GetActiveCamera() const;

private:
   CinemachineBrain* activeBrain_ = nullptr; ///< 現在のシーンが所有する非所有参照。
};
}
