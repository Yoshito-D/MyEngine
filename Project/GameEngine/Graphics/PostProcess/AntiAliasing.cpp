#include "GameEngine/pch.h"
#include "GameEngine/Graphics/PostProcess/AntiAliasing.h"
#include "GameEngine/Graphics/Device/ResourceHelper.h"


namespace GameEngine {

/// @brief 輝度ベースのアンチエイリアシングに必要なGPU定数を初期化する。
/// @details 基底クラスへ描画環境を登録してからUPLOADバッファを作成し、既定パラメーターを転送する。
///          この順序によりCreateConstantBufferは有効なGraphicsDeviceを常に参照できる。
/// @param device 定数バッファの作成と描画コマンドの記録に使用するデバイス
/// @param renderTarget ポストプロセス結果を書き込むオフスクリーンターゲット
void AntiAliasing::Initialize(GraphicsDevice* device, OffscreenRenderTarget* renderTarget) {
   PostProcess::Initialize(device, renderTarget);
   CreateConstantBuffer();
   UpdateConstantBuffer();
}

/// @brief 入力画像の輝度差からエッジ方向を推定し、方向性フィルターを適用する。
/// @details 汎用PostProcessルートシグネチャのCBVと入力SRVを解決済みスロットへ束縛し、
///          頂点入力を持たない1回のフルスクリーンパスでFXAA系の平滑化を行う。
/// @param inputSrv 直前のポストプロセス結果、またはシーンカラーのSRV
void AntiAliasing::Apply(D3D12_GPU_DESCRIPTOR_HANDLE inputSrv) {
   if (!GetPipeline() || !GetRootSignature()) return;

   UpdateConstantBuffer();

   DrawFullscreen(inputSrv, constantBuffer_.Get());
}

/// @brief CPUから直接更新するアンチエイリアシング定数バッファを作成し、永続Mapする。
void AntiAliasing::CreateConstantBuffer() {
   constantBuffer_ = ResourceHelper::CreateBufferResource(GetDevice()->GetDevice(), sizeof(AntiAliasingCB));
   constantBuffer_->Map(0, nullptr, reinterpret_cast<void**>(&constantBufferData_));
}

/// @brief 現在のエッジ判定・平滑化パラメーターをHLSLのAntiAliasingParamsへ転送する。
/// @details メンバーの並びをシェーダー側の4つのfloatと一致させ、1レジスター分を一括して更新する。
void AntiAliasing::UpdateConstantBuffer() {
   if (!constantBufferData_) return;

   constantBufferData_->contrastThreshold = contrastThreshold_;
   constantBufferData_->relativeThreshold = relativeThreshold_;
   constantBufferData_->subpixelBlending = subpixelBlending_;
   constantBufferData_->edgeSearchSteps = edgeSearchSteps_;
}


}

namespace GameEngine {

void AntiAliasing::SetContrastThreshold(float threshold) {
   contrastThreshold_ = threshold;
   UpdateConstantBuffer();
}

void AntiAliasing::SetRelativeThreshold(float threshold) {
   relativeThreshold_ = threshold;
   UpdateConstantBuffer();
}

void AntiAliasing::SetSubpixelBlending(float blending) {
   subpixelBlending_ = blending;
   UpdateConstantBuffer();
}

void AntiAliasing::SetEdgeSearchSteps(float steps) {
   edgeSearchSteps_ = steps;
   UpdateConstantBuffer();
}

} // namespace GameEngine
