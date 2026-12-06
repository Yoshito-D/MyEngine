#pragma once

#include "GameEngine/Window/Window.h"
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl.h>
#include <wrl/wrappers/corewrappers.h>
#include <vector>
#include <memory>
#include <chrono>
#include <queue>

namespace DirectX {
class ScratchImage;
}

namespace GameEngine {
class GraphicsDevice;

/// @brief 最後の所有者が破棄された時にSRV/UAVスロットを返却する共有所有権
/// @note GraphicsDeviceより先に破棄し、GPUが参照していないフレーム境界で解放する
class SrvDescriptorAllocation final {
public:
   /// @brief デバイスからSRV/UAVスロットを確保し、共有所有権を返す。
   /// @param device スロットの確保元。返却が終わるまで生存させる。
   /// @throws std::overflow_error ヒープに空きがない場合。
   static std::shared_ptr<SrvDescriptorAllocation> Allocate(GraphicsDevice& device);

   /// @brief 所有するスロットを返却する
   ~SrvDescriptorAllocation();

   /// @brief ヒープ内のインデックスを取得する
   UINT GetIndex() const { return index_; }

   /// @brief スロット所有権の共有にはshared_ptrを使用し、実体のコピーを禁止する
   SrvDescriptorAllocation(const SrvDescriptorAllocation&) = delete;

   /// @brief スロット所有権を実体間で代入することを禁止する
   SrvDescriptorAllocation& operator=(const SrvDescriptorAllocation&) = delete;

private:
   explicit SrvDescriptorAllocation(UINT index) : index_(index) {}

   GraphicsDevice* device_ = nullptr; ///< GPUリソースや描画コマンドの生成に使うデバイスへの参照。
   UINT index_;                       ///< ヒープ内のインデックス。
};

/// @brief グラフィックスデバイスクラス
class GraphicsDevice {
public:
   /// @brief 未接続・未確保の状態を構築する。
   GraphicsDevice() = default;

   /// @brief 所有者への接続やGPU実行状態を別の実体へ複製することを禁止する。
   GraphicsDevice(const GraphicsDevice&) = delete;

   /// @brief 所有境界を迂回するコピー代入を禁止する。
   GraphicsDevice& operator=(const GraphicsDevice&) = delete;

   template <typename T> using ComPtr = Microsoft::WRL::ComPtr<T>;

   /// @brief デバイスなどの初期化
   /// @param window ウィンドウ
   /// @param backBufferWidth ウィンドウの幅
   /// @param backBufferHeight ウィンドウの高さ
   /// @param enableDebugLayer デバッグレイヤーの有無
   void Initialize(Window* window, int32_t backBufferWidth = Window::kWindowWidth,
      int32_t backBufferHeight = Window::kWindowHeight, bool enableDebugLayer = true);

   /// @brief 注入されたデバイス（例: WARP）でオフスクリーン描画用のコマンドとデスクリプターを初期化する。
   /// @param device このインスタンスが保持する既存のD3D12デバイス。ウィンドウやスワップチェーンは作成しない。
   void InitializeOffscreen(ID3D12Device* device);

   /// @brief ループ開始時の処理
   void PreDraw();

   /// @brief ループ終了時の処理
   void PostDraw();

   /// @brief 送信済みの描画コマンドが完了するまで待つ。送信前のコマンドリストは実行しない。
   /// @details デバイスが失われた場合や、同期処理に失敗した場合は例外を送出する。
   void WaitForIdle();

   /// @brief デバイスと関連資源を解放する。
   void Finalize();

   /// @brief デバイスを取得
   /// @return デバイス
   ID3D12Device* GetDevice() const { return device_.Get(); }

   /// @brief コマンドリストを取得
   /// @return コマンドリスト
   ID3D12GraphicsCommandList* GetCommandList() const { return commandList_.Get(); }

   /// @brief スワップチェーンを取得
   /// @return スワップチェーン
   IDXGISwapChain4* GetSwapChain() const { return swapChain_.Get(); }

   /// @brief SRVヒープを取得
   /// @return SRVヒープ
   ID3D12DescriptorHeap* GetSrvHeap() const { return srvHeap_.Get(); }

   /// @brief RTVヒープを取得
   /// @return RTVヒープ
   ID3D12DescriptorHeap* GetRtvHeap() const { return rtvHeap_.Get(); }

   /// @brief DSVヒープを取得
   /// @return DSVヒープ
   ID3D12DescriptorHeap* GetDsvHeap() const { return dsvHeap_.Get(); }

   /// @brief 深度バッファのSRVハンドル（GPU）を取得
   /// @return 深度バッファSRVハンドル
   D3D12_GPU_DESCRIPTOR_HANDLE GetDepthSrvHandleGpu() const { return depthSrvHandleGpu_; }

