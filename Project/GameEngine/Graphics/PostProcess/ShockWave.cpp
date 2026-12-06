#include "GameEngine/pch.h"
#include "GameEngine/Graphics/PostProcess/ShockWave.h"
#include "GameEngine/Graphics/Device/ResourceHelper.h"


namespace GameEngine {

void ShockWave::Initialize(GraphicsDevice* device, OffscreenRenderTarget* renderTarget) {
   PostProcess::Initialize(device, renderTarget);
   CreateConstantBuffer();
   UpdateConstantBuffer();
}

void ShockWave::Apply(D3D12_GPU_DESCRIPTOR_HANDLE inputSrv) {
   if (!GetPipeline() || !GetRootSignature()) return;

   DrawFullscreen(inputSrv, constantBuffer_.Get());
}

void ShockWave::CreateConstantBuffer() {
   constantBuffer_ = ResourceHelper::CreateBufferResource(GetDevice()->GetDevice(), sizeof(ShockWaveCB));
   constantBuffer_->Map(0, nullptr, reinterpret_cast<void**>(&constantBufferData_));
}

void ShockWave::UpdateConstantBuffer() {
   if (constantBufferData_) {
      constantBufferData_->centerX = centerX_;
      constantBufferData_->centerY = centerY_;
      constantBufferData_->aspectRatioX = aspectRatioX_;
      constantBufferData_->aspectRatioY = aspectRatioY_;
      constantBufferData_->waveRadius = waveRadius_;
      constantBufferData_->waveThickness = waveThickness_;
      constantBufferData_->distortionStrength = distortionStrength_;
      constantBufferData_->fadeOutRadius = fadeOutRadius_;
      constantBufferData_->highlightIntensity = highlightIntensity_;
      constantBufferData_->padding[0] = 0.0f;
      constantBufferData_->padding[1] = 0.0f;
      constantBufferData_->padding[2] = 0.0f;
   }
}


}

namespace GameEngine {

void ShockWave::SetCenter(float x, float y) {
   centerX_ = x;
   centerY_ = y;
   UpdateConstantBuffer();
}

void ShockWave::SetStrength(float strength) {
   distortionStrength_ = strength;
   UpdateConstantBuffer();
}

void ShockWave::SetWaveRadius(float radius) {
   waveRadius_ = radius;
   UpdateConstantBuffer();
}

void ShockWave::SetWaveThickness(float thickness) {
   waveThickness_ = thickness;
   UpdateConstantBuffer();
}

} // namespace GameEngine
