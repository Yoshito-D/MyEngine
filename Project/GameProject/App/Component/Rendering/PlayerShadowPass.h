#pragma once

#include "GameEngine/Graphics/Renderer/Pass/IRenderPass.h"
#include "GameEngine/Math/VectorMath.h"
#include <cstdint>
#include <d3d12.h>
#include <memory>
#include <string>
#include <vector>
#include <wrl.h>

namespace GameEngine {
class Camera;
class GraphicsDevice;
class Model;
class PipelineState;
class SrvDescriptorAllocation;
} // namespace GameEngine

namespace App {

/// @brief プレイヤーのシルエット影に使用する初期設定。距離の単位はワールド座標と同じ。
/// @note 現在は不透明なプレイヤー1体と、変形しない球形惑星1個を対象とする。
struct PlayerShadowSettings {
   uint32_t maskWidth = 256;      ///< マスク画像の幅
   uint32_t maskHeight = 256;     ///< マスク画像の高さ
   float projectionWidth = 4.0f;  ///< 正射影の横幅。全ポーズが収まる値へ調整する
   float projectionHeight = 4.0f; ///< 正射影の縦幅
   float cameraDistance = 4.0f;   ///< プレイヤーから影用カメラまでの距離
   float nearClip = 0.1f;         ///< 影用カメラの近クリップ距離
   float farClip = 1000.0f;       ///< プレイヤーと地面の両方を含める遠クリップ距離
   float opacity = 0.4f;          ///< 影の濃さ（0～1）
   float receiverRange = 8.0f;    ///< 地表の投影中心から影を許可する範囲
};

/// @brief ゲーム側が毎フレーム渡す影の対象。ポインターは描画完了まで有効な借用参照。
struct PlayerShadowFrameData {
   GameEngine::Model* player = nullptr;   ///< 影を作るモデル
   GameEngine::Model* receiver = nullptr; ///< 影を受ける惑星のモデル
   GameEngine::Camera* camera = nullptr;  ///< 通常シーンと同じカメラ
   GameEngine::Vector3 playerPosition{};  ///< プレイヤーのワールド位置
   GameEngine::Vector3 planetCenter{};    ///< 球形惑星のワールド中心
   float planetRadius = 0.0f; ///< 球形惑星の地表半径
};

/// @brief プレイヤーのマスク生成と惑星への影合成を行う描画パス。
/// @details OpaquePassとTransparentPassの間で実行する。通常描画と同じカメラで更新済みの
/// TransformComponent、専用シェーダー/PSO、実装済みのBindPreservingContents()が必要。
/// @note 単一フレームのGPU完了を待つ現在のRenderer向け。1フレームに1回だけ実行する。
/// パスの破棄はGPU完了後、GraphicsDeviceの破棄前に行う。
class PlayerShadowPass final : public GameEngine::IRenderPass {
public:
   /// @brief 未初期化の描画パスを作る。
   PlayerShadowPass() = default;

   /// @brief GPU完了後に専用資源とSRVスロットを解放する。
   ~PlayerShadowPass() override;

   /// @brief Map済み領域とGPU資源を二重所有しないためコピーを禁止する。
   PlayerShadowPass(const PlayerShadowPass&) = delete;

   /// @brief Map済み領域とGPU資源を二重所有しないためコピー代入を禁止する。
   PlayerShadowPass& operator=(const PlayerShadowPass&) = delete;

   /// @brief マスク画像・専用定数バッファを初期化する。
   /// @param device パスより長く生存するグラフィックスデバイス
   /// @param settings マスク解像度と投影設定
   /// @return 初期化成功時true。不正設定・資源作成失敗・二重初期化時はfalse。
   bool Initialize(GameEngine::GraphicsDevice* device, const PlayerShadowSettings& settings = {});

   /// @brief 今フレームの影対象を保存する。ゲーム側から毎フレーム呼ぶ。
   /// @param frameData 描画完了まで有効な対象と位置情報
   void SetFrameData(const PlayerShadowFrameData& frameData);

   /// @brief 保存した借用参照を破棄し、影対象なしへ戻す。
   void ClearFrameData();

   /// @brief 前フレームから持ち越した影対象の参照を解除する。
   void BeginFrame() override { ClearFrameData(); }

   /// @brief マスク生成と影合成を実行し、成功・失敗のどちらでも今フレームの参照を解除する。
   /// @param ctx 通常描画と共有するフレームコンテキスト
   void Execute(GameEngine::FrameContext& ctx) override;

