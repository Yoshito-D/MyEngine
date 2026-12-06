#include "GameEngine/pch.h"
#include "GameEngine/Scene/SceneWorld.h"
#include "GameEngine/Graphics/Renderer/Renderer.h"
#include "GameEngine/Assets/AssetManager.h"
#include "GameEngine/Assets/Texture/TextureManager.h"
#include "GameEngine/Object/Component/Base/TransformComponent.h"
#include "GameEngine/Object/Component/Rendering/MaterialComponent.h"
#include "GameEngine/Object/Component/Rendering/RenderComponent.h"
#include "GameEngine/Object/Component/Effects/TrailComponent.h"
#include "GameEngine/Object/Component/UI/UITextComponent.h"
#include "GameEngine/Object/Component/UI/UIModelComponent.h"
#include "GameEngine/Object/Skybox/Skybox.h"
#include "GameEngine/Object/Text/UIText.h"
#include "GameEngine/UI/UISystem.h"
#include <algorithm>
#include <span>

namespace GameEngine {
namespace {
Texture* ResolvePrimaryTexture(TextureManager& textures,
   const MaterialComponent* material, const std::string& objectName) {
   // テクスチャが未指定のマテリアルは白を掛け、設定された色をそのまま描く。
   const bool hasTexture = material && !material->GetTextureNames().empty() && !material->GetTextureNames()[0].empty();
   const std::string name = hasTexture ? material->GetTextureNames()[0] : "white1x1";
   auto* texture = textures.GetTexture(name);

   if (!texture || texture->GetMetadata().IsCubemap()) {
      Logger::Fail("Expected a 2D texture: " + name + " (object=" + objectName + ")");
   }

   return texture;
}

void SubmitModels(Renderer& renderer, std::span<Object* const> objects, TextureManager& textures) {
   for (auto* object : objects) {
      auto* model = dynamic_cast<Model*>(object);

      if (!model) {
         continue;
      }

      auto* renderComponent = model->GetComponent<RenderComponent>();

      if (!renderComponent) {
         continue;
      }

      if (!renderComponent->IsEnabled() || !renderComponent->DescribeSettings().autoRender ||
          !renderComponent->DescribeSettings().visible) {
         continue;
      }

      auto* materialComp = model->GetComponent<MaterialComponent>();

      Texture* texture = ResolvePrimaryTexture(textures, materialComp, model->GetObjectName());

      if (materialComp && !materialComp->GetEnvironmentTextureName().empty()) {
         const auto& textureName = materialComp->GetEnvironmentTextureName();
         auto* envTex = textures.GetTexture(textureName);

         if (!envTex || !envTex->GetMetadata().IsCubemap()) {
            Logger::Fail("Expected an environment cubemap: " + textureName);
         }

         renderer.SetEnvironmentTexture(envTex);
      } else {
         renderer.SetEnvironmentTexture(nullptr);
      }

      auto* uiModelComponent = model->GetComponent<UIModelComponent>();

      if (uiModelComponent && uiModelComponent->IsEnabled()) {
         renderer.DrawUIModel(*model, *texture, *uiModelComponent, renderComponent->DescribeSettings().applyPostProcess);
      } else {
         renderer.Draw(model, texture, std::nullopt, renderComponent->DescribeSettings().applyPostProcess);
      }
   }
}

void SubmitSprites(Renderer& renderer, std::span<Object* const> objects, const UISystem& ui, TextureManager& textures) {
   for (auto* object : objects) {
      auto* sprite = dynamic_cast<Sprite*>(object);

      if (!sprite || ui.IsManaged(*sprite)) {
         continue;
      }

      auto* renderComponent = sprite->GetComponent<RenderComponent>();

      if (!renderComponent) {
         continue;
      }

      if (!renderComponent->IsEnabled() || !renderComponent->DescribeSettings().autoRender ||
          !renderComponent->DescribeSettings().visible) {
         continue;
      }

      auto* materialComp = sprite->GetComponent<MaterialComponent>();

      Texture* texture = ResolvePrimaryTexture(textures, materialComp, sprite->GetObjectName());

      if (renderComponent->DescribeSettings().renderSpace == RenderComponent::RenderSpace::Screen) {
         const uint32_t screenWidth = Window::kUiReferenceWidth;
         const uint32_t screenHeight = Window::kUiReferenceHeight;
         renderer.DrawUI(sprite, texture, sprite->GetScreenAnchorPoint(), std::nullopt,
            renderComponent->DescribeSettings().applyPostProcess, screenWidth, screenHeight);
      } else {
         renderer.Draw(sprite, texture, std::nullopt, renderComponent->DescribeSettings().applyPostProcess);
      }
   }
}

void SubmitTexts(Renderer& renderer, std::span<Object* const> objects, const UISystem& ui, FontManager& fonts) {
   // 同じsortingOrder内ではワールドの並びを保ち、文字の重なりを安定させる。
   std::vector<UIText*> texts;

   for (auto* object : objects) {
      if (auto* text = dynamic_cast<UIText*>(object); text && !ui.IsManaged(*text)) {
         texts.push_back(text);
      }
   }

   std::stable_sort(texts.begin(), texts.end(), [](const UIText* lhs, const UIText* rhs) {
      const auto* leftText = lhs ? lhs->GetComponent<UITextComponent>() : nullptr;
      const auto* rightText = rhs ? rhs->GetComponent<UITextComponent>() : nullptr;
      const int32_t leftOrder = leftText ? leftText->GetStyle().sortingOrder : 0;
      const int32_t rightOrder = rightText ? rightText->GetStyle().sortingOrder : 0;
      return leftOrder < rightOrder;
   });

   for (UIText* text : texts) {
      const auto* renderComponent = text->GetComponent<RenderComponent>();
      auto* textComponent = text->GetComponent<UITextComponent>();
      const auto* transformComponent = text->GetComponent<TransformComponent>();

      if (!textComponent || !textComponent->IsEnabled() || !transformComponent ||
          (renderComponent && (!renderComponent->IsEnabled() || !renderComponent->DescribeSettings().visible ||
                                !renderComponent->DescribeSettings().autoRender))) {
         continue;
      }

      renderer.DrawSceneText(*textComponent, transformComponent->GetLocalPose(), fonts);
   }
}
} // namespace

void SceneWorld::SubmitDraw(Renderer& renderer, bool editing) {
   // 描画中のワールドだけを対象にし、読み込み中やプレビュー中のワールドを混ぜない。
   const auto objects = GetObjectStore().GetObjects();
   const auto& ui = GetUI();

   if (auto* textures = assets_.GetTextureManager()) {
      SubmitModels(renderer, objects, *textures);
      SubmitSprites(renderer, objects, ui, *textures);
   }

   if (auto* fonts = assets_.GetFontManager()) {
      SubmitTexts(renderer, objects, ui, *fonts);
   }

   for (auto* object : objects) {
      if (auto* skybox = dynamic_cast<Skybox*>(object)) {
         renderer.DrawSkybox(skybox);
      }
   }

   for (auto* particle : GetParticles()) {
      renderer.Draw(particle);
   }

   for (auto* object : objects) {
      if (auto* trail = object->GetComponent<TrailComponent>()) {
         renderer.DrawTrail(*trail);
      }
   }

   for (const auto& item : ui.BuildLayout(renderer.GetUIViewportSize(), editing)) {
      if (item.visible) {
         if (auto* object = FindObjectById(item.objectId)) {
            renderer.DrawManagedUI(*object, item, editing);
         }
      }
   }
}

} // namespace GameEngine
