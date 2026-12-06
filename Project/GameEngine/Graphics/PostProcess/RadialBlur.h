#pragma once

#include "GameEngine/Graphics/PostProcess/PostProcess.h"
#include "GameEngine/Math/Types/Vector2.h"
#include <wrl.h>
#include <d3d12.h>
#include <cstdint>

namespace GameEngine {
struct RadialBlurParams {
   Vector2 center = {0.5f, 0.5f}; ///< 中心点。
   float strength = 0.0f;         ///< 効果を適用する強さ。
   int32_t sampleCount = 15;      ///< 効果の評価に使うテクスチャサンプル数。
};

/// @brief ラジアルブラー効果
class RadialBlur : public PostProcess {
public:
   /// @brief ラジアルブラー用定数バッファ構造体
   struct RadialBlurCB {
      float centerX;       ///< 画面上の効果中心のX座標（正規化UV）。
      float centerY;       ///< 画面上の効果中心のY座標（正規化UV）。
      float strength;      ///< 効果を適用する強さ。
      int32_t sampleCount; ///< 効果の評価に使うテクスチャサンプル数。
   };

   /// @brief 初期化（パイプラインは外部から設定される）
   /// @param device グラフィックスデバイス
   /// @param renderTarget レンダーターゲット
   void Initialize(GraphicsDevice* device, OffscreenRenderTarget* renderTarget) override;

   /// @brief エフェクトを適用
   /// @param inputSrv 入力SRV
   void Apply(D3D12_GPU_DESCRIPTOR_HANDLE inputSrv) override;

   const char* GetEffectName() const override { return "Radial Blur"; }

   /// @brief 放射ブラーの中心・強度・サンプル数をシーン保存用JSONへ変換する。
   /// @return 当該エフェクト固有の設定を含むJSONオブジェクト。
   nlohmann::json SerializeSettings() const override;

   /// @brief 放射ブラーの中心・強度・サンプル数を部分設定JSONから復元し、GPU定数へ反映する。
   /// @param settings エフェクトの設定JSONオブジェクト。未指定・型不正の項目は現在値を使う。
   /// @return JSONオブジェクトを受け付けた場合はtrue。それ以外はfalse。
   bool DeserializeSettings(const nlohmann::json& settings) override;

   void SetParams(const RadialBlurParams& params);

   const RadialBlurParams& GetParams() const { return params_; }

   // パラメータ設定
   void SetBlurStrength(float strength);

   void SetCenter(float x, float y);

   void SetSampleCount(int32_t count);

private:
   friend class PostProcessInspector;
   static RadialBlurParams NormalizeRadialBlurParams(const RadialBlurParams& source);

   static constexpr int32_t kSampleCountMax = 32;
   static constexpr int32_t kSampleCountMin = 2;
   static constexpr float kBlurStrengthMax = 0.1f;
   static constexpr float kBlurStrengthMin = 0.0f;
   static constexpr float kNormalizedCoordinateMax = 1.0f;
   static constexpr float kNormalizedCoordinateMin = 0.0f;
   RadialBlurParams params_; ///< CPU側で保持する効果の設定値。

   Microsoft::WRL::ComPtr<ID3D12Resource> constantBuffer_; ///< この処理の設定をGPUへ渡す所有定数バッファ。
   RadialBlurCB* constantBufferData_ = nullptr; ///< 定数バッファの永続Map先。対応するリソースがメモリを所有する。

   void CreateConstantBuffer();
   void UpdateConstantBuffer();
};
}