   /// @brief デバッグ表示でこのレンダーパスを識別する名前を返す。
   /// @return 「PlayerShadowPass」を表す固定文字列。
   std::string_view GetName() const override { return kName; }

   /// @brief ゲーム側が登録済みの影パスを検索するための名前。
   static constexpr std::string_view kName = "PlayerShadowPass";

   /// @brief 不透明シーンへの追加描画として分類する。実行順はRendererの登録順で決まる。
   GameEngine::RenderPassType GetPassType() const override { return GameEngine::RenderPassType::Opaque; }

   /// @brief デバッグ表示用のマスクSRVを返す。初回のマスク描画前は未定義画像を読ませないためptrが0。
   D3D12_GPU_DESCRIPTOR_HANDLE GetMaskSrvHandleGpu() const;

private:
   // PlayerShadow.hlsliと同じ配列順・サイズ。CBVの確保サイズは別途256バイトへ切り上げる。
   struct MaskConstants {
      GameEngine::Matrix4x4 playerShadowWVP{}; ///< プレイヤー頂点を影マスクのクリップ空間へ移す行列。
   };

   struct ProjectConstants {
      GameEngine::Matrix4x4 worldViewProjection{};   ///< ローカル頂点を画面のクリップ空間へ移す合成行列。
      GameEngine::Matrix4x4 world{};                 ///< ローカル頂点をワールド座標系へ移す変換行列。
      GameEngine::Matrix4x4 worldInverseTranspose{}; ///< ワールド行列の逆行列の転置行列。
      GameEngine::Matrix4x4 shadowViewProjection{};  ///< ワールド位置を影マスクの投影空間へ移す行列。
   };

   struct ShadowParameters {
      GameEngine::Vector4 shadowUpAndOpacity{};     // xyz: 惑星の外向き、w: 濃さ
      GameEngine::Vector4 groundPositionAndRange{}; // xyz: 投影中心、w: 受け面の許可範囲
   };

   static_assert(sizeof(MaskConstants) == 64);
   static_assert(sizeof(ProjectConstants) == 256);
   static_assert(sizeof(ShadowParameters) == 32);

   // 事前に描画可能性を検証し、RTV変更後はGPUへの設定とDrawだけを行う。
   struct DrawGeometry {
      D3D12_VERTEX_BUFFER_VIEW vertexView{}; ///< 描画対象の頂点バッファビュー。
      D3D12_INDEX_BUFFER_VIEW indexView{};   ///< 描画対象のインデックスバッファビュー。
      UINT indexCount = 0;                   ///< 描画に使用する頂点参照番号の数。
      size_t meshIndex = 0;                  ///< メッシュID。
   };

   struct ShadowBindings {
      const GameEngine::PipelineState* maskPipeline = nullptr;    ///< 影マスクを描くパイプラインへの非所有参照。
      const GameEngine::PipelineState* projectPipeline = nullptr; ///< 影を地表へ合成するパイプラインへの非所有参照。
      UINT maskConstants = 0;                         ///< 影マスク用定数バッファのルートスロット番号。
      UINT projectConstants = 0;                      ///< 影投影用定数バッファのルートスロット番号。
      UINT parameters = 0;                            ///< 影の共通パラメーターを設定するルートスロット番号。
      UINT maskTexture = 0;                           ///< 影マスクSRVを設定するルートスロット番号。
   };

   /// @brief 初期化失敗時またはGPU完了後に専用資源を破棄する。
   void ReleaseResources();

   /// @brief 同じ失敗が続く場合のログ重複を抑制し、falseを返す。
   bool ReportFailure(const std::string& reason);

   /// @brief GPU状態を変更する前に専用PSOと各Root indexを解決する。
   bool PrepareBindings(GameEngine::FrameContext& ctx);

   /// @brief プリミティブまたはアセットの描画情報を収集・検証する。
   bool CollectGeometry(GameEngine::Model* model, std::vector<DrawGeometry>& geometry);

   /// @brief 検証済みの頂点・インデックスを設定し、全サブメッシュを描く。
   void DrawGeometryList(const std::vector<DrawGeometry>& geometry);

   /// @brief 黒でクリアするRGBA8テクスチャとRTV/SRVを確保する。
   bool CreateMaskResources();

   /// @brief 通常描画の行列を上書きしない専用定数バッファを確保する。
   bool CreateConstantBuffers();

