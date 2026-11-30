#include "GameEngine/pch.h"
#include "GameEngine/Assets/AssetManager.h"
#include "GameEngine/Scene/SceneWorld.h"
#include "GameEngine/Editor/ParameterAssetEditor.h"
#include "GameEngine/Object/Component/Rendering/SkyboxComponent.h"
#include "GameEngine/Object/Component/Base/ComponentRegistry.h"
#include "GameEngine/Graphics/Resources/Texture.h"
#include "GameEngine/Object/Object.h"
#include <algorithm>

#ifdef USE_IMGUI
#include "imgui.h"
#include "GameEngine/Editor/EditorReferenceWidgets.h"
#include "GameEngine/Framework/EngineContext.h"
#include "GameEngine/Editor/ImGui/ImGuiHelper.h"
#endif

namespace {
// Skybox専用Objectにだけ追加可能なFactoryを静的登録し、JSON復元側が具象コンポーネントへ依存しないようにする。
const bool kRegistered = GameEngine::ComponentRegistry::GetInstance().RegisterFactory(
   GameEngine::SkyboxComponent::kTypeName,
   [](GameEngine::Object& object) -> GameEngine::IObjectComponent* {
      if (auto* world = object.GetWorld()) {
         return object.AddComponent<GameEngine::SkyboxComponent>(*world->GetAssets().GetTextureManager());
      }
      return nullptr;
   },
   GameEngine::SkyboxComponent::kDisplayName, GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Skybox));
}

namespace GameEngine {

SkyboxComponent::SkyboxComponent(TextureManager& textures) : textures_(textures) {
}

const char* SkyboxComponent::GetTypeName() const {
   return kTypeName;
}

void SkyboxComponent::SetTexture(Texture* texture) {
   // 通常の2Dテクスチャをキューブとして参照するとSRV次元が一致しないため拒否する。
   if (texture && !texture->GetMetadata().IsCubemap()) {
      texture = nullptr;
   }

   // Textureの所有権はTextureManagerに残し、Componentは描画用の非所有参照と永続化用の名前だけを同期する。
   texture_ = texture;
   textureName_ = texture ? texture->GetName() : std::string();
}

void SkyboxComponent::SetTextureName(const std::string& textureName) {
   textureName_ = textureName;

   // 名前変更後に旧Textureを返さないようキャッシュを必ず破棄する。名前を使って、次の参照時にも状態を解決できる。
   texture_ = nullptr;
   GetTexture();
}

Texture* SkyboxComponent::GetTexture() const {
   // シーン読込時に未ロードでも、描画時点で名前から遅延解決できるようにする。
   if (!texture_ && !textureName_.empty()) {
      Texture* resolvedTexture = textures_.GetTexture(textureName_);

      // 名前が2D Textureを指していてもキャッシュせず、Skybox用SRVの次元不一致を描画まで持ち込まない。
      if (resolvedTexture && resolvedTexture->GetMetadata().IsCubemap()) {
         texture_ = resolvedTexture;
      }
   }

   return texture_;
}

nlohmann::json SkyboxComponent::Serialize() const {
   // 生ポインターではなくAsset名だけを保存し、次回ロード時は現在のTextureManagerから解決し直す。
   return nlohmann::json{{"textureName", textureName_}, {"color", {color_.x, color_.y, color_.z, color_.w}}};
}

nlohmann::json SkyboxComponent::GetSharedParameters() const {
   return ExtractSharedParameters({});
}

void SkyboxComponent::Deserialize(const nlohmann::json& data) {
   ReadParameters(data, true);
}

void SkyboxComponent::ApplySharedParameters(const nlohmann::json& data) {
   ReadParameters(data, false);
}

void SkyboxComponent::ReadParameters(const nlohmann::json& data, [[maybe_unused]] bool initializeRuntime) {
   // 各設定を独立して復元し、欠落フィールドでは既定値または現在値を維持する。
   if (data.contains("textureName") && data.at("textureName").is_string()) {
      SetTextureName(data.at("textureName").get<std::string>());
   }

   if (data.contains("color") && data.at("color").is_array() && data.at("color").size() >= 4) {
      const auto& color = data.at("color");

      if (color[0].is_number() && color[1].is_number() && color[2].is_number() && color[3].is_number()) {
         color_ = Vector4(color[0].get<float>(), color[1].get<float>(), color[2].get<float>(), color[3].get<float>());
      }
   }
}

#ifdef USE_IMGUI
void SkyboxComponent::DrawInspector() {
   auto tr = [](const char* japanese, const char* english) { return ImGuiHelper::Localize({japanese, english}); };

   const std::string header = MakeObjectComponentHeaderLabel(GetTypeName());

   if (!GameEngine::DrawParameterInspectorHeader(header.c_str())) return;

   float color[4] = {color_.x, color_.y, color_.z, color_.w};

   if (ImGui::ColorEdit4(tr("カラー", "Color"), color)) {
      color_ = Vector4(color[0], color[1], color[2], color[3]);
   }

   std::string nextTextureId = textureName_;
   const auto acceptsCubemap = [](const EditorAssetEntry& entry) {
      const auto* info = EngineContext::FindTextureInfo(entry.displayName);
      return info && info->isCubemap;
   };

   if (EditorUI::AssetReference(
          tr("キューブマップ", "Cubemap"), nextTextureId, EditorAssetType::Texture, acceptsCubemap)) {
      SetTextureName(nextTextureId);
   }
}
#endif

} // namespace GameEngine
