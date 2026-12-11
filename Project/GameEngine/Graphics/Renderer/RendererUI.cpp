#include "GameEngine/pch.h"
#include "GameEngine/Graphics/Renderer/Renderer.h"
#include "GameEngine/UI/UISystem.h"
#include "GameEngine/UI/UIComponents.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Assets/AssetManager.h"
#include "GameEngine/Assets/Texture/TextureManager.h"
#include "GameEngine/Assets/Font/FontManager.h"
#include "GameEngine/Graphics/Resources/Material.h"
#include "GameEngine/Object/Component/UI/UITextComponent.h"
#include "GameEngine/Object/Component/Rendering/MaterialComponent.h"
#include <algorithm>

namespace GameEngine {

void Renderer::DrawManagedUI(Object& object, const UIElementLayout& item, bool editing) {
   auto* textures = assetManager_ ? assetManager_->GetTextureManager() : nullptr;
   auto* fonts = assetManager_ ? assetManager_->GetFontManager() : nullptr;
   if (!textures || !fonts || !textRenderer_) return;

   if (auto* text = object.GetComponent<UITextComponent>(); text && text->IsEnabled()) {
      auto style = text->GetStyle();
      style.pivot = {};
      style.color.w *= item.opacity;
      const auto commands = textRenderer_->QueueText(text->GetLayout(*fonts), style, Transform{},
         text->GetVisibleGlyphCount(), Window::kUiReferenceWidth, Window::kUiReferenceHeight, uiViewportSize_.x,
         uiViewportSize_.y, &item.matrix, text->GetKeycapInversion());
      for (const auto& command : commands) {
         SubmitDrawCommand(DrawCommand(RenderPass::Overlay, command));
      }
      return;
   }
   auto* widget = GetUIWidget(object);
   auto* sprite = dynamic_cast<Sprite*>(&object);
   if (!sprite && !widget) {
      return;
   }
   auto* texture = textures->GetTexture("white1x1");
   Vector4 color{1.0f, 1.0f, 1.0f, item.opacity};
   Matrix4x4 uvTransform = MakeIdentity4x4();
   if (const auto* material = object.GetComponent<MaterialComponent>()) {
      if (material->GetMaterial()) {
         color = material->GetMaterial()->GetColor();
         color.w *= item.opacity;
         uvTransform = material->GetMaterial()->GetUVTransform();
      }
      if (!material->GetTextureNames().empty()) {
         if (auto* requested = textures->GetTexture(material->GetTextureNames().front());
            requested && !requested->GetMetadata().IsCubemap()) {
            texture = requested;
         }
      }
   }
   if (!texture) {
      return;
   }
   const auto visual = widget ? widget->GetVisual(!item.interactable && !editing) : UIWidgetVisual{};
   if (widget) {
      const auto& tint = visual.color;
      color = {color.x * tint[0], color.y * tint[1], color.z * tint[2], color.w * tint[3]};
   }
   Vector2 uvMin{};
   Vector2 uvMax{1.0f, 1.0f};
   if (sprite) {
      const auto origin = sprite->GetTextureLeftTop();
      const auto size = sprite->GetTextureSize();
      const auto& metadata = texture->GetMetadata();
      uvMin = {origin.x / static_cast<float>(metadata.width), origin.y / static_cast<float>(metadata.height)};
      if (size.x > 0.0f && size.y > 0.0f) {
         uvMax = {uvMin.x + size.x / static_cast<float>(metadata.width),
            uvMin.y + size.y / static_cast<float>(metadata.height)};
      }
      if (sprite->IsFlipX()) {
         std::swap(uvMin.x, uvMax.x);
      }
      if (sprite->IsFlipY()) {
         std::swap(uvMin.y, uvMax.y);
      }
   }
   const auto queue = [&](Vector2 size, Vector4 tint) {
      const auto command = textRenderer_->QueueQuad(
         size, item.matrix, uvMin, uvMax, tint, texture->GetTextureSrvHandleGpu(), uiViewportSize_, uvTransform);
      SubmitDrawCommand(DrawCommand(RenderPass::Overlay, command));
   };
   queue(item.size, color);
   // 操作部品の値表示は専用の描画色だけを変更し、保存値や共有マテリアルへ書き戻さない。
   if (widget && visual.fillAmount > 0.0f) {
      const auto& tint = visual.fillColor;
      queue({item.size.x * std::clamp(visual.fillAmount, 0.0f, 1.0f), item.size.y},
         {tint[0], tint[1], tint[2], item.opacity * tint[3]});
   }
}

void Renderer::DrawCameraLetterbox() {
   if (letterboxProgress_ <= 0.0f || !assetManager_ || !textRenderer_) return;

   auto* textures = assetManager_->GetTextureManager();
   auto* white = textures ? textures->GetTexture("white1x1") : nullptr;

   if (!white) return;

   constexpr float kLetterboxHeightRatio = 0.12f; ///< 画面の高さに対する片側の黒帯の最大比率。
   const float t = letterboxProgress_;
   const float opacity = t * t * (3.0f - 2.0f * t);
   const float height = uiViewportSize_.y * kLetterboxHeightRatio * opacity;
   const auto identity = MakeIdentity4x4();
   const auto drawBar = [&](float y) {
      const auto command = textRenderer_->QueueQuad({uiViewportSize_.x, height}, MakeTranslateMatrix({0.0f, y, 0.0f}),
         {}, {1.0f, 1.0f}, {0.0f, 0.0f, 0.0f, opacity}, white->GetTextureSrvHandleGpu(), uiViewportSize_, identity);
      SubmitDrawCommand(DrawCommand(RenderPass::Overlay, command));
   };

   // 通常UIの上に黒帯と案内を順に重ね、カット切り替え時はまとめて暗転させる。
   drawBar(0.0f);
   drawBar(uiViewportSize_.y - height);

   auto* fonts = assetManager_->GetFontManager();

   if (!fonts || letterboxCaption_.empty() || letterboxCaptionStyle_.color.w <= 0.0f) return;

   constexpr float kCaptionMargin = 32.0f; ///< 案内と右端の間隔（基準UIのピクセル）。
   auto style = letterboxCaptionStyle_;
   style.pivot = {};
   const auto layout = fonts->LayoutText(letterboxCaption_, style);
   const auto matrix = MakeTranslateMatrix({uiViewportSize_.x - layout.size.x - kCaptionMargin,
      uiViewportSize_.y - (height + layout.size.y) * 0.5f, 0.0f});
   const auto commands = textRenderer_->QueueText(layout, style, Transform{}, UITextComponent::kShowAllGlyphs,
      Window::kUiReferenceWidth, Window::kUiReferenceHeight, uiViewportSize_.x, uiViewportSize_.y, &matrix,
      letterboxKeycapInversion_);

   for (const auto& command : commands) {
      SubmitDrawCommand(DrawCommand(RenderPass::Overlay, command));
   }
}
}
