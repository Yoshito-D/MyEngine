#include "GameEngine/pch.h"
#include "GameEngine/UI/UISystem.h"
#include "GameEngine/Scene/SceneWorld.h"

#include "GameEngine/Effects/Particles/ParticleSystem.h"
#include "GameEngine/Effects/Particles/ParticleSubEmitterRuntime.h"
#include "GameEngine/Framework/EngineContext.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Object/Component/Base/ComponentRegistry.h"
#include "GameEngine/Utility/Logger.h"
#include "GameEngine/Scene/Camera/Core/CinemachineBrain.h"
#include "GameEngine/Scene/Camera/Core/VirtualCamera.h"
#include <algorithm>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace GameEngine {

namespace {
bool HasOptionalJsonType(const nlohmann::json& data, const char* key, nlohmann::json::value_t type) {
   const auto it = data.find(key);
   return it == data.end() || it->type() == type;
}

bool IsValidComponentState(const nlohmann::json& data, const char* typeKey) {
   return data.is_object() && HasOptionalJsonType(data, typeKey, nlohmann::json::value_t::string) &&
          HasOptionalJsonType(data, "enabled", nlohmann::json::value_t::boolean) &&
          HasOptionalJsonType(data, "data", nlohmann::json::value_t::object) &&
          HasOptionalJsonType(data, "parameterAssetId", nlohmann::json::value_t::string);
}

bool IsValidObjectState(const nlohmann::json& data) {
   if (!data.is_object()) {
      return false;
   }

   for (const auto* key : {"id", "parentId", "objectType", "assetId", "name"}) {
      if (!HasOptionalJsonType(data, key, nlohmann::json::value_t::string)) {
         return false;
      }
   }

   for (const auto* key : {"data", "sprite"}) {
      if (!HasOptionalJsonType(data, key, nlohmann::json::value_t::object)) {
         return false;
      }
   }

   if (!HasOptionalJsonType(data, "components", nlohmann::json::value_t::array)) {
      return false;
   }

   if (data.contains("components")) {
      for (const auto& component : data.at("components")) {
         if (!IsValidComponentState(component, "typeName")) {
            return false;
         }
      }
   }

   return true;
}
} // namespace

SceneWorld::SceneWorld(AssetManager& assets, GraphicsDevice& device, const PipelineManager& pipelines)
   : assets_(assets), device_(device), pipelines_(pipelines), uiSystem_(std::make_unique<UISystem>(*this)), objectStore_(*this),
     particleSubEmitterRuntime_(std::make_unique<ParticleSubEmitterRuntime>(*this)) {
}

SceneWorld::~SceneWorld() {
   Clear();
}

CinemachineBrain* SceneWorld::GetCameraBrain() const {
   return cameraBrain_;
}