   /// @brief 対象・有限値・半径・投影設定が描画に使用できるか確認する。
   bool ValidateFrameData() const;

   /// @brief 重力方向、地表位置、連続した接線方向と正射影行列を求める。
   bool UpdateShadowProjection();

   /// @brief 今フレームのスキニング済み頂点をマスク描画から参照可能にする。
   bool PreparePlayerVertices(GameEngine::FrameContext& ctx);

   /// @brief CPU側の行列と影設定を各GPU定数バッファへ転送する。
   bool UpdateConstantBuffers();

   /// @brief マスクを黒でクリアし、全サブメッシュのシルエットを描画する。
   void DrawPlayerMask(GameEngine::FrameContext& ctx);

   /// @brief シーンの色・深度を保持して描画先、ビューポート、シザーを戻す。
   void RestoreSceneTarget(GameEngine::FrameContext& ctx);

   /// @brief 通常シーンと同じ惑星メッシュに、深度EQUAL・深度書込なしで影を合成する。
   void DrawReceiverShadow(GameEngine::FrameContext& ctx);

   GameEngine::GraphicsDevice* device_ = nullptr;           ///< GPUリソースや描画コマンドの生成に使うデバイスへの参照。
   PlayerShadowSettings settings_{};            ///< この処理に適用する設定値。
   PlayerShadowFrameData frameData_{};          ///< このフレームに適用する描画対象と投影条件。
   bool initialized_ = false;                   ///< 初期化が完了し、対応する終了処理が必要かどうか。
   bool hasFrameData_ = false;                  ///< 現在フレームで有効な影描画要求を受理したかどうか。
   bool maskReady_ = false;                     ///< 現在フレームで影マスクの描画を完了したかどうか。
   std::string lastFailure_;                    ///< 同じエラーの再出力を防ぐ直近の失敗理由。
   std::vector<DrawGeometry> playerGeometry_;   ///< 影マスクへ描くプレイヤーのサブメッシュ情報。
   std::vector<DrawGeometry> receiverGeometry_; ///< 影を受け取る地表モデルのサブメッシュ情報。
   ShadowBindings bindings_{};                  ///< モデル描画に必要なリソースのバインド契約。

   GameEngine::Vector3 shadowUp_{};                          ///< 影カメラの向きを安定させる上方向。
   GameEngine::Vector3 groundPosition_{};                    ///< プレイヤー直下の地表上にある影の投影中心。
   GameEngine::Vector3 previousTangentUp_{0.0f, 0.0f, 1.0f}; ///< 影カメラの急反転を防ぐ前フレームの接線方向。
   GameEngine::Matrix4x4 shadowViewProjection_{};            ///< ワールド位置を影マスクの投影空間へ移す行列。

   Microsoft::WRL::ComPtr<ID3D12Resource> maskTexture_;         ///< マスクとして参照するテクスチャへの非所有参照。
   Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> maskRtvHeap_;   ///< 影マスク描画先のRTVを格納する所有ヒープ。
   std::shared_ptr<GameEngine::SrvDescriptorAllocation> maskSrvAllocation_; ///< 影マスクを読み出すSRVスロットの共有所有権。
   D3D12_CPU_DESCRIPTOR_HANDLE maskRtvHandle_{};                ///< 影マスクを描画先へ設定するRTVのCPUハンドル。
   D3D12_GPU_DESCRIPTOR_HANDLE maskSrvHandle_{};                ///< 影マスクをシェーダーから読むSRVのGPUハンドル。
   /// @brief 影またはマスク画像の現在のリソース遷移状態。
   D3D12_RESOURCE_STATES maskState_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;

   Microsoft::WRL::ComPtr<ID3D12Resource> maskConstantBuffer_;    ///< プレイヤー影マスク描画の定数を保持するバッファ。
   Microsoft::WRL::ComPtr<ID3D12Resource> projectConstantBuffer_; ///< プレイヤー影投影の定数を保持するバッファ。
   /// @brief 影の不透明度などをGPUへ渡す所有定数バッファ。
   Microsoft::WRL::ComPtr<ID3D12Resource> parameterConstantBuffer_;
   MaskConstants* mappedMaskConstants_ = nullptr;       ///< 影マスク定数バッファの永続Map先。
   ProjectConstants* mappedProjectConstants_ = nullptr; ///< 影投影定数バッファの永続Map先。
   ShadowParameters* mappedParameters_ = nullptr;       ///< 影の共通パラメーターバッファの永続Map先。
};

} // namespace App
