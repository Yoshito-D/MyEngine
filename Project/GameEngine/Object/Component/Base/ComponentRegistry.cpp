#include "GameEngine/pch.h"
#include "GameEngine/Object/Component/Base/ComponentRegistry.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Assets/AssetManager.h"
#include "GameEngine/Scene/SceneWorld.h"
#include "GameEngine/UI/UIComponents.h"
#include "GameEngine/Object/Component/Animation/AnimationComponent.h"
#include "GameEngine/Object/Component/Audio/AudioSourceComponent.h"
#include "GameEngine/Object/Component/Audio/BgmComponent.h"
#include "GameEngine/Object/Component/Base/ObjectNameComponent.h"
#include "GameEngine/Object/Component/Base/TransformComponent.h"
#include "GameEngine/Object/Component/Collision/TriggerVolumeComponent.h"
#include "GameEngine/Object/Component/Effects/ParticleEmitterComponent.h"
#include "GameEngine/Object/Component/Effects/TrailComponent.h"
#include "GameEngine/Object/Component/Rendering/LightComponent.h"
#include "GameEngine/Object/Component/Rendering/MaterialComponent.h"
#include "GameEngine/Object/Component/Rendering/MeshComponent.h"
#include "GameEngine/Object/Component/Rendering/RenderComponent.h"
#include "GameEngine/Object/Component/Rendering/SkyboxComponent.h"
#include "GameEngine/Object/Component/UI/TypewriterComponent.h"
#include "GameEngine/Object/Component/UI/UIFadeComponent.h"
#include "GameEngine/Object/Component/UI/UIModelComponent.h"
#include "GameEngine/Object/Component/UI/UITextComponent.h"
#include "GameEngine/Object/Component/UI/UITransformTweenComponent.h"
#include "GameEngine/UI/UIAnimationComponent.h"

#ifdef USE_IMGUI
#include "GameEngine/Editor/ImGui/ImGuiHelper.h"
#endif

namespace GameEngine {
bool ComponentRegistry::RegisterFactory(const std::string& typeName, Factory factory, ComponentDisplayName displayName,
   ObjectTypeMask supportedObjectTypes) {
   if (typeName.empty() || !factory || supportedObjectTypes == 0) {
      registrationErrors_.push_back("Invalid component registration: " + typeName);
      return false;
   }

   if (!registrations_.try_emplace(typeName, Registration{std::move(factory), supportedObjectTypes}).second) {
      registrationErrors_.push_back("Duplicate component type: " + typeName);
      return false;
   }
#ifdef USE_IMGUI
   if ((displayName.japanese && displayName.japanese[0] != '\0') ||
       (displayName.english && displayName.english[0] != '\0')) {
      displayNames_[typeName] = displayName;
   }
#endif
   return true;
}

void ComponentRegistry::ValidateRegistrations() const {
   if (registrationErrors_.empty()) return;

   std::string message = "Component registration failed";

   for (const auto& error : registrationErrors_) {
      message += "\n" + error;
   }

   Logger::Fail(message);
}

IObjectComponent* ComponentRegistry::CreateComponent(Object& owner, const std::string& typeName) const {
   auto it = registrations_.find(typeName);

   if (it == registrations_.end()) {
      return nullptr;
   }

   if ((it->second.supportedObjectTypes & ToObjectTypeMask(owner.GetObjectType())) == 0) {
      // コンポーネントが前提とする描画・UI機能を持たないObject型への追加を拒否する。
      return nullptr;
   }

   return it->second.factory(owner);
}

bool ComponentRegistry::Supports(const std::string& typeName, ObjectType type) const {
   const auto it = registrations_.find(typeName);
   return it != registrations_.end() && (it->second.supportedObjectTypes & ToObjectTypeMask(type)) != 0;
}

bool ComponentRegistry::HasFactory(const std::string& typeName) const {
   return registrations_.contains(typeName);
}

std::vector<std::string> ComponentRegistry::GetRegisteredTypeNames() const {
   std::vector<std::string> names;
   names.reserve(registrations_.size());

   for (const auto& [typeName, registration] : registrations_) {
      (void)registration;
      names.push_back(typeName);
   }

   std::sort(names.begin(), names.end());
   return names;
}

std::vector<std::string> ComponentRegistry::GetRegisteredTypeNames(const Object& owner) const {
   std::vector<std::string> names;
   names.reserve(registrations_.size());
   const ObjectTypeMask ownerType = ToObjectTypeMask(owner.GetObjectType());

   for (const auto& [typeName, registration] : registrations_) {
      if ((registration.supportedObjectTypes & ownerType) != 0) {
         names.push_back(typeName);
      }
   }

   std::sort(names.begin(), names.end());
   return names;
}

#ifdef USE_IMGUI
std::string ComponentRegistry::GetDisplayName(const std::string& typeName) const {
   const auto it = displayNames_.find(typeName);

   if (it == displayNames_.end()) {
      return typeName;
   }

   return ImGuiHelper::Localize({it->second.japanese, it->second.english});
}
#endif
}

