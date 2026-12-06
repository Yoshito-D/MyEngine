#pragma once

#include "GameEngine/UI/Text/TextTypes.h"
#include "GameEngine/Graphics/Renderer/Pass/IRenderPass.h"
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>
#include <wrl.h>

namespace GameEngine {

class GraphicsDevice;
class PipelineManager;
class SrvDescriptorAllocation;
} // namespace GameEngine

namespace App {

/// @brief 透視投影する球の描画情報。
struct SphereMapSphere {
   GameEngine::Vector3 center;  ///< カメラ空間における中心（m）。Xは右、Yは下、Zは前方。
   float radius;    ///< 球の半径（m）。
   float emphasis;  ///< 緯線と経線の発光の強調度（0〜1）。
   GameEngine::Vector4 color;   ///< 線形RGBA色。
   GameEngine::Vector3 axisX;   ///< カメラ空間での惑星ローカルX方向。経線の基準となる単位ベクトル。
   GameEngine::Vector3 axisY;   ///< カメラ空間での惑星ローカルY方向。極を指す単位ベクトル。
};

/// @brief 球の発光に重ねる光点の描画情報。
struct SphereMapPoint {
   GameEngine::Vector2 center;  ///< 描画領域の左上からの位置（UIピクセル）。
   float radius;    ///< 描画領域の半幅（UIピクセル）。
   float intensity; ///< 発光の強さ（0〜1）。
   GameEngine::Vector4 color;   ///< 線形RGBA色。
};

/// @brief 球の発光に重ねる立体矢印の描画情報。
struct SphereMapArrow {
   GameEngine::Vector3 center;  ///< カメラ空間での位置（m）。
   GameEngine::Vector3 axisX;   ///< カメラ空間へ変換したローカル右方向の単位ベクトル。
   GameEngine::Vector3 axisY;   ///< カメラ空間へ変換したローカル上方向の単位ベクトル。
   GameEngine::Vector3 axisZ;   ///< カメラ空間へ変換したローカル前方向の単位ベクトル。
   float scale;     ///< 形状の単位寸法に対応する長さ（m）。すべての頂点が近クリップ面より奥に収まるように指定する。
   float intensity; ///< 遮蔽を反映した発光強度（0〜1）。
   GameEngine::Vector4 color;   ///< 線形RGBA色。
};

/// @brief スクリーンUIへ合成する球体マップのフレーム情報。
struct SphereMapFrame {
   std::uint32_t width;       ///< パネル幅（基準UIピクセル）。
   std::uint32_t height;      ///< パネル高（基準UIピクセル）。
   float displayScale = 1.f; ///< 描画結果を画面へ合成するときの縦横共通倍率。
   float margin;             ///< 基準UIの右端・下端からの余白（ピクセル）。
   GameEngine::Vector2 projectionCenter; ///< 光軸が描画領域と交わる位置（UIピクセル）。
   float apertureRadius;     ///< 光軸を中心とした円形表示の半径（UIピクセル）。
   GameEngine::Vector4 apertureColor;    ///< 円周の発光色と強度（線形RGBA）。
   GameEngine::Vector4 backgroundColor;  ///< 円内の背景色と不透明度（線形RGBA）。
   float focalLength;        ///< 透視投影の焦点距離（UIピクセル）。
   float nearDepth;          ///< カメラから手前側のクリップ面までの距離（m）。
   std::vector<SphereMapSphere> spheres; ///< 球の一覧。
   std::vector<SphereMapPoint> points;   ///< 球の発光に重ねる光点。
   std::optional<SphereMapArrow> arrow;  ///< カメラ空間の姿勢から透視投影する立体矢印。
   std::string caption;      ///< マップ下部に中央揃えで表示する文字列。
   GameEngine::TextStyle captionStyle;   ///< 文字設定。位置とピボットは描画領域から求める。

   /// @brief 画面右下から距離文字列の下端中央までの差分（UIピクセル、Yは下向き）を返す。
   GameEngine::Vector2 GetCaptionOffset() const {
      return {-margin - static_cast<float>(width) * displayScale * 0.5f, -margin};
   }
};

/// @brief 専用の色ターゲットに球体マップの発光を加算する。
class SphereMapRenderer final : public GameEngine::IRenderPass {
public:
   /// @brief フレームの提出内容を破棄する。GPU資源は次フレームで再利用する。
   void BeginFrame() override;

   /// @brief 今フレームに描くマップを値で保持する。
   /// @param frame カメラ空間の球、投影設定および配置済みのマーカー。
   void Submit(const SphereMapFrame& frame);

   /// @brief マップを専用画像へ描画し、最終合成用のUIコマンドを追加する。
   void Prepare(GameEngine::Renderer& renderer, GameEngine::FrameContext& context) override;

   /// @brief マップの合成は準備時に登録するUIコマンドに委譲する。
   void Execute(GameEngine::FrameContext&) override {}

   /// @brief Rendererに登録したマップ描画を識別する。
   static constexpr std::string_view kName = "SphereMap";

   /// @brief Rendererから検索するときの識別子を返す。
   std::string_view GetName() const override { return kName; }

   /// @brief マップの合成がポストエフェクト後に行われることを返す。
   GameEngine::RenderPassType GetPassType() const override { return GameEngine::RenderPassType::PostEffect; }

private:
   D3D12_GPU_DESCRIPTOR_HANDLE Render(
      GameEngine::GraphicsDevice& device, const GameEngine::PipelineManager& pipelines, DXGI_FORMAT colorFormat);

   void PrepareTarget(GameEngine::GraphicsDevice& device, DXGI_FORMAT colorFormat);

   SphereMapFrame frame_{};
   bool submitted_ = false;
   std::uint32_t width_ = 0;
   std::uint32_t height_ = 0;
   Microsoft::WRL::ComPtr<ID3D12Resource> color_;
   Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap_;
   std::shared_ptr<GameEngine::SrvDescriptorAllocation> srv_;
   D3D12_GPU_DESCRIPTOR_HANDLE srvHandle_{};
};

} // namespace App