bool SceneWorld::IsValidSnapshot(const nlohmann::json& data) {
   if (!data.is_object() || !data.contains("version") || !data.at("version").is_number_integer() ||
       data.at("version") != kFormatVersion || !data.contains("objects") || !data.at("objects").is_array() ||
       !data.contains("cameras") || !data.at("cameras").is_object() ||
       !HasOptionalJsonType(data, "renderSettings", nlohmann::json::value_t::object) ||
       !HasOptionalJsonType(data, "hierarchyOrder", nlohmann::json::value_t::array)) {
      return false;
   }

   std::unordered_set<std::string> ids;

   for (const auto& object : data.at("objects")) {
      if (!IsValidObjectState(object) || !object.contains("id") || !object.contains("objectType") ||
          object.at("id").get<std::string>().empty() || !ids.insert(object.at("id").get<std::string>()).second) {
         return false;
      }
   }

   // 親として参照できるのは同じスナップショット内のObjectだけで、単体のParticleSystemは含めない。
   std::unordered_map<std::string_view, std::string_view> parents;

   for (const auto& object : data.at("objects")) {
      const auto kind = object.at("objectType").get<std::string>();
      if (kind == "ParticleSystem") {
         if ((object.contains("components") && !object.at("components").empty()) ||
             (object.contains("parentId") && !object.at("parentId").get_ref<const std::string&>().empty())) {
            return false;
         }
         continue;
      }
      const std::string_view parent = object.contains("parentId")
                                        ? std::string_view(object.at("parentId").get_ref<const std::string&>())
                                        : std::string_view{};
      parents.emplace(object.at("id").get_ref<const std::string&>(), parent);
      const auto type = SceneObjectStore::FindObjectType(kind);

      if (!type || !object.contains("components")) {
         return false;
      }
      std::unordered_set<std::string> componentTypes;
      for (const auto& component : object.at("components")) {
         const auto name = component.value("typeName", std::string{});
         if (!componentTypes.insert(name).second || !ComponentRegistry::GetInstance().Supports(name, *type)) {
            return false;
         }
      }
   }

   // 各祖先を検査済みとして記録し、階層の深さによらず同じ経路を繰り返し調べない。
   std::unordered_set<std::string_view> checked;
   std::unordered_set<std::string_view> visiting;

   for (const auto& [id, parent] : parents) {
      std::string_view current = id;

      while (!current.empty() && !checked.contains(current)) {
         const auto link = parents.find(current);

         if (link == parents.end() || !visiting.insert(current).second) {
            Logger::Error("Invalid parent hierarchy for scene object: " + std::string(id) +
                          ", missing or cyclic reference: " + std::string(current));
            return false;
         }

         current = link->second;
      }

      checked.merge(visiting);
   }

   const auto& cameras = data.at("cameras");

   if (!cameras.contains("virtualCameras") || !cameras.at("virtualCameras").is_array() ||
       !HasOptionalJsonType(cameras, "brain", nlohmann::json::value_t::object)) {
      return false;
   }

   ids.clear();

   for (const auto& camera : cameras.at("virtualCameras")) {
      if (!camera.is_object() || !camera.contains("id") || !camera.at("id").is_string() ||
          camera.at("id").get<std::string>().empty() || !ids.insert(camera.at("id").get<std::string>()).second ||
          !HasOptionalJsonType(camera, "name", nlohmann::json::value_t::string) ||
          !HasOptionalJsonType(camera, "followTargetId", nlohmann::json::value_t::string) ||
          !HasOptionalJsonType(camera, "lookAtTargetId", nlohmann::json::value_t::string) ||
          !HasOptionalJsonType(camera, "state", nlohmann::json::value_t::object) ||
          !HasOptionalJsonType(camera, "active", nlohmann::json::value_t::boolean) || !camera.contains("components") ||
          !camera.at("components").is_array() ||
          (camera.contains("priority") && !camera.at("priority").is_number_integer())) {
         return false;
      }

      std::unordered_set<std::string> componentTypes;
      const auto registered = VirtualCamera::GetRegisteredComponentNames();
      for (const auto& component : camera.at("components")) {
         if (!IsValidComponentState(component, "componentName")) {
            return false;
         }
         const auto name = component.value("componentName", std::string{});
         if (!componentTypes.insert(name).second ||
             std::find(registered.begin(), registered.end(), name) == registered.end()) {
            return false;
         }
      }
   }

   if (data.contains("hierarchyOrder")) {
      for (const auto& id : data.at("hierarchyOrder")) {
         if (!id.is_string()) {
            return false;
         }
      }
   }

   return true;
}

nlohmann::json SceneWorld::SerializeToJson() const {
   nlohmann::json cameras = nlohmann::json::array();

   for (const auto& camera : virtualCameras_) {
      cameras.push_back(camera->Serialize());
   }

   auto* brain = GetCameraBrain();
   return {{"version", kFormatVersion}, {"objects", objectStore_.SerializeAll()},
      {"cameras", {{"brain", {{"defaultBlendTime", brain ? brain->GetDefaultBlendTime() : 0.0f}}},
                     {"virtualCameras", std::move(cameras)}}},
      {"hierarchyOrder", uiSystem_->GetHierarchyOrder()},
      {"renderSettings", EngineContext::SerializePostProcessSceneState()}};
}

bool SceneWorld::LoadFromJson(const nlohmann::json& sceneData) {
   if (!IsValidSnapshot(sceneData)) {
      Logger::Error("SceneWorld load failed: invalid snapshot format or duplicate id");
      return false;
   }
   try {
      if (ApplySnapshot(sceneData)) {
         return true;
      }
   } catch (const std::exception& error) {
      Logger::Error("SceneWorld load failed: " + std::string(error.what()));
   }
   // 構築に失敗した候補の資源だけを解放する。
   Clear();
   return false;
}

