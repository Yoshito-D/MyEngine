#include "GameProject/App/Component/Camera/CameraModeSwitcher.h"
#include "GameEngine/Editor/ParameterAssetEditor.h"
#include <cstdint>

#include "GameProject/App/Component/Camera/IVehicleCamera.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Scene/Camera/Core/VirtualCamera.h"
#include "GameEngine/Scene/SceneWorld.h"
#include "GameProject/App/Component/Camera/ICameraViewInputCapture.h"
#include "GameProject/App/Component/Vehicle/VehicleController.h"
#include "GameProject/App/Component/Vehicle/VehicleInputComponent.h"
#include <algorithm>

#ifdef USE_IMGUI
#include "GameEngine/Editor/EditorReferenceWidgets.h"
#include "GameEngine/Editor/ImGui/ImGuiManager.h"
#endif

namespace App {

void CameraModeSwitcher::OnReferencesChanged(GameEngine::SceneWorld& sceneWorld) {
   viewInputCaptureIds_.clear();

   for (const auto* object : sceneWorld.GetObjectStore().GetObjects()) {
      if (object->GetComponentDerived<ICameraViewInputCapture>()) {
         viewInputCaptureIds_.push_back(object->GetEntityId());
      }
   }

   cameras_.clear();
   cameras_.reserve(cameraIds_.size());

   // ID順を保持することで、シリアライズされた初期インデックスと入力による巡回順を一致させる。
   for (const auto& cameraId : cameraIds_) {
      cameras_.push_back(sceneWorld.FindVirtualCamera(cameraId));
   }

   currentIndex_ = cameras_.empty() ? 0 : std::min(currentIndex_, cameras_.size() - 1);
}

void CameraModeSwitcher::OnSceneLoaded(GameEngine::SceneWorld& sceneWorld) {
   OnReferencesChanged(sceneWorld);
   currentIndex_ = cameras_.empty() ? 0 : std::min(initialIndex_, cameras_.size() - 1);
   ApplyMode();
}

void CameraModeSwitcher::Update(float deltaTime) {
   const auto* input = HasOwner() ? GetOwner().GetComponent<VehicleInputComponent>() : nullptr;

   if (!input) return;

   // 走行停止中は視点操作も止める。手動切替は従来どおり非Releaseだけで受け付ける。
   const auto* controller = GetOwner().GetComponent<VehicleController>();

   if (controller && controller->CanControl()) {
      auto* selected = GetSelectedCamera();
      auto* vehicleCamera = selected ? selected->GetComponent<IVehicleCamera>() : nullptr;

      if (vehicleCamera && vehicleCamera->GetVehicleCameraComponent().IsEnabled()) {
         // 地図が開いている間だけ同じ視点入力をミニマップが使う。
         const bool controlsCamera = input->IsEnabled() && !IsViewInputCaptured();
         const auto look = controlsCamera ? input->GetViewInput() : GameEngine::Vector2{};
         vehicleCamera->ApplyVehicleLookInput(look, deltaTime);
      }
   }

#ifdef MYPROJECT_NON_RELEASE
   if (!cameras_.empty() && input->IsNextCameraTriggered()) {
      currentIndex_ = (currentIndex_ + 1) % cameras_.size();
      ApplyMode();
   }
#endif
}

bool CameraModeSwitcher::IsViewInputCaptured() const {
   const auto* world = GetOwner().GetWorld();

   if (!world) {
      return false;
   }

   // IDから毎回引き直し、プレイ中に外されたHUDを参照しない。
   return std::ranges::any_of(viewInputCaptureIds_, [&](const std::string& id) {
      const auto* object = world->FindObjectById(id);
      const auto* capture = object ? object->GetComponentDerived<ICameraViewInputCapture>() : nullptr;
      return capture && capture->HandlesViewInputFor(GetOwner());
   });
}

bool CameraModeSwitcher::SwitchToCamera(const std::string& cameraId) {
   const auto cameraIt = std::find(cameraIds_.begin(), cameraIds_.end(), cameraId);

   if (cameraIt == cameraIds_.end()) {
      return false;
   }

   const size_t cameraIndex = static_cast<size_t>(std::distance(cameraIds_.begin(), cameraIt));

   if (cameraIndex >= cameras_.size() || !cameras_[cameraIndex]) {
      return false;
   }

   currentIndex_ = cameraIndex;
   ApplyMode();
   return true;
}

nlohmann::json CameraModeSwitcher::Serialize() const {
   return nlohmann::json{{"cameraIds", cameraIds_}, {"initialIndex", initialIndex_}};
}

nlohmann::json CameraModeSwitcher::GetSharedParameters() const {
   return ExtractSharedParameters({"cameraIds"});
}

void CameraModeSwitcher::Deserialize(const nlohmann::json& data) {
   ReadParameters(data);
}

void CameraModeSwitcher::ApplySharedParameters(const nlohmann::json& data) {
   ReadParameters(data);
}

void CameraModeSwitcher::ReadParameters(const nlohmann::json& data) {
   if (!data.is_object()) return;

   if (data.contains("cameraIds") && data.at("cameraIds").is_array()) {
      cameraIds_.clear();

      for (const auto& cameraId : data.at("cameraIds")) {
         if (cameraId.is_string()) {
            cameraIds_.push_back(cameraId.get<std::string>());
         }
      }
   }

   if (data.contains("initialIndex") && data.at("initialIndex").is_number_unsigned()) {
      initialIndex_ = data.at("initialIndex").get<size_t>();
   }
}

void CameraModeSwitcher::ApplyMode() {
   // Brainは優先度最大のカメラを選ぶため、選択対象だけを基準値へ上げる。
   for (size_t index = 0; index < cameras_.size(); ++index) {
      if (cameras_[index]) {
         cameras_[index]->SetPriority(index == currentIndex_ ? 0 : -1);
      }
   }
}

#ifdef USE_IMGUI
void CameraModeSwitcher::DrawInspector() {
   const std::string header = GameEngine::MakeObjectComponentHeaderLabel(kTypeName);

   if (!GameEngine::DrawParameterInspectorHeader(header.c_str())) return;

   for (size_t index = 0; index < cameraIds_.size(); ++index) {
      ImGui::PushID(static_cast<std::int32_t>(index));
      GameEngine::EditorUI::CameraReference("Camera", cameraIds_[index]);

      if (ImGui::RadioButton("Initial Camera", initialIndex_ == index)) {
         initialIndex_ = index;
      }

      ImGui::BeginDisabled(index == 0);
      const bool up = ImGui::SmallButton("Up");
      ImGui::EndDisabled();
      ImGui::SameLine();
      ImGui::BeginDisabled(index + 1 == cameraIds_.size());
      const bool down = ImGui::SmallButton("Down");
      ImGui::EndDisabled();
      ImGui::SameLine();
      const bool remove = ImGui::SmallButton("Remove");
      ImGui::PopID();

      if (up || down) {
         const size_t other = up ? index - 1 : index + 1;
         std::swap(cameraIds_[index], cameraIds_[other]);

         if (initialIndex_ == index) {
            initialIndex_ = other;
         } else if (initialIndex_ == other) {
            initialIndex_ = index;
         }

         break;
      }

      if (remove) {
         cameraIds_.erase(cameraIds_.begin() + index);

         if (initialIndex_ > index) {
            --initialIndex_;
         }

         if (initialIndex_ >= cameraIds_.size()) {
            initialIndex_ = 0;
         }

         break;
      }
   }

   if (ImGui::Button("Add Camera")) {
      cameraIds_.emplace_back();
   }

   ImGui::Text("Camera: %zu / %zu", cameras_.empty() ? 0 : currentIndex_ + 1, cameras_.size());
}
#endif

} // namespace App

namespace App {

GameEngine::VirtualCamera* CameraModeSwitcher::GetSelectedCamera() {
   return currentIndex_ < cameras_.size() ? cameras_[currentIndex_] : nullptr;
}

const GameEngine::VirtualCamera* CameraModeSwitcher::GetSelectedCamera() const {
   return currentIndex_ < cameras_.size() ? cameras_[currentIndex_] : nullptr;
}

} // namespace App
