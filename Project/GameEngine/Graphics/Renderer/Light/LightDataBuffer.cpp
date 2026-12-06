#include "GameEngine/pch.h"
#include "GameEngine/Graphics/Renderer/Light/LightDataBuffer.h"
#include "GameEngine/Graphics/Device/GraphicsDevice.h"
#include "GameEngine/Graphics/Device/ResourceHelper.h"

namespace GameEngine {
void LightDataBuffer::Create(
   GraphicsDevice& device,    uint32_t maxDirectionalLights, uint32_t maxPointLights, uint32_t maxSpotLights, uint32_t maxAreaLights) {
   device_ = &device;
   maxDirectionalLights_ = maxDirectionalLights;
   maxPointLights_ = maxPointLights;
   maxSpotLights_ = maxSpotLights;
   maxAreaLights_ = maxAreaLights;

   // 型ごとにStructureByteStrideが異なるため別SRVへ分け、シェーダー側のStructuredBuffer型と一致させる。
   // UPLOADバッファを永続Mapし、フレームごとのライト変更をコピーコマンドなしで反映する。
   const auto createLightBuffer = [&](auto& buffer, auto*& data, auto& srv, uint32_t count, const char* name) {
      // D3D12では幅0のバッファを作れないため実体は最低1要素確保し、SRVには論理上限を指定する。
      const size_t sizeInBytes = sizeof(*data) * std::max(count, 1u);
      buffer = ResourceHelper::CreateMappedBufferResource(device.GetDevice(), sizeInBytes, name, data);
      CreateStructuredBufferView(buffer.Get(), srv, sizeof(*data), count);
   };
   createLightBuffer(directionalLightBuffer_, directionalLightData_, directionalLightSrvHandle_, maxDirectionalLights_,
      "directional light buffer");
   createLightBuffer(pointLightBuffer_, pointLightData_, pointLightSrvHandle_, maxPointLights_, "point light buffer");
   createLightBuffer(spotLightBuffer_, spotLightData_, spotLightSrvHandle_, maxSpotLights_, "spot light buffer");
   createLightBuffer(areaLightBuffer_, areaLightData_, areaLightSrvHandle_, maxAreaLights_, "area light buffer");

   // ライトカウント用の定数バッファを作成
   lightCountResource_ = ResourceHelper::CreateMappedBufferResource(
      device.GetDevice(), sizeof(LightCountData), "light count", lightCountData_);

   // 初期化
   UpdateLightCount();
}

void LightDataBuffer::UpdateDirectionalLights(const std::vector<DirectionalLightData>& lights) {
   if (!directionalLightData_) return;

   // GPU確保容量を上限にし、シェーダーが参照する件数も実際に転送した要素数へ合わせる。
   currentDirectionalLightCount_ =
      static_cast<uint32_t>(std::min(lights.size(), static_cast<size_t>(maxDirectionalLights_)));

   for (uint32_t i = 0; i < currentDirectionalLightCount_; ++i) {
      directionalLightData_[i] = lights[i];
   }

   UpdateLightCount();
}

void LightDataBuffer::UpdatePointLights(const std::vector<PointLightData>& lights) {
   if (!pointLightData_) return;

   currentPointLightCount_ = static_cast<uint32_t>(std::min(lights.size(), static_cast<size_t>(maxPointLights_)));

   for (uint32_t i = 0; i < currentPointLightCount_; ++i) {
      pointLightData_[i] = lights[i];
   }

   UpdateLightCount();
}

void LightDataBuffer::UpdateSpotLights(const std::vector<SpotLightData>& lights) {
   if (!spotLightData_) return;

   currentSpotLightCount_ = static_cast<uint32_t>(std::min(lights.size(), static_cast<size_t>(maxSpotLights_)));

   for (uint32_t i = 0; i < currentSpotLightCount_; ++i) {
      spotLightData_[i] = lights[i];
   }

   UpdateLightCount();
}

void LightDataBuffer::UpdateAreaLights(const std::vector<AreaLightData>& lights) {
   if (!areaLightData_) return;

   currentAreaLightCount_ = static_cast<uint32_t>(std::min(lights.size(), static_cast<size_t>(maxAreaLights_)));

   for (uint32_t i = 0; i < currentAreaLightCount_; ++i) {
      areaLightData_[i] = lights[i];
   }

   UpdateLightCount();
}

void LightDataBuffer::UpdateLightCount() {
   if (!lightCountData_) return;

   // 各StructuredBufferの有効範囲を一つのCBVへ集約し、シェーダー側ループの上限として渡す。
   lightCountData_->directionalLightCount = currentDirectionalLightCount_;
   lightCountData_->pointLightCount = currentPointLightCount_;
   lightCountData_->spotLightCount = currentSpotLightCount_;
   lightCountData_->areaLightCount = currentAreaLightCount_;
}

void LightDataBuffer::CreateStructuredBufferView(ID3D12Resource* buffer, D3D12_GPU_DESCRIPTOR_HANDLE& srvHandle,
   uint32_t elementSize, uint32_t elementCount) {
   // SRVを作成
   D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
   srvDesc.Format = DXGI_FORMAT_UNKNOWN;
   srvDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
   srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
   srvDesc.Buffer.FirstElement = 0;
   srvDesc.Buffer.NumElements = elementCount;
   srvDesc.Buffer.StructureByteStride = elementSize;
   srvDesc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;

   // CPUハンドルへSRVを書き込み、同じインデックスのGPUハンドルを描画側へ公開する。
   UINT srvIndex = device_->GetNextSrvIndex();
   D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle = device_->GetSrvHeap()->GetCPUDescriptorHandleForHeapStart();
   cpuHandle.ptr += srvIndex * device_->GetCbvSrvUavDescriptorSize();

   device_->GetDevice()->CreateShaderResourceView(buffer, &srvDesc, cpuHandle);

   // インデックスをインクリメント
   device_->IncrementSrvIndex();

   // GPUハンドルを取得
   srvHandle = device_->GetSrvHeap()->GetGPUDescriptorHandleForHeapStart();
   srvHandle.ptr += srvIndex * device_->GetCbvSrvUavDescriptorSize();
}

}
