#include "GameEngine/pch.h"
#include "GameEngine/Graphics/PostProcess/Pixelation.h"
#include "GameEngine/Graphics/Device/ResourceHelper.h"


namespace GameEngine {

void Pixelation::Initialize(GraphicsDevice* device, OffscreenRenderTarget* renderTarget) {
   PostProcess::Initialize(device, renderTarget);

   // レンダーターゲットのサイズを取得
   if (renderTarget) {
      screenSizeX_ = static_cast<float>(renderTarget->GetWidth());
      screenSizeY_ = static_cast<float>(renderTarget->GetHeight());
   }

   CreateConstantBuffer();
   UpdateConstantBuffer();
}

void Pixelation::Apply(D3D12_GPU_DESCRIPTOR_HANDLE inputSrv) {
   if (!GetPipeline() || !GetRootSignature()) return;

   DrawFullscreen(inputSrv, constantBuffer_.Get());
}

void Pixelation::CreateConstantBuffer() {
   constantBuffer_ = ResourceHelper::CreateBufferResource(GetDevice()->GetDevice(), sizeof(PixelationCB));
   constantBuffer_->Map(0, nullptr, reinterpret_cast<void**>(&constantBufferData_));
}

void Pixelation::UpdateConstantBuffer() {
   if (constantBufferData_) {
      constantBufferData_->pixelSize = pixelSize_;
      constantBufferData_->screenSizeX = screenSizeX_;
      constantBufferData_->screenSizeY = screenSizeY_;
      constantBufferData_->padding = 0.0f;
   }
}


}

namespace GameEngine {

void Pixelation::SetPixelSize(float size) {
   pixelSize_ = size;
   UpdateConstantBuffer();
}

void Pixelation::SetScreenSize(float width, float height) {
   screenSizeX_ = width;
   screenSizeY_ = height;
   UpdateConstantBuffer();
}

} // namespace GameEngine
