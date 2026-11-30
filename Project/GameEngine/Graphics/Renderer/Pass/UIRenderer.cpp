#include "GameEngine/pch.h"
#include "GameEngine/Graphics/Renderer/Pass/UIRenderer.h"
#include "GameEngine/Graphics/Renderer/Pass/SpriteRenderer.h"
#include "GameEngine/Graphics/Device/GraphicsDevice.h"
#include "GameEngine/Graphics/Pipeline/PipelineManager.h"
#include "GameEngine/Scene/Camera/Camera.h"
#include "GameEngine/Object/Sprite/Sprite.h"
#include "GameEngine/Graphics/Resources/Texture.h"

namespace GameEngine {

void UIRenderer::Initialize(GraphicsDevice* device, const PipelineManager* pipelineManager, Camera* uiCamera,
   SpriteRenderer* spriteRenderer, LightManager* lightManager) {
   device_ = device;
   pipelineManager_ = pipelineManager;
   uiCamera_ = uiCamera;
   spriteRenderer_ = spriteRenderer;
   lightManager_ = lightManager;
}

void UIRenderer::DrawUISprite(const UISpriteDrawData& uiSpriteData, Material* defaultMaterial,
   std::function<void(const std::string&, BlendMode)> setPipelineFunc) {

   Sprite* sprite = uiSpriteData.sprite;

   if (!sprite) {
      Logger::Warning("[UIRenderer] Sprite is null, skip draw");
      return;
   }

   if (!uiSpriteData.texture) {
      Logger::Warning("[UIRenderer] Texture is null, skip draw");
      return;
   }

   SpriteDrawData spriteData;

   // UI固有の座標変換は登録時に済んでいるため、描画段階では専用の正射影カメラへ
   // 差し替えた通常SpriteDrawDataとして共通レンダラーを再利用する。
   spriteData.sprite = sprite;
   spriteData.texture = uiSpriteData.texture;
   spriteData.textureSrvHandle = uiSpriteData.textureSrvHandle;
   spriteData.camera = uiCamera_;
   spriteData.blendMode = uiSpriteData.blendMode;

   // SpriteRendererに委譲
   spriteRenderer_->DrawSprite(spriteData, defaultMaterial, lightManager_, setPipelineFunc);
}

} // namespace GameEngine
