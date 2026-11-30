#include "GameEngine/pch.h"
#include "GameEngine/Assets/AssetManager.h"
#include "GameEngine/Graphics/Device/GraphicsDevice.h"
#include "GameEngine/Graphics/Resources/Texture.h"

namespace GameEngine {
void AssetManager::Initialize(GraphicsDevice* device) {
   assert(device != nullptr);

   materialManager_->Initialize(device->GetDevice());

   // 各マネージャーを利用側へ公開する前にGPUデバイスとの接続と既定アセット読込を完了する。
   modelAssetManager_->Initialize(device, animationAssetManager_.get());
   if (!textureManager_->Initialize(device) || !textureManager_->GetTexture("white1x1")) {
      throw std::runtime_error("Texture cache is missing or invalid. Check the engine log and restart after correcting the source image.");
   }
   fontManager_->Initialize(device);
   fontManager_->LoadMsdfFontsFromDirectory("resources/engine/font");
   fontManager_->LoadMsdfFontsFromDirectory("resources/engine/fonts");
   fontManager_->LoadMsdfFontsFromDirectory("resources/game/font");
   fontManager_->LoadMsdfFontsFromDirectory("resources/game/fonts");
}
}
