#include "GameEngine/pch.h"
#include <cstdint>
#include "GameEngine/Graphics/PostProcess/BoxFilter.h"
#include "GameEngine/Graphics/Device/ResourceHelper.h"


namespace GameEngine {

void BoxFilter::Initialize(GraphicsDevice* device, OffscreenRenderTarget* renderTarget) {
   PostProcess::Initialize(device, renderTarget);
   CreateConstantBuffer();
   UpdateConstantBuffer();
}

void BoxFilter::Apply(D3D12_GPU_DESCRIPTOR_HANDLE inputSrv) {
   if (!GetPipeline() || !GetRootSignature()) return;

   DrawFullscreen(inputSrv, constantBuffer_.Get());
}

void BoxFilter::CreateConstantBuffer() {
   constantBuffer_ = ResourceHelper::CreateBufferResource(GetDevice()->GetDevice(), sizeof(BoxFilterCB));
   constantBuffer_->Map(0, nullptr, reinterpret_cast<void**>(&constantBufferData_));
}

void BoxFilter::UpdateConstantBuffer() {
   if (constantBufferData_) {
      constantBufferData_->kernelRadius = kernelRadius_;
      constantBufferData_->padding[0] = 0.0f;
      constantBufferData_->padding[1] = 0.0f;
      constantBufferData_->padding[2] = 0.0f;
   }
}


}

namespace GameEngine {

void BoxFilter::SetKernelRadius(std::int32_t radius) {
   kernelRadius_ = radius;
   UpdateConstantBuffer();
}

} // namespace GameEngine
