#pragma once

#include "GameEngine/Graphics/PostProcess/PostProcess.h"
#include <chrono>
#include <wrl.h>
#include <d3d12.h>

namespace GameEngine {

/// @brief アニメーションするホワイトノイズの実行時パラメーター。
struct WhiteNoiseParams {

   /// @brief シェーダーの乱数シードに使用する時間。
   float time = 0.0f;

   /// @brief UV空間に配置する手続き的ノイズセルの数。
   float noiseDensity = 320.0f;

   /// @brief 1秒あたりのランダムパターン変更回数。
   float seedChangeRate = 24.0f;

   /// @brief セルをノイズ化するか決める乱数のしきい値。
   float noiseThreshold = 0.94f;

   /// @brief 選択されたノイズセルの強度倍率。
   float noiseIntensity = 0.85f;
};

/// @brief オフスクリーンテクスチャへアニメーションするホワイトノイズを乗算する。
class WhiteNoise : public PostProcess {
public:
   /// @brief ホワイトノイズ用定数バッファーのレイアウト。
   struct WhiteNoiseCB {

      /// @brief シェーダーの乱数シードに使用する時間。
      float time;

      /// @brief UV空間に配置する手続き的ノイズセルの数。
      float noiseDensity;

      /// @brief 1秒あたりのランダムパターン変更回数。
      float seedChangeRate;

      /// @brief セルをノイズ化するか決める乱数のしきい値。
      float noiseThreshold;

      /// @brief 選択されたノイズセルの強度倍率。
      float noiseIntensity;

      /// @brief 定数バッファーのレジスターアライメント用パディング。
      float padding[3];
   };

   /// @brief ホワイトノイズエフェクトで使用するGPUリソースを初期化する。
   /// @param device グラフィックスデバイス。
   /// @param renderTarget オフスクリーンレンダーターゲット。
   void Initialize(GraphicsDevice* device, OffscreenRenderTarget* renderTarget) override;

   /// @brief 指定された入力テクスチャへエフェクトを適用する。
   /// @param inputSrv 入力テクスチャのSRV。
   void Apply(D3D12_GPU_DESCRIPTOR_HANDLE inputSrv) override;

   /// @brief エディター・デバッグ表示名を取得する。
   /// @return エフェクト名。
   const char* GetEffectName() const override { return "White Noise"; }

   /// @brief ノイズ密度・シード更新頻度・しきい値・強度をシーン保存用JSONへ変換する。
   /// @return 当該エフェクト固有の設定を含むJSONオブジェクト。
   /// @details 描画で進行する経過時間は保存しない。
   nlohmann::json SerializeSettings() const override;

   /// @brief ノイズ密度・シード更新頻度・しきい値・強度を部分設定JSONから復元し、GPU定数へ反映する。
   /// @param settings エフェクトの設定JSONオブジェクト。未指定・型不正の項目は現在値を使う。
   /// @return JSONオブジェクトを受け付けた場合はtrue。それ以外はfalse。
   /// @details 経過時間と時計を初期化し、ノイズの時間進行を最初から開始する。
   bool DeserializeSettings(const nlohmann::json& settings) override;

   /// @brief ホワイトノイズの全パラメーターを設定する。
   /// @param params 適用するパラメーター。
   void SetParams(const WhiteNoiseParams& params);

   /// @brief 現在のホワイトノイズパラメーターを取得する。
   /// @return 現在のパラメーター。
   const WhiteNoiseParams& GetParams() const { return params_; }

   /// @brief ホワイトノイズシェーダーへ渡す経過時間を設定する。
   /// @param time 秒単位の時間。
   void SetTime(float time);

   /// @brief ホワイトノイズシェーダーへ渡している経過時間を取得する。
   /// @return 秒単位の時間。
   float GetTime() const { return params_.time; }

   /// @brief 手続き的ノイズの密度を設定する。
   /// @param value UV空間に配置するノイズセル数。
   void SetNoiseDensity(float value);

   /// @brief シードの変更頻度を設定する。
   /// @param value 1秒あたりのランダムパターン変更回数。
   void SetSeedChangeRate(float value);

   /// @brief ノイズセルの選択に使用するしきい値を設定する。
   /// @param value 0.0～1.0のしきい値。
   void SetNoiseThreshold(float value);

   /// @brief ノイズ強度を設定する。
   /// @param value 0.0～1.0の強度倍率。
   void SetNoiseIntensity(float value);

private:
   friend class PostProcessInspector;
   static WhiteNoiseParams NormalizeWhiteNoiseParams(const WhiteNoiseParams& source);

   static constexpr float kNormalizedParameterMax = 1.0f;
   static constexpr float kNormalizedParameterMin = 0.0f;
   static constexpr float kSeedChangeRateMax = 120.0f;
   static constexpr float kSeedChangeRateMin = 0.0f;
   static constexpr float kNoiseDensityMax = 2048.0f;
   static constexpr float kNoiseDensityMin = 1.0f;
   static constexpr float kTimeMin = 0.0f;
   WhiteNoiseParams params_; ///< 現在のホワイトノイズパラメーター。

   Microsoft::WRL::ComPtr<ID3D12Resource> constantBuffer_; ///< この処理の設定をGPUへ渡す所有定数バッファ。
   WhiteNoiseCB* constantBufferData_ = nullptr; ///< 定数バッファの永続Map先。対応するリソースがメモリを所有する。
   std::chrono::steady_clock::time_point previousTime_; ///< 前回の時間計測に使った基準時刻。
   bool hasPreviousTime_ = false;                       ///< 経過時間を求める前回の時刻を取得済みかどうか。

   void CreateConstantBuffer();
   void UpdateConstantBuffer();
   void AdvanceTime();
};
}
