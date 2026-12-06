#include "GameEngine/pch.h"
#include "GameEngine/Graphics/PostProcess/ChromaticAberration.h"
#include "GameEngine/Graphics/Device/ResourceHelper.h"


namespace GameEngine {

void ChromaticAberration::Initialize(GraphicsDevice* device, OffscreenRenderTarget* renderTarget) {
   PostProcess::Initialize(device, renderTarget);
   CreateConstantBuffer();
   UpdateConstantBuffer();
}

void ChromaticAberration::Apply(D3D12_GPU_DESCRIPTOR_HANDLE inputSrv) {
   if (!GetPipeline() || !GetRootSignature()) return;

   DrawFullscreen(inputSrv, constantBuffer_.Get());
}

void ChromaticAberration::CreateConstantBuffer() {
   constantBuffer_ = ResourceHelper::CreateBufferResource(GetDevice()->GetDevice(), sizeof(ParamsCB));
   constantBuffer_->Map(0, nullptr, reinterpret_cast<void**>(&constantBufferData_));
}

void ChromaticAberration::UpdateConstantBuffer() {
   if (constantBufferData_) {
      constantBufferData_->centerX = centerX_;
      constantBufferData_->centerY = centerY_;
      constantBufferData_->pixelShift = pixelShift_;
      constantBufferData_->useFixedDirection = useFixedDirection_;
      constantBufferData_->fixedDirectionX = fixedDirectionX_;
      constantBufferData_->fixedDirectionY = fixedDirectionY_;
      constantBufferData_->texSizeX = 1280.0f; // デフォルト値
      constantBufferData_->texSizeY = 720.0f;  // デフォルト値
   }
}


}

namespace GameEngine {

void ChromaticAberration::SetStrength(float strength) {
   pixelShift_ = strength;
   UpdateConstantBuffer();
}

void ChromaticAberration::SetCenter(float x, float y) {
   centerX_ = x;
   centerY_ = y;
   UpdateConstantBuffer();
}

} // namespace GameEngine