namespace GameEngine {

ComponentRegistry ComponentRegistry::registry_;

void ComponentRegistry::Initialize(void (*registerComponents)(ComponentRegistry&)) {
   ComponentRegistry candidate;
   candidate.RegisterEngineComponents();

   if (registerComponents) {
      registerComponents(candidate);
   }

   candidate.ValidateRegistrations();
   registry_ = std::move(candidate);
}

const ComponentRegistry& ComponentRegistry::GetInstance() {
   return registry_;
}

void ComponentRegistry::RegisterEngineComponents() {
   Register<AnimationComponent>(ToObjectTypeMask(ObjectType::Model));
   Register<AudioSourceComponent>(ObjectType::Generic | ObjectType::Model | ObjectType::Sprite | ObjectType::UIText);
   Register<BgmComponent>(ObjectType::Generic | ObjectType::Model | ObjectType::Sprite | ObjectType::UIText);
   Register<ObjectNameComponent>();
   Register<TransformComponent>(ObjectType::Generic | ObjectType::Model | ObjectType::Sprite | ObjectType::UIText);
   Register<TriggerVolumeComponent>(ObjectType::Generic | ObjectType::Model | ObjectType::Sprite);
   Register<ParticleEmitterComponent>(ToObjectTypeMask(ObjectType::Model));
   Register<TrailComponent>(ObjectType::Model | ObjectType::Generic);
   RegisterFactory(
      LightComponent::kTypeName,
      [](Object& object) -> IObjectComponent* {
         // ライトの位置と向きはEntityのWorld Transformから同期するため、
         // Inspector追加時にも必ずTransformComponentを先に用意する。
         if (!object.HasComponent<TransformComponent>()) {
            object.AddComponent<TransformComponent>();
         }

         return object.AddComponent<LightComponent>();
      },
      LightComponent::kDisplayName, ObjectType::Generic | ObjectType::Model);
   RegisterFactory(
      MaterialComponent::kTypeName,
      [](Object& o) -> IObjectComponent* {
         if (auto* world = o.GetWorld()) {
            return o.AddComponent<MaterialComponent>(world->GetAssets(), world->GetPipelines());
         }
         return nullptr;
      },
      MaterialComponent::kDisplayName, ObjectType::Model | ObjectType::Sprite);
   Register<MeshComponent>(ObjectType::Model | ObjectType::Sprite);
   Register<RenderComponent>(ObjectType::Model | ObjectType::Sprite | ObjectType::UIText);
   RegisterFactory(
      SkyboxComponent::kTypeName,
      [](Object& object) -> IObjectComponent* {
         if (auto* world = object.GetWorld()) {
            return object.AddComponent<SkyboxComponent>(*world->GetAssets().GetTextureManager());
         }
         return nullptr;
      },
      SkyboxComponent::kDisplayName, ToObjectTypeMask(ObjectType::Skybox));
   Register<TypewriterComponent>(ToObjectTypeMask(ObjectType::UIText));
   Register<UIFadeComponent>(ToObjectTypeMask(ObjectType::UIText));
   Register<UIModelComponent>(ToObjectTypeMask(ObjectType::Model));
   Register<UITextComponent>(ToObjectTypeMask(ObjectType::UIText));
   Register<UITransformTweenComponent>(ObjectType::Generic | ObjectType::Sprite | ObjectType::UIText);
   Register<UIAnimationComponent>(ObjectType::Generic | ObjectType::Sprite | ObjectType::UIText);
   constexpr auto uiTypes = ObjectType::Generic | ObjectType::Sprite | ObjectType::UIText;
   Register<UICanvasComponent>(uiTypes);
   Register<UIRectTransformComponent>(uiTypes);
   Register<UIGroupComponent>(uiTypes);
   Register<UILayoutGroupComponent>(uiTypes);
   Register<UIScreenComponent>(uiTypes);
   Register<UIButtonComponent>(uiTypes);
   Register<UISliderComponent>(uiTypes);
   Register<UIToggleComponent>(uiTypes);
}

} // namespace GameEngine
