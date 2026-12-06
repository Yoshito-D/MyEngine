#include "GameEngine/pch.h"
#include "GameEngine/Graphics/PostProcess/RadialBlur.h"
#include "GameEngine/Graphics/Device/ResourceHelper.h"

namespace GameEngine {

RadialBlurParams RadialBlur::NormalizeRadialBlurParams(const RadialBlurParams& source) {
   GameEngine::RadialBlurParams params = source;
   params.center.x = std::clamp(params.center.x, kNormalizedCoordinateMin, kNormalizedCoordinateMax);
   params.center.y = std::clamp(params.center.y, kNormalizedCoordinateMin, kNormalizedCoordinateMax);
   params.strength = std::clamp(params.strength, kBlurStrengthMin, kBlurStrengthMax);
   params.sampleCount = std::clamp(params.sampleCount, kSampleCountMin, kSampleCountMax);
   return params;
}

void RadialBlur::Initialize(GraphicsDevice* device, OffscreenRenderTarget* renderTarget) {
   PostProcess::Initialize(device, renderTarget);
   CreateConstantBuffer();
   UpdateConstantBuffer();
}

void RadialBlur::Apply(D3D12_GPU_DESCRIPTOR_HANDLE inputSrv) {
   if (!GetPipeline() || !GetRootSignature()) return;

   DrawFullscreen(inputSrv, constantBuffer_.Get());
}

void RadialBlur::CreateConstantBuffer() {
   constantBuffer_ = ResourceHelper::CreateBufferResource(GetDevice()->GetDevice(), sizeof(RadialBlurCB));
   constantBuffer_->Map(0, nullptr, reinterpret_cast<void**>(&constantBufferData_));
}

void RadialBlur::UpdateConstantBuffer() {
   if (constantBufferData_) {
      constantBufferData_->centerX = params_.center.x;
      constantBufferData_->centerY = params_.center.y;
      constantBufferData_->strength = params_.strength;
      constantBufferData_->sampleCount = params_.sampleCount;
   }
}

void RadialBlur::SetParams(const RadialBlurParams& params) {
   params_ = NormalizeRadialBlurParams(params);
   UpdateConstantBuffer();
}

}

namespace GameEngine {

void RadialBlur::SetBlurStrength(float strength) {
   auto params = params_;
   params.strength = strength;
   SetParams(params);
}

void RadialBlur::SetCenter(float x, float y) {
   auto params = params_;
   params.center = {x, y};
   SetParams(params);
}

void RadialBlur::SetSampleCount(int32_t count) {
   auto params = params_;
   params.sampleCount = count;
   SetParams(params);
}

} // namespace GameEngine
