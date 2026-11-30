#include "GameEngine/pch.h"
#include "GameEngine/Scene/Camera/CameraManager.h"
#include "GameEngine/Scene/Camera/Core/CinemachineBrain.h"
#include "GameEngine/Scene/Camera/Camera.h"

namespace GameEngine {

CinemachineBrain* CameraManager::GetActiveBrain() {
   return activeBrain_;
}

Camera* CameraManager::GetActiveCamera() {
   CinemachineBrain* brain = GetActiveBrain();

   if (!brain) {
      return nullptr;
   }

   return brain->GetOutputCamera();
}

const CinemachineBrain* CameraManager::GetActiveBrain() const {
   return activeBrain_;
}

const Camera* CameraManager::GetActiveCamera() const {
   const auto* brain = GetActiveBrain();
   return brain ? brain->GetOutputCamera() : nullptr;
}

}
