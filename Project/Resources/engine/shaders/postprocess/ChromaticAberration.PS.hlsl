#include "FullscreenTriangle.hlsli"

// 汎用PostProcessルートシグネチャのinputtextureと線形Clampサンプラーを使う。
Texture2D sceneTex : register(t0);
SamplerState samLinear : register(s0);

// C++側のParamsCBと同じ32バイト配置。pixelShiftは画素数で指定し、texSizeでUV量へ変換する。
// texSizeの各成分は除数になるため正値が必須で、現在のC++実装は基準解像度1280x720を渡している。
cbuffer ParamsCB : register(b0) {
   float2 center; // 中心UV
   float pixelShift;          ///< 色収差でRGBの参照位置をずらす量（ピクセル）。
   int32_t useFixedDirection; // 0 or 1
   float2 fixedDirection;     // 固定方向
   float2 texSize;            ///< 色収差のピクセル量をUVへ換算する入力テクスチャ寸法。
};

float4 main(VSOutput input) : SV_TARGET {
   // 固定方向は画面全体で同じ分離量を使う。非ゼロの方向を渡し、長さの影響は正規化で取り除く。
   // 放射状の色収差は、中心から外を向く方向と中心までの距離で周辺ほど分離を強める。
   const bool fixed = useFixedDirection != 0;
   const float2 radialDirection = input.texcoord - center;
   const float2 direction = fixed ? fixedDirection : radialDirection;
   const float amount = fixed ? 1.0f : length(radialDirection);
   const float2 shiftUV = normalize(direction) * (pixelShift / texSize) * amount; // ピクセル→UV変換

   // 緑を基準位置に残し、赤と青を同じ量だけ反対方向から採取すると、輪郭の両側へ対称な色ずれが生じる。
   // アルファは中心サンプルを使い、色収差だけでオブジェクトの透明境界が広がらないようにする。
   float r = sceneTex.Sample(samLinear, input.texcoord + shiftUV).r;
   float g = sceneTex.Sample(samLinear, input.texcoord).g;
   float b = sceneTex.Sample(samLinear, input.texcoord - shiftUV).b;
   float a = sceneTex.Sample(samLinear, input.texcoord).a;

   return float4(r, g, b, a);
}