   /// @brief 深度バッファリソースを取得する
   /// @return 深度バッファリソース。未初期化の場合はnullptr
   ID3D12Resource* GetDepthBufferResource() const { return depthBuffer_.Get(); }

   /// @brief 深度バッファをシェーダーリソースとして読める状態に遷移
   void TransitionDepthStencilToShaderResource();

   /// @brief 深度バッファを書き込み可能なDSV状態に遷移
   void TransitionDepthStencilToWrite();

   /// @brief 深度バッファをコピー元として読める状態に遷移する
   void TransitionDepthStencilToCopySource();

   /// @brief テクスチャへの転送を記録し、転送元と転送先をGPUの完了まで保持する。
   /// @param texture COPY_DEST状態の転送先。
   /// @param image 転送先と同じ形式・寸法の画像。CPU側のデータは呼び出し中にコピーする。
   void RecordTextureUpload(ID3D12Resource* texture, const DirectX::ScratchImage& image);

   /// @brief コマンドリストを実行し、完了を待機
   /// @details コマンドリストを実行し、GPUが完了するまで待機
   void ExecuteCommandListAndWait();

   /// @brief SRVインデックスをインクリメント（フリーリスト使用時はpopのみ）
   void IncrementSrvIndex();

   /// @brief 次のSRVインデックスを取得（フリーリストがあればそちらを優先）
   /// @return 次のSRVインデックス
   /// @throws std::overflow_error ヒープに空きがない場合
   UINT GetNextSrvIndex() const;

   /// @brief SRV/UAVスロットを確保し、コピー可能な共有所有権を返す
   /// @return スロット所有権。破棄するとスロットを再利用できる
   /// @throws std::overflow_error ヒープに空きがない場合
   std::shared_ptr<SrvDescriptorAllocation> AllocateSrvDescriptor();

   /// @brief 使い終わったSRVインデックスをフリーリストに返却
   /// @param index 返却するインデックス
   void ReleaseSrvIndex(UINT index);

   /// @brief CBV/SRV/UAVのデスクリプタサイズを取得
   /// @return CBV/SRV/UAVのデスクリプタサイズ
   uint32_t GetCbvSrvUavDescriptorSize() const { return cbvSrvUavDescriptorSize_; };

   /// @brief RTVのデスクリプタサイズを取得
   /// @return RTVのデスクリプタサイズ
   uint32_t GetRtvDescriptorSize() const { return rtvDescriptorSize_; };

   /// @brief DSVのデスクリプタサイズを取得
   /// @return DSVのデスクリプタサイズ
   uint32_t GetDsvDescriptorSize() const { return dsvDescriptorSize_; };

   /// @brief RTVフォーマットを取得
   /// @return RTVフォーマット
   DXGI_FORMAT GetRTVFormat() const { return rtvFormat_; }

   /// @brief フルスクリーンを切り替える
   void ToggleFullscreen();

   /// @brief ウィンドウサイズにバックバッファサイズを同期する
   void SyncBackBufferSizeToWindow();

   /// @brief 現在のバックバッファ幅を取得
   uint32_t GetBackBufferWidth() const { return static_cast<uint32_t>(backBufferWidth_); }

   /// @brief 現在のバックバッファ高さを取得
   uint32_t GetBackBufferHeight() const { return static_cast<uint32_t>(backBufferHeight_); }

private:
   Window* window_ = nullptr; ///< 描画と入力の対象となるウィンドウ。