bool SceneWorld::ApplySnapshot(const nlohmann::json& sceneData) {
   // JSONから除かれたIDも含め、全Entityを同じStoreから置き換える。
   Clear();

   const auto& objects = sceneData.at("objects");

   for (const auto& data : objects) {
      bool restored = false;

      if (data.at("objectType") == "ParticleSystem") {
         restored = objectStore_.RestoreParticleSystem(data) != nullptr;
      } else if (data.contains("parentId") && !data.at("parentId").get_ref<const std::string&>().empty()) {
         auto detached = data;
         detached.erase("parentId");
         restored = objectStore_.RestoreObject(detached) != nullptr;
      } else {
         restored = objectStore_.RestoreObject(data) != nullptr;
      }

      if (!restored) {
         Logger::Error("SceneWorld could not restore object: " + data.at("id").get<std::string>());
         return false;
      }
   }

   // 親がJSON内で後に現れても、同じワールドに全IDを登録してから親子を接続する。
   for (const auto& data : objects) {
      const auto parent = data.find("parentId");

      if (parent == data.end() || parent->get_ref<const std::string&>().empty()) {
         continue;
      }

      const auto& id = data.at("id").get_ref<const std::string&>();
      auto* object = FindObjectById(id);

      if (!object || !object->SetParentEntityId(parent->get_ref<const std::string&>())) {
         Logger::Error("SceneWorld could not restore parent for object: " + id);
         return false;
      }
   }

   uiSystem_->SetHierarchyOrder(sceneData.value("hierarchyOrder", std::vector<std::string>{}));
   RestoreCameras(sceneData);
   ResolveReferences(objectStore_.GetObjects(), false);
   return true;
}

void SceneWorld::Activate() {
   active_ = true;
   ResolveReferences(objectStore_.GetObjects());
   uiSystem_->InitializeScreens();
}

void SceneWorld::SynchronizeParameters() {
   for (auto* object : objectStore_.GetObjects()) {
      object->SynchronizeParameters();
   }
   for (const auto& camera : virtualCameras_) {
      for (const auto* component : camera->GetComponents()) {
         const_cast<ICinemachineComponent*>(component)->SynchronizeParameters();
      }
   }
}

void SceneWorld::Clear() {
   active_ = false;
   uiSystem_->ResetForScene();
   particleSubEmitterRuntime_->Clear();
   if (auto* brain = GetCameraBrain()) {
      for (const auto& camera : virtualCameras_) {
         brain->UnregisterVirtualCamera(camera.get());
      }

      brain->SetCameraMotionPaused(false);
   }

   virtualCamerasById_.clear();
   virtualCameras_.clear();
   objectStore_.Clear();
   objectStore_.FlushDeferredDeletes();
   particleSubEmitterRuntime_->FinishFrame();
}

void SceneWorld::RegisterParticle(ParticleSystem& particle) {
   particles_.push_back(&particle);
}

void SceneWorld::UnregisterParticle(ParticleSystem& particle) {
   std::erase(particles_, &particle);
}

void SceneWorld::PrepareDraw(const SceneDrawContext& context) {
   for (auto* object : objectStore_.GetObjects()) {
      if (objectStore_.Contains(object)) {
         object->PrepareDraw(context);
      }
   }
}

void SceneWorld::Update(float deltaTime, float uiDeltaTime) {
   const auto objects = objectStore_.GetObjects();
   const bool gameplay = !uiSystem_->PausesGameplay();
   if (gameplay) {
      for (auto index = static_cast<int>(ObjectUpdatePhase::Preparation);
           index < static_cast<int>(ObjectUpdatePhase::Count); ++index) {
         const auto phase = static_cast<ObjectUpdatePhase>(index);
         for (auto* object : objects) {
            if (objectStore_.Contains(object)) {
               object->UpdateComponents(deltaTime, ObjectUpdateDomain::Gameplay, phase);
            }
         }
      }
   }
   for (auto* object : objects) {
      if (objectStore_.Contains(object) && uiSystem_->IsUpdateVisible(*object)) {
         object->UpdateComponents(uiDeltaTime, ObjectUpdateDomain::UI, std::nullopt);
      }
   }
   if (!gameplay) return;
   // 更新中の子生成は予約に留め、走査後にだけ登録する。
   for (auto* particle : particles_) {
      particle->Update(deltaTime);
   }


   particleSubEmitterRuntime_->ProcessPending();
   if (cameraBrain_) {
      cameraBrain_->Update(deltaTime);
   }
}

void SceneWorld::FinishFrame() {
   objectStore_.FlushDeferredDeletes();
   particleSubEmitterRuntime_->FinishFrame();
}

Object* SceneWorld::FindObjectById(const std::string& objectId) {
   return objectStore_.FindById(objectId);
}

const Object* SceneWorld::FindObjectById(const std::string& objectId) const {
   return objectStore_.FindById(objectId);
}

ParticleSystem* SceneWorld::FindParticleSystemById(const std::string& objectId) {
   return objectStore_.FindParticleById(objectId);
}

const ParticleSystem* SceneWorld::FindParticleSystemById(const std::string& objectId) const {
   return objectStore_.FindParticleById(objectId);
}

