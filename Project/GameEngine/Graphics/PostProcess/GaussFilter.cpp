#include "GameEngine/pch.h"
#include "GameEngine/Graphics/PostProcess/GaussFilter.h"
#include "GameEngine/Graphics/Device/ResourceHelper.h"


namespace GameEngine {

void GaussFilter::Initialize(GraphicsDevice* device, OffscreenRenderTarget* renderTarget) {
   PostProcess::Initialize(device, renderTarget);
   CreateConstantBuffer();
   UpdateConstantBuffer();
}

void GaussFilter::Apply(D3D12_GPU_DESCRIPTOR_HANDLE inputSrv) {
   if (!GetPipeline() || !GetRootSignature()) return;

   DrawFullscreen(inputSrv, constantBuffer_.Get());
}

void GaussFilter::CreateConstantBuffer() {
   constantBuffer_ = ResourceHelper::CreateBufferResource(GetDevice()->GetDevice(), sizeof(GaussFilterCB));
   constantBuffer_->Map(0, nullptr, reinterpret_cast<void**>(&constantBufferData_));
}

void GaussFilter::UpdateConstantBuffer() {
   if (constantBufferData_) {
      constantBufferData_->intensity = intensity_;
      constantBufferData_->kernelSize = kernelSize_;
      constantBufferData_->sigma = sigma_;
      constantBufferData_->padding = 0.0f;
   }
}


}

namespace GameEngine {

void GaussFilter::SetBlurStrength(float strength) {
   intensity_ = strength;
   UpdateConstantBuffer();
}

void GaussFilter::SetKernelSize(int32_t size) {
   kernelSize_ = size;
   UpdateConstantBuffer();
}

void GaussFilter::SetSigma(float sigma) {
   sigma_ = sigma;
   UpdateConstantBuffer();
}

} // namespace GameEngine