   Microsoft::WRL::ComPtr<IDXGIFactory7> dxgiFactory_ = nullptr; ///< アダプター列挙とスワップチェーン生成に使う所有DXGIファクトリ。
   Microsoft::WRL::ComPtr<ID3D12Device> device_ = nullptr;       ///< GPUリソースや描画コマンドの生成に使うデバイスへの参照。
   /// @brief 現在フレームのGPU処理を記録する所有コマンドリスト。
   Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> commandList_ = nullptr;
   /// @brief GPUコマンド記録用メモリを保持する所有アロケーター。
   Microsoft::WRL::ComPtr<ID3D12CommandAllocator> commandAllocator_ = nullptr;
   Microsoft::WRL::ComPtr<ID3D12CommandQueue> commandQueue_ = nullptr;  ///< 記録済みコマンドをGPUへ投入する所有キュー。
   Microsoft::WRL::ComPtr<IDXGISwapChain4> swapChain_ = nullptr;        ///< 表示用バックバッファを切り替える所有スワップチェーン。
   std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> backBuffers_;    ///< スワップチェーンから取得した表示用バックバッファ。
   Microsoft::WRL::ComPtr<ID3D12Resource> depthBuffer_ = nullptr;       ///< 描画先の深度を保持するバッファ。
   Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap_ = nullptr;     ///< 描画先ビューを格納する所有ディスクリプタヒープ。
   Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> dsvHeap_ = nullptr;     ///< 深度ステンシルビューを格納する所有ディスクリプタヒープ。
   Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvHeap_ = nullptr;     ///< シェーダー可視のCBV・SRV・UAVを格納する所有ヒープ。
   D3D12_CPU_DESCRIPTOR_HANDLE depthSrvHandleCpu_ = {}; ///< 描画先の深度を登録するSRVのCPU側ハンドル。
   D3D12_GPU_DESCRIPTOR_HANDLE depthSrvHandleGpu_ = {}; ///< 深度バッファのSRVハンドル（GPU）。
   Microsoft::WRL::ComPtr<ID3D12Fence> fence_ = nullptr;                ///< GPU処理の完了をCPU側から確認する所有同期オブジェクト。
   UINT64 fenceValue_ = 0;                              ///< 最後にGPUへ完了通知を要求したフェンス値。
   Microsoft::WRL::Wrappers::Event fenceEvent_;         ///< フェンスの完了をCPUへ通知する所有イベント。
   struct TextureUpload {
      ComPtr<ID3D12Resource> texture;
      ComPtr<ID3D12Resource> intermediate;
   };
   std::vector<TextureUpload> pendingTextureUploads_; ///< 記録中または送信済みの転送が参照する資源。
   bool commandsInFlight_ = false;                     ///< 送信後に完了をまだ確認していないコマンドがあるか。
   int32_t backBufferWidth_ = 0;                        ///< 表示用バックバッファの横幅（ピクセル）。
   int32_t backBufferHeight_ = 0;                       ///< 表示用バックバッファの高さ（ピクセル）。
   uint32_t cbvSrvUavDescriptorSize_ = 0;                ///< CBV/SRV/UAVのデスクリプタサイズ。
   uint32_t rtvDescriptorSize_ = 0;                      ///< RTVのデスクリプタサイズ。
   uint32_t dsvDescriptorSize_ = 0;                      ///< DSVのデスクリプタサイズ。
   UINT nextSrvIndex_ = 0;                              ///< 共有ヒープの未使用領域から次に割り当てる番号。
   UINT depthSrvIndex_ = static_cast<UINT>(-1);         ///< 深度テクスチャの読み出し用に確保したSRV番号。
   /// @brief 深度バッファの現在のリソース遷移状態。
   D3D12_RESOURCE_STATES depthBufferState_ = D3D12_RESOURCE_STATE_DEPTH_WRITE;
   std::queue<UINT> freeSrvIndices_; ///< 解放済みで再利用できるディスクリプタ番号のキュー。

   UINT rtvCount_ = 4;                                  ///< RTVヒープに確保するビュー数。
   DXGI_FORMAT rtvFormat_ = DXGI_FORMAT_R8G8B8A8_UNORM; ///< RTVフォーマット。

   std::chrono::steady_clock::time_point reference_; ///< フレームレート制御で前回のフレーム完了を記録した基準時刻。

private:
   /// @brief デバッグレイヤーを有効
   void EnableDebugLayer();

   /// @brief DXGIデバイスの初期化
   /// @param enableDebugLayer デバッグレイヤーを有効にするかどうか
   void InitializeDXGIDevice(bool enableDebugLayer = true);

   /// @brief コマンドアロケータ、コマンドリスト、コマンドキューの初期化
   void InitializeCommand();

   /// @brief スワップチェーンの作成
   void CreateSwapChain();

   /// @brief レンダーターゲットビューの作成
   void CreateRenderTargetViews();

   /// @brief 深度ステンシルビューの作成
   void CreateDepthStencilViews();

   /// @brief SRVヒープの作成
   void CreateSRVHeap();

   /// @brief フェンスと完了通知イベントを生成する。
   void CreateFence();

   /// @brief 記録済みコマンドを閉じてGPUへ送信する。
   void SubmitCommandList();

   /// @brief 完了を確認したコマンド資源を次の記録へ再初期化する。
   void ResetCommandList();

   /// @brief 固定FPSの初期化
   void InitializeFixFPS();

   /// @brief 固定FPSの更新
   void UpdateFixFPS();

   /// @brief コマンドリストを実行し、完了を待機
   Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> CreateDescriptorHeap(
      ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE heapType, UINT numDescriptors, bool shaderVisible);

   /// @brief スワップチェーン関連リソースを指定サイズへリサイズ
   void ResizeSwapChainResources(uint32_t width, uint32_t height);
};
}
