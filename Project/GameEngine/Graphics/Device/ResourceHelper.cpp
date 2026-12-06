#include "GameEngine/pch.h"
#include "GameEngine/Graphics/Device/ResourceHelper.h"

namespace GameEngine {

void ResourceHelper::CheckGraphicsResult(HRESULT result, const char* operation, ID3D12Device* device) {
   if (SUCCEEDED(result)) return;

   std::string message = std::format("{} failed: HRESULT=0x{:08X}", operation, static_cast<UINT>(result));

   if (device) {
      const HRESULT removedReason = device->GetDeviceRemovedReason();

      if (FAILED(removedReason)) {
         message += std::format(", device removal reason=0x{:08X}", static_cast<UINT>(removedReason));
      }
   }

   Logger::Fail(message);
}

Microsoft::WRL::ComPtr<ID3D12Resource> ResourceHelper::CreateBufferResource(
   ID3D12Device* device, size_t sizeInBytes, const char* name) {
   // 頂点・定数・一時転送バッファをCPUから直接更新する共通経路。
   // UPLOADヒープは常にGENERIC_READで使い、明示的な状態遷移を不要にする。
   D3D12_HEAP_PROPERTIES uploadHeapProperties{};
   uploadHeapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;

   // 頂点リソースの設定
   D3D12_RESOURCE_DESC bufferResourceDesc{};

   // バッファリソース。テクスチャの場合はまた別の設定をする
   bufferResourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
   bufferResourceDesc.Width = sizeInBytes; // リソースのサイズ

   // バッファの場合はこれらは1にする決まり
   bufferResourceDesc.Height = 1;
   bufferResourceDesc.DepthOrArraySize = 1;
   bufferResourceDesc.MipLevels = 1;
   bufferResourceDesc.SampleDesc.Count = 1;

   // バッファの場合はこれにする決まり
   bufferResourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

   // 実際に頂点リソースを作る
   Microsoft::WRL::ComPtr<ID3D12Resource> bufferResource;
   HRESULT hr = device->CreateCommittedResource(&uploadHeapProperties, D3D12_HEAP_FLAG_NONE, &bufferResourceDesc,
      D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(bufferResource.GetAddressOf()));
   if (FAILED(hr)) {
      CheckGraphicsResult(hr, std::format("Create {}, {} bytes", name, sizeInBytes).c_str(), device);
   }

   return bufferResource;
}

void* ResourceHelper::MapUploadBuffer(ID3D12Device* device, ID3D12Resource* resource, const char* name) {
   const D3D12_RANGE noCpuReads{};
   void* data = nullptr;
   const HRESULT result = resource->Map(0, &noCpuReads, &data);

   if (FAILED(result)) {
      CheckGraphicsResult(result, std::format("Map {}, {} bytes", name, resource->GetDesc().Width).c_str(), device);
   }

   return data;
}

Microsoft::WRL::ComPtr<ID3D12Resource> ResourceHelper::CreateTextureResource(
   ID3D12Device* device, const DirectX::TexMetadata& metadata) {
   // mipと配列数をScratchImageのメタデータに一致させ、キューブマップを含む
   // 全サブリソースを後続のUploadTextureDataで一括転送できる実体を作る。
   D3D12_RESOURCE_DESC resourceDesc{};
   resourceDesc.Width = UINT(metadata.width);
   resourceDesc.Height = UINT(metadata.height);
   resourceDesc.MipLevels = UINT16(metadata.mipLevels);
   resourceDesc.DepthOrArraySize = UINT16(metadata.arraySize);
   resourceDesc.Format = metadata.format;
   resourceDesc.SampleDesc.Count = 1;
   resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION(metadata.dimension);

   D3D12_HEAP_PROPERTIES heapProperties{};
   heapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;

   Microsoft::WRL::ComPtr<ID3D12Resource> resource = nullptr;
   HRESULT hr = device->CreateCommittedResource(&heapProperties, D3D12_HEAP_FLAG_NONE, &resourceDesc,
      D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(resource.GetAddressOf()));

   if (FAILED(hr)) {
      CheckGraphicsResult(hr, std::format("Create texture, {} x {}", metadata.width, metadata.height).c_str(), device);
   }

   return resource;
}

Microsoft::WRL::ComPtr<ID3D12Resource> ResourceHelper::CreateDepthStencilTextureResource(
   ID3D12Device* device, int32_t width, int32_t height) {
   // 生成するResourceの設定
   D3D12_RESOURCE_DESC resourceDesc{};
   resourceDesc.Width = width;
   resourceDesc.Height = height;
   resourceDesc.MipLevels = 1;
   resourceDesc.DepthOrArraySize = 1;
   resourceDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
   resourceDesc.SampleDesc.Count = 1;
   resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
   resourceDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

   // 利用するHeapの設定
   D3D12_HEAP_PROPERTIES heapProperties{};
   heapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;

   // 深度値のクリア設定
   D3D12_CLEAR_VALUE depthClearValue{};
   depthClearValue.DepthStencil.Depth = 1.0f;
   depthClearValue.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;

   Microsoft::WRL::ComPtr<ID3D12Resource> resource = nullptr;
   HRESULT hr = device->CreateCommittedResource(&heapProperties, D3D12_HEAP_FLAG_NONE, &resourceDesc,
      D3D12_RESOURCE_STATE_DEPTH_WRITE, &depthClearValue, IID_PPV_ARGS(resource.GetAddressOf()));

   if (FAILED(hr)) {
      CheckGraphicsResult(hr, std::format("Create depth texture, {} x {}", width, height).c_str(), device);
   }

   return resource;
}

Microsoft::WRL::ComPtr<ID3D12Resource> ResourceHelper::UploadTextureData(ID3D12Resource* texture,
   const DirectX::ScratchImage& mipImages, ID3D12Device* device, ID3D12GraphicsCommandList* commandList) {
   // DEFAULTヒープへCPUメモリを直接Mapできないため、各mipの配置をUPLOADヒープへ展開し、
   // UpdateSubresourcesでGPUコピーコマンドを記録する。
   std::vector<D3D12_SUBRESOURCE_DATA> subresources;
   CheckGraphicsResult(DirectX::PrepareUpload(
      device, mipImages.GetImages(), mipImages.GetImageCount(), mipImages.GetMetadata(), subresources),
      "DirectX::PrepareUpload", device);
   uint64_t intermediateSize = GetRequiredIntermediateSize(texture, 0, UINT(subresources.size()));
   Microsoft::WRL::ComPtr<ID3D12Resource> intermediateResource = CreateBufferResource(device, intermediateSize);
   if (UpdateSubresources(commandList, texture, intermediateResource.Get(), 0, 0, static_cast<UINT>(subresources.size()),
          subresources.data()) == 0) {
      Logger::Fail(std::format("UpdateSubresources failed for texture upload, {} bytes", intermediateSize));
   }

   // コピー完了後はSRVとして読める共通状態へ遷移する。返した中間リソースは、
   // 記録済みコピーがGPUで完了するまで呼び出し側が保持しなければならない。
   CD3DX12_RESOURCE_BARRIER barrier = CD3DX12_RESOURCE_BARRIER::Transition(texture, D3D12_RESOURCE_STATE_COPY_DEST,
      D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES);

   commandList->ResourceBarrier(1, &barrier);

   return intermediateResource;
}
}
