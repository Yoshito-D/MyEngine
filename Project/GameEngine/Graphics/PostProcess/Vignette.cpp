#include "GameEngine/pch.h"
#include "GameEngine/Graphics/PostProcess/Vignette.h"
#include "GameEngine/Graphics/Device/ResourceHelper.h"


namespace GameEngine {

void Vignette::Initialize(GraphicsDevice* device, OffscreenRenderTarget* renderTarget) {
   PostProcess::Initialize(device, renderTarget);
   CreateConstantBuffer();
   UpdateConstantBuffer();
}

void Vignette::Apply(D3D12_GPU_DESCRIPTOR_HANDLE inputSrv) {
   if (!GetPipeline() || !GetRootSignature()) return;

   DrawFullscreen(inputSrv, constantBuffer_.Get());
}

void Vignette::CreateConstantBuffer() {
   constantBuffer_ = ResourceHelper::CreateMappedBufferResource(
      GetDevice()->GetDevice(), sizeof(VignetteCB), "Vignette constants", constantBufferData_);
}

void Vignette::UpdateConstantBuffer() {
   if (constantBufferData_) {
      constantBufferData_->centerX = centerX_;
      constantBufferData_->centerY = centerY_;
      constantBufferData_->radius = radius_;
      constantBufferData_->softness = softness_;
      constantBufferData_->vignetteColorR = vignetteColorR_;
      constantBufferData_->vignetteColorG = vignetteColorG_;
      constantBufferData_->vignetteColorB = vignetteColorB_;
      constantBufferData_->intensity = intensity_;
   }
}


}

namespace GameEngine {

void Vignette::SetIntensity(float intensity) {
   intensity_ = intensity;
   UpdateConstantBuffer();
}

void Vignette::SetSoftness(float softness) {
   softness_ = softness;
   UpdateConstantBuffer();
}

void Vignette::SetRadius(float radius) {
   radius_ = radius;
   UpdateConstantBuffer();
}

} // namespace GameEngine
