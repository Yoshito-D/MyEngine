#pragma once

#include <d3d12.h>
#include <dxcapi.h>
#include <dxgi1_6.h>
#include <wrl.h>
#include <cstdint>
#include "Externals/DirectXTex/DirectXTex.h"

namespace GameEngine {
namespace ResourceHelper {

/// @brief Direct3D操作の失敗をHRESULTと利用可能なデバイス消失理由付きで報告し、例外を送出する。
/// @param result APIが返した結果。
/// @param operation 失敗時のログに記録する操作名と対象。
/// @param device デバイス消失理由の確認先。不要な場合はnullptr。
void CheckGraphicsResult(HRESULT result, const char* operation, ID3D12Device* device = nullptr);

/// @brief バッファリソースを作成する
/// @param device デバイス
/// @param sizeInBytes バッファのサイズ（バイト単位）
/// @param name 失敗時に表示する資源名。
/// @return バッファリソース
Microsoft::WRL::ComPtr<ID3D12Resource> CreateBufferResource(
   ID3D12Device* device, size_t sizeInBytes, const char* name = "upload buffer");

/// @brief 書き込み専用のアップロードバッファをMapし、失敗時は資源名・バイト数・HRESULTを記録して例外を送出する。
/// @param device バッファを作成したデバイス。
/// @param resource CPUから書き込むバッファ。
/// @param name ログで対象を識別する資源名。
/// @return バッファの先頭アドレス。リソースの寿命またはUnmapまで有効。
void* MapUploadBuffer(ID3D12Device* device, ID3D12Resource* resource, const char* name);

/// @brief バッファを作成して永続Mapし、生成とMapの両方が成功した場合に書込先を渡す。
/// @param device 作成元デバイス。
/// @param sizeInBytes バッファのバイト数。
/// @param name 失敗時に表示する資源名。
/// @param mapped 作成したバッファの先頭を指す型付き書込先。
/// @return 書込先を所有するアップロードバッファ。
template <typename T>
Microsoft::WRL::ComPtr<ID3D12Resource> CreateMappedBufferResource(
   ID3D12Device* device, size_t sizeInBytes, const char* name, T*& mapped) {
   auto buffer = CreateBufferResource(device, sizeInBytes, name);
   mapped = static_cast<T*>(MapUploadBuffer(device, buffer.Get(), name));
   return buffer;
}

/// @brief テクスチャリソースを作成する
/// @param device デバイス
/// @param metadata テクスチャのメタデータ
/// @return テクスチャリソース
Microsoft::WRL::ComPtr<ID3D12Resource> CreateTextureResource(ID3D12Device* device, const DirectX::TexMetadata& metadata);

/// @brief 深度ステンシルテクスチャリソースを作成する
/// @param device デバイス
/// @param width 幅
/// @param height 高さ
/// @return 深度ステンシルテクスチャリソース
Microsoft::WRL::ComPtr<ID3D12Resource> CreateDepthStencilTextureResource(ID3D12Device* device, int32_t width, int32_t height);

/// @brief テクスチャのデータをアップロードする
/// @param texture テクスチャリソース
/// @param mipImages ミップマップ画像
/// @param device デバイス
/// @param commandList コマンドリスト
/// @return アップロードされたテクスチャリソース
[[nodiscard]] Microsoft::WRL::ComPtr<ID3D12Resource> UploadTextureData(ID3D12Resource* texture, const DirectX::ScratchImage& mipImages,
   ID3D12Device* device, ID3D12GraphicsCommandList* commandList);
}
}
