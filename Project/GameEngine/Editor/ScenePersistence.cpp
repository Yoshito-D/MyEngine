#include "GameEngine/pch.h"
#ifdef USE_IMGUI
#include "GameEngine/Editor/ScenePersistence.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Object/Component/Base/TransformComponent.h"
#include "GameEngine/Scene/SceneWorld.h"
#include "GameEngine/Utility/JsonFile.h"
#include <fstream>

namespace GameEngine {
namespace {
constexpr std::int32_t kSceneJsonIndentSize = 3;

void PatchComponent(nlohmann::json& scene, const Object& object, const IObjectComponent& component) {
   for (auto& entry : scene.at("objects")) {
      if (entry.at("id") != object.GetEntityId()) {
         continue;
      }

      for (auto& saved : entry.at("components")) {
         if (saved.at("typeName") != component.GetTypeName()) {
            continue;
         }

         saved["enabled"] = component.IsEnabled();
         saved["data"] = component.GetSceneParameters();

         if (saved.at("typeName") == TransformComponent::kTypeName) {
            // Object直下の親IDは復元時にTransformの値より後から適用されるため、両方を同期する。
            entry["parentId"] = object.GetParentEntityId();
         }

         return;
      }
   }

   throw std::runtime_error("Missing component in scene: " + object.GetEntityId() + "/" + component.GetTypeName());
}
} // namespace

void SaveSceneDocument(const std::filesystem::path& path, const nlohmann::json& data) {
   if (!SaveJsonFileAtomically(path, data, kSceneJsonIndentSize)) {
      throw std::runtime_error("Could not write scene: " + path.generic_string());
   }
}

void SaveSceneComponent(const std::filesystem::path& path, nlohmann::json& snapshot, const Object& object,
   const std::string& componentType) {
   const auto* component = object.GetComponentByTypeName(componentType);

   if (!component) {
      throw std::runtime_error("Missing component: " + object.GetEntityId() + "/" + componentType);
   }

   // 停止時の復元元はコピー上で先に試し、Serialize/Patch失敗時に現在のSnapshotを汚さない。
   auto candidate = snapshot;
   PatchComponent(candidate, object, *component);

   // ディスクはPlay開始後に外部編集された可能性があるため、開始時Snapshotを丸ごと保存せず、
   // 最新ファイルへ対象Componentだけをパッチする。
   std::ifstream input(path);

   if (!input) {
      throw std::runtime_error("Cannot read scene: " + path.generic_string());
   }

   auto disk = nlohmann::json::parse(input);
   input.close();
   PatchComponent(disk, object, *component);
   // 再生中だけの親や外部編集で生じた循環を、ディスクと停止時の復元元の両方で拒否する。
   if (!SceneWorld::IsValidSnapshot(candidate) || !SceneWorld::IsValidSnapshot(disk)) {
      throw std::runtime_error("Invalid scene after patching " + path.generic_string() + ", object=" +
                               object.GetEntityId() + ", parent=" + object.GetParentEntityId());
   }

   SaveSceneDocument(path, disk);
   // ディスク保存が成功してから停止時の復元元を更新し、両者の不整合を避ける。
   snapshot = std::move(candidate);
}
} // namespace GameEngine
#endif
