#include "GameEngine/pch.h"
#include <algorithm>
#include "GameEngine/UI/UISystem.h"
#include "GameEngine/UI/UIComponents.h"
#include "GameEngine/UI/UIScreenAssetSerializer.h"
#include "GameEngine/UI/UIAnimationComponent.h"
#include <cstdint>
#include "GameEngine/Editor/EditorSceneContext.h"

#ifdef USE_IMGUI

#include "GameEngine/Object/Component/Base/TransformComponent.h"
#include "GameEngine/Object/Component/Rendering/RenderComponent.h"
#include "GameEngine/Object/Component/Rendering/LightComponent.h"
#include "GameEngine/Object/Component/UI/UITextComponent.h"
#include "GameEngine/Effects/Particles/ParticleSystem.h"
#include "GameEngine/Framework/EngineContext.h"
#include "GameEngine/Assets/ParameterAssetStore.h"
#include "GameEngine/Object/Model/Model.h"
#include "GameEngine/Object/Skybox/Skybox.h"
#include "GameEngine/Scene/Camera/Camera.h"
#include "GameEngine/Scene/Camera/Core/CinemachineBrain.h"
#include "GameEngine/Scene/Camera/Core/VirtualCamera.h"
#include "GameEngine/Scene/SceneWorld.h"
#include "GameEngine/Object/Sprite/Sprite.h"
#include "GameEngine/Object/Text/UIText.h"
#include "GameEngine/Utility/Logger.h"
#include <cmath>
#include <string>