VirtualCamera* SceneWorld::RestoreVirtualCamera(
   const nlohmann::json& snapshot, std::optional<VirtualCameraPosition> position) {
   auto* brain = GetCameraBrain();
   const std::string id = snapshot.value("id", "");

   if (!brain || id.empty() || virtualCamerasById_.contains(id)) {
      Logger::Error("Cannot register virtual camera: " + id);
      return nullptr;
   }

   auto camera = std::make_unique<VirtualCamera>();
   camera->SetWorld(this);
   camera->Initialize();

   if (!camera->Deserialize(snapshot)) {
      Logger::Error("Cannot restore virtual camera components: " + id);
      return nullptr;
   }

   const size_t sceneIndex = position ? position->sceneIndex : virtualCameras_.size();
   const size_t brainIndex = position ? position->brainIndex : brain->GetVirtualCameraCount();

   if (sceneIndex > virtualCameras_.size() || brainIndex > brain->GetVirtualCameraCount()) {
      Logger::Error("Invalid virtual camera registration position: " + id);
      return nullptr;
   }

   // 所有権を移すまではローカルのカメラが生存する。途中の確保失敗では非所有参照も取り消す。
   auto* result = camera.get();
   const auto entry = virtualCamerasById_.emplace(id, result).first;

   try {
      brain->RegisterVirtualCamera(result, brainIndex);
      virtualCameras_.insert(virtualCameras_.begin() + sceneIndex, std::move(camera));
   } catch (...) {
      brain->UnregisterVirtualCamera(result);
      virtualCamerasById_.erase(entry);
      throw;
   }

   return result;
}

std::optional<VirtualCameraPosition> SceneWorld::RemoveVirtualCamera(const std::string& id) {
   auto* camera = FindVirtualCamera(id);
   auto* brain = GetCameraBrain();

   if (!camera || !brain) {
      return {};
   }

   const auto owned = std::find_if(
      virtualCameras_.begin(), virtualCameras_.end(), [camera](const auto& entry) { return entry.get() == camera; });
   const auto registered = brain->GetVirtualCameras();
   const auto entry = std::find(registered.begin(), registered.end(), camera);

   if (owned == virtualCameras_.end() || entry == registered.end()) {
      return {};
   }

   const VirtualCameraPosition position{
      static_cast<size_t>(owned - virtualCameras_.begin()), static_cast<size_t>(entry - registered.begin())};
   brain->UnregisterVirtualCamera(camera);
   virtualCamerasById_.erase(id);
   virtualCameras_.erase(owned);
   return position;
}

void SceneWorld::RestoreCameras(const nlohmann::json& sceneData) {
   if (!sceneData.contains("cameras") || !sceneData.at("cameras").is_object()) return;

   // カメラの登録先がない場合も失敗として通知し、不完全なシーンを成功扱いにしない。
   auto* brain = GetCameraBrain();

   if (!brain) {
      throw std::runtime_error("Scene requires an output camera brain");
   }

   const auto& camerasData = sceneData.at("cameras");

   if (camerasData.contains("brain") && camerasData.at("brain").is_object()) {
      const auto& brainData = camerasData.at("brain");

      if (brainData.contains("defaultBlendTime") && brainData.at("defaultBlendTime").is_number()) {
         brain->SetDefaultBlendTime(brainData.at("defaultBlendTime").get<float>());
      }
   }

   if (!camerasData.contains("virtualCameras") || !camerasData.at("virtualCameras").is_array()) return;

   for (const auto& cameraData : camerasData.at("virtualCameras")) {
      if (!cameraData.is_object()) {
         continue;
      }

      if (!RestoreVirtualCamera(cameraData)) {
         Logger::Fail("Virtual camera restoration failed: " + cameraData.value("id", ""));
      }
   }
}

VirtualCamera* SceneWorld::FindVirtualCamera(const std::string& cameraId) {
   auto it = virtualCamerasById_.find(cameraId);
   return it == virtualCamerasById_.end() ? nullptr : it->second;
}

const VirtualCamera* SceneWorld::FindVirtualCamera(const std::string& cameraId) const {
   auto it = virtualCamerasById_.find(cameraId);
   return it == virtualCamerasById_.end() ? nullptr : it->second;
}

std::string SceneWorld::GetObjectId(const Object* object) const {
   return objectStore_.GetId(object);
}

void SceneWorld::ResolveReferences(const std::vector<Object*>& objects, bool initializeRuntime) {
   // 参照先をすべて生成してから解決し、JSON内の順序への依存をなくす。
   for (Object* object : objects) {
      if (objectStore_.Contains(object)) {
         object->ResolveComponentReferences(*this, initializeRuntime);
      }
   }
}

} // namespace GameEngine
