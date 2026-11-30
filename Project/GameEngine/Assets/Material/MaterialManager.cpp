#include "GameEngine/pch.h"
#include "GameEngine/Assets/Material/MaterialManager.h"
#include <algorithm>

namespace GameEngine {
void MaterialManager::Initialize(ID3D12Device* device) {
   assert(device);
   device_ = device;
}

Material* MaterialManager::CreateMaterial(
   const std::string& name, uint32_t color, int32_t enableLighting, const Matrix4x4& uvTransform) {
   auto it = materials_.find(name);

   if (it != materials_.end()) {
      // 名前をマテリアルの共有キーとし、同一設定要求で定数バッファを重複生成しない。
      return it->second.get();
   }

   auto material = CreateInstance();
   material->Create(color, enableLighting, uvTransform);

   Material* ptr = material.get();
   materials_[name] = std::move(material);
   return ptr;
}

std::unique_ptr<Material> MaterialManager::CreateInstance() const {
   return std::make_unique<Material>(*device_);
}

Material* MaterialManager::GetMaterial(const std::string& name) const {
   auto it = materials_.find(name);
   return (it != materials_.end()) ? it->second.get() : nullptr;
}

void MaterialManager::Clear() {
   materials_.clear();
}

std::vector<std::string> MaterialManager::GetMaterialNames() const {
   std::vector<std::string> names;
   names.reserve(materials_.size());

   for (const auto& [name, material] : materials_) {
      (void)material;
      names.push_back(name);
   }

   std::sort(names.begin(), names.end());
   return names;
}
}