namespace GameEngine {

Object* EditorSceneContext::CommandOperations::ResolveObject(const std::string& id) const {
   // 履歴のIDは、この編集コンテキストが所属するワールド内だけで解決する。
   return owner_.Store().FindById(id);
}

bool EditorSceneContext::CommandOperations::Contains(const std::string& id, bool particle) const {
   if (!particle) {
      return ResolveObject(id) != nullptr;
   }

   const auto* found = owner_.FindParticleForCommand(id);
   return found && owner_.IsParticleSystemAlive(found);
}

nlohmann::json EditorSceneContext::CommandOperations::Capture(const std::string& id, bool particle) {
   if (particle) {
      auto* found = owner_.FindParticleForCommand(id);
      return found ? owner_.GetParticleSnapshot(found) : nlohmann::json{};
   }

   auto* found = ResolveObject(id);
   return found ? owner_.GetObjectSnapshot(found) : nlohmann::json{};
}

nlohmann::json EditorSceneContext::CommandOperations::Create(CreateObjectCommand::Kind kind, const Transform& pose,
   const std::string& assetId, const std::string& parentId, const nlohmann::json& snapshot) {
   if (!pose.IsFinite()) {
      return {};
   }

   using Kind = CreateObjectCommand::Kind;
   auto& store = owner_.Store();

   if (kind == Kind::Particle) {
      auto* particle =
         snapshot.is_object() ? store.RestoreParticleSystem(snapshot) : store.CreateParticleSystem(assetId, {}, &pose);

      if (!particle) {
         return {};
      }

      owner_.SelectParticleSystem(particle);
      return owner_.GetParticleSnapshot(particle);
   }

   Object* object = nullptr;

   if (snapshot.is_object()) {
      object = store.RestoreObject(snapshot);
   } else {
      switch (kind) {
         case Kind::Model:
            object = store.CreateModel(assetId, &pose);
            break;
         case Kind::Sprite:
            object = store.CreateSprite(assetId, &pose);
            break;
         case Kind::UILabel:
         case Kind::UIText:
            object = store.CreateUIText(&pose);
            break;
         case Kind::Skybox:
            object = store.CreateSkybox();
            break;
         default:
            object = store.CreateGenericObject(&pose);
            break;
      }

      if (object && kind >= Kind::UICanvas && kind <= Kind::UILabel) {
         object->AddComponent<TransformComponent>();
         auto* rect = object->AddComponent<UIRectTransformComponent>();
         auto settings = rect->DescribeSettings();
         settings.elementKey = object->GetEntityId();
         rect->Configure(settings);
         if (kind == Kind::UICanvas) {
            object->AddComponent<UICanvasComponent>();
            object->AddComponent<UIScreenComponent>();
            object->AddComponent<UIGroupComponent>();
            object->AddComponent<UIAnimationComponent>();
            object->SetObjectName("UI Screen");
         } else if (kind == Kind::UIButton) {
            object->AddComponent<UIButtonComponent>();
            object->SetObjectName("Button");
         } else if (kind == Kind::UISlider) {
            object->AddComponent<UISliderComponent>();
            object->SetObjectName("Slider");
         } else if (kind == Kind::UIToggle) {
            object->AddComponent<UIToggleComponent>();
            object->SetObjectName("Toggle");
         }
         if (kind == Kind::UIButton || kind == Kind::UISlider || kind == Kind::UIToggle) {
            object->AddComponent<UIAnimationComponent>()->ApplyButtonPreset();
         }
      }
      if (object && !parentId.empty()) {
         // 親が削除済みなら別のEntityを親にせず、生成自体を取り消す。
         if (!ResolveObject(parentId) || !object->SetParentEntityId(parentId)) {
            store.DeleteObject(store.GetId(object));
            return {};
         }
      }

      if (object && kind >= Kind::DirectionalLight) {
         auto* light = object->AddComponent<LightComponent>();

         if (!light) {
            store.DeleteObject(store.GetId(object));
            return {};
         }

         struct LightKind {
            Kind kind;
            LightComponent::Type type;
            const char* name;
         };

         constexpr LightKind kLights[] = {
            {Kind::DirectionalLight, LightComponent::Type::Directional, "Directional Light"},
            {Kind::PointLight, LightComponent::Type::Point, "Point Light"},
            {Kind::SpotLight, LightComponent::Type::Spot, "Spot Light"},
            {Kind::AreaLight, LightComponent::Type::Area, "Area Light"},
         };
         const auto entry = std::ranges::find(kLights, kind, &LightKind::kind);
         const auto& definition = entry != std::end(kLights) ? *entry : kLights[std::size(kLights) - 1];
         light->SetLightType(definition.type);
         object->SetObjectName(definition.name);
      }
   }

   if (!object) {
      return {};
   }

   owner_.SelectObject(object);
   return owner_.GetObjectSnapshot(object);
}

bool EditorSceneContext::CommandOperations::Remove(const std::string& id, bool particle, RemovedEditorEntity& removed) {
   if (!Contains(id, particle)) {
      return false;
   }

   removed = {};
   removed.snapshot = Capture(id, particle);

   if (particle) {
      auto* found = owner_.FindParticleForCommand(id);
      removed.wasPlaying = found->IsPlaying();
      owner_.SelectParticleSystem(nullptr);
      return owner_.Store().DeleteParticleSystem(id);
   }

   for (auto* child : owner_.CollectEditableObjects()) {
      if (child->GetParentEntityId() == id) {
         removed.childIds.push_back(child->GetEntityId());
      }
   }

   owner_.SelectObject(nullptr);
   return owner_.Store().DeleteObject(id);
}

bool EditorSceneContext::CommandOperations::Restore(const RemovedEditorEntity& removed, bool particle) {
   if (!removed.snapshot.is_object()) {
      return false;
   }

   if (particle) {
      auto* found = owner_.Store().RestoreParticleSystem(removed.snapshot);

      if (!found) {
         return false;
      }

      if (removed.wasPlaying) {
         found->Play();
      } else {
         found->Stop();
      }

      owner_.SelectParticleSystem(found);
      return true;
   }

   auto* object = owner_.Store().RestoreObject(removed.snapshot);

   if (!object) {
      return false;
   }

   for (const auto& childId : removed.childIds) {
      if (auto* child = ResolveObject(childId)) {
         child->SetParentEntityId(object->GetEntityId());
      }
   }

   owner_.SelectObject(object);
   return true;
}

bool EditorSceneContext::CommandOperations::ApplySnapshot(
   const std::string& id, const nlohmann::json& snapshot, bool particle) {
   if (particle) {
      auto* found = owner_.FindParticleForCommand(id);
      return found && owner_.Store().ApplyParticleSystemState(found, snapshot);
   }

   auto* found = ResolveObject(id);
   return found && owner_.Store().ApplyObjectState(found, snapshot);
}

bool EditorSceneContext::CommandOperations::SetCameraPresent(
   const nlohmann::json& snapshot, bool present, std::optional<VirtualCameraPosition>& position) {
   const auto cameraId = snapshot.find("id");

   if (cameraId == snapshot.end() || !cameraId->is_string() || cameraId->get_ref<const std::string&>().empty()) {
      owner_.SetStatus("Virtual camera snapshot has no valid ID", Logger::LogLevel::Error);
      return false;
   }

   const auto& id = cameraId->get_ref<const std::string&>();

   try {
      if (present) {
         if (!owner_.world_->RestoreVirtualCamera(snapshot, position)) {
            owner_.SetStatus("Could not restore virtual camera: " + id, Logger::LogLevel::Error);
            return false;
         }
      } else {
         const auto removed = owner_.world_->RemoveVirtualCamera(id);

         if (!removed) {
            owner_.SetStatus("Could not remove virtual camera: " + id, Logger::LogLevel::Error);
            return false;
         }

         position = removed;
      }
   } catch (const std::exception& error) {
      owner_.SetStatus("Virtual camera " + id + ": " + error.what(), Logger::LogLevel::Error);
      return false;
   }

   // カメラやその部品をキャッシュするコンポーネントが、削除前のアドレスを使わないようにする。
   owner_.referencesDirty_ = true;
   owner_.RefreshReferences();
   return true;
}

bool EditorSceneContext::CommandOperations::ContainsCamera(const std::string& id) const {
   return !id.empty() && owner_.world_->FindVirtualCamera(id) != nullptr;
}

bool EditorSceneContext::CommandOperations::ApplyCameraSnapshot(const std::string& id, const nlohmann::json& snapshot) {
   auto* camera = !id.empty() ? owner_.world_->FindVirtualCamera(id) : nullptr;

   if (!camera || !snapshot.is_object() || !snapshot.contains("id") || !snapshot.at("id").is_string() ||
       snapshot.at("id").get<std::string>() != id || !snapshot.contains("state") || !snapshot.at("state").is_object() ||
       !snapshot.contains("components") || !snapshot.at("components").is_array() ||
       !ParameterAssetStore::Validate(snapshot, snapshot)) {
      return false;
   }

   std::unordered_set<std::string> componentNames;

   for (const auto& component : snapshot.at("components")) {
      if (!component.is_object() || !component.contains("componentName") ||
          !component.at("componentName").is_string()) {
         return false;
      }

      const auto& name = component.at("componentName").get_ref<const std::string&>();

      if (name.empty() || !componentNames.insert(name).second) {
         return false;
      }
   }

   const auto before = camera->Serialize();

   try {
      // Deserializeは同名部品の実体を維持し、追加・削除された部品だけを差し替える。
      if (camera->Deserialize(snapshot)) {
         const auto& state = camera->GetState();

         if (state.transform.IsFinite() && state.fov > 0.0f && state.fov < MathConstants::kPi &&
             state.nearClip > 0.0f && state.farClip > state.nearClip) {
            // 削除・再生成されたカメラ部品を指すゲーム側の参照を、次の利用より前に更新する。
            owner_.referencesDirty_ = true;
            owner_.RefreshReferences();
            return true;
         }
      }
   } catch (const std::exception& error) {
      Logger::Warning("Camera snapshot restore failed: " + id + ": " + error.what(), Logger::LogChannel::Editor);
   }

   // 途中まで復元された設定や部品を残さず、失敗前の完全な状態へ戻して再接続する。
   try {
      if (!camera->Deserialize(before)) {
         Logger::Error("Could not recover camera after failed snapshot restore: " + id, Logger::LogChannel::Editor);
      }
   } catch (const std::exception& error) {
      Logger::Error("Camera recovery failed: " + id + ": " + error.what(), Logger::LogChannel::Editor);
   }

   owner_.referencesDirty_ = true;
   owner_.RefreshReferences();
   return false;
}

bool EditorSceneContext::CommandOperations::ApplyPose(const std::string& id, const Transform& pose, bool particle) {
   if (!pose.IsFinite()) {
      return false;
   }

   if (particle) {
      auto* found = owner_.FindParticleForCommand(id);

      // ParticleSystemの配置はObject Transformではなく放出ShapeのTransformが正本になっている。
      return found && found->ApplyEmitterPose(pose);
   }

   auto* found = ResolveObject(id);
   auto* transform = found ? found->GetComponent<TransformComponent>() : nullptr;
   return transform && transform->ApplyLocalPose(pose);
}

bool EditorSceneContext::CommandOperations::Reorder(
   const std::string& id, const std::string& parent, const std::vector<std::string>& order) {
   auto* object = ResolveObject(id);

   if (!object || (!parent.empty() && !ResolveObject(parent)) || !object->SetParentEntityId(parent)) {
      return false;
   }

   owner_.ApplyHierarchyOrder(order);
   return true;
}

nlohmann::json EditorSceneContext::CommandOperations::RestoreSnapshot(const nlohmann::json& snapshot) {
   // ParticleSystemはObject階層外で別ストアに登録されるため、種別を見て復元経路を分ける。
   if (snapshot.value("objectType", "Model") == "ParticleSystem") {
      auto* found = owner_.Store().RestoreParticleSystem(snapshot);

      if (!found) {
         return {};
      }

      owner_.SelectObject(nullptr);
      owner_.SelectParticleSystem(found);
      return owner_.GetParticleSnapshot(found);
   }

   auto* found = owner_.Store().RestoreObject(snapshot);

   if (!found) {
      return {};
   }

   owner_.SelectParticleSystem(nullptr);
   owner_.SelectObject(found);
   return owner_.GetObjectSnapshot(found);
}

bool EditorSceneContext::CommandOperations::ModifyComponent(
   const std::string& id, const std::string& typeName, bool add) {
   auto* object = ResolveObject(id);

   if (!object || typeName.empty() || object->HasComponentByTypeName(typeName) == add) {
      return false;
   }

   return add ? object->AddComponentByTypeName(typeName) != nullptr : object->RemoveComponentByTypeName(typeName);
}

bool EditorSceneContext::CommandOperations::ApplyParameterAsset(const std::string& id, const nlohmann::json& data) {
   return EngineContext::GetParameterAssetStore().Update(id, data);
}

} // namespace GameEngine
#endif
