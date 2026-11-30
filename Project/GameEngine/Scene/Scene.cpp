#include "GameEngine/pch.h"
#include "GameEngine/Scene/Scene.h"
#include "GameEngine/Assets/AssetManager.h"
#include "GameEngine/Assets/Texture/SceneTexturePreloader.h"
#include "GameEngine/Scene/Camera/Core/CinemachineBrain.h"
#include "GameEngine/Scene/Camera/Camera.h"

namespace GameEngine {
Scene::Scene(SceneDefinition definition, AssetManager& assets, GraphicsDevice& device, const PipelineManager& pipelines)
   : definition_(std::move(definition)), world_(assets, device, pipelines) {
}

Scene::~Scene() {
   Finalize();
}

bool Scene::PrepareAssets(const nlohmann::json& data, AssetManager& assets) {
   try {
      if (!SceneWorld::IsValidSnapshot(data)) {
         return false;
      }

      const auto resolved = assets.GetParameterAssetStore().ResolveScene(data);
      return PreloadSceneTextures(*assets.GetTextureManager(), resolved);
   } catch (const std::exception& error) {
      Logger::Error(std::string("Scene asset preparation failed: ") + error.what());
      return false;
   }
}

bool Scene::Initialize(const nlohmann::json& data) {
   auto camera = std::make_unique<Camera>();
   camera->Initialize(world_.GetGraphicsDevice());
   camera->SetFarClip(10000.0f);
   brain_ = std::make_unique<CinemachineBrain>(std::move(camera));
   world_.SetCameraBrain(brain_.get());
   initialized_ = true;
   return world_.LoadFromJson(data);
}

void Scene::Activate() {
   world_.Activate();
}

void Scene::Finalize() {
   if (!initialized_) return;
   world_.Clear();
   world_.SetCameraBrain(nullptr);
   brain_.reset();
   initialized_ = false;
}
}
