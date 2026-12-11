struct PixelShaderInput {
   float4 position : SV_POSITION;      ///< ラスタライズ後の画面位置と深度。
   float2 texCoord : TEXCOORD0;        ///< テクスチャ座標。
   float4 color : COLOR0;              ///< 表示色のRGBA成分。
   float4 atlasParameters : TEXCOORD1;    ///< xyは寸法、zは距離範囲または枠幅、wは描画種別。
   nointerpolation uint2 maskRange : TEXCOORD2; ///< キー枠のマスクを参照する先頭と終端。
};

struct KeycapMaskGlyph {
   float2 position;        ///< キー枠の左上から見たグリフの位置（ピクセル）。
   float2 inverseSize;     ///< グリフの表示寸法の逆数。
   float2 uvMin;           ///< グリフ画像の左上を参照する正規化UV。
   float2 uvSize;          ///< グリフ画像の幅と高さに対応する正規化UV差分。
   float4 atlasParameters; ///< xyはアトラス寸法、zは距離範囲、wはアトラス形式。
};

Texture2D<float4> gFontAtlas : register(t0);
StructuredBuffer<KeycapMaskGlyph> gKeycapMask : register(t1);
SamplerState gFontSampler : register(s0);
SamplerState gImageSampler : register(s1);

float Median(float red, float green, float blue) {
   return max(min(red, green), min(max(red, green), blue));
}

float GlyphCoverage(float2 uv, float2 uvDelta, float4 atlasParameters) {
   const float4 atlasSample = gFontAtlas.SampleLevel(gFontSampler, uv, 0.0f);

   if (atlasParameters.w < 1.0f) {
      return atlasSample.r;
   }

   const float signedDistance = Median(atlasSample.r, atlasSample.g, atlasSample.b);
   const float2 atlasSize = max(atlasParameters.xy, float2(1.0f, 1.0f));
   const float2 unitRange = atlasParameters.z / atlasSize;
   const float2 screenTextureSize = 1.0f / max(uvDelta, float2(1.0e-6f, 1.0e-6f));
   const float screenPixelRange = max(0.5f * dot(unitRange, screenTextureSize), 1.0f);
   return saturate(screenPixelRange * (signedDistance - 0.5f) + 0.5f);
}

float KeycapLabelCoverage(uint2 range, float2 position, float2 pixelDelta) {
   float coverage = 0.0f;

   // 同じ枠でグリフが接していても塗りを重ねず、文字の輪郭を一つのマスクとして扱う。
   for (uint index = range.x; index < range.y; ++index) {
      const KeycapMaskGlyph glyph = gKeycapMask[index];
      const float2 coordinate = (position - glyph.position) * glyph.inverseSize;

      if (all(coordinate >= 0.0f) && all(coordinate <= 1.0f)) {
         const float2 uv = glyph.uvMin + coordinate * glyph.uvSize;
         const float2 uvDelta = pixelDelta * glyph.inverseSize * glyph.uvSize;
         coverage = max(coverage, GlyphCoverage(uv, uvDelta, glyph.atlasParameters));
      }
   }

   return coverage;
}

float4 main(PixelShaderInput input) : SV_TARGET0 {
   // CPU側TextAtlasTypeと同じ描画種別。各種別の直後に0から1の反転率を加える。
   const float kKeycapAtlasType = 5.0f;
   const float kKeycapAtlasTypeStride = 2.0f;
   const float kGamepadStickAtlasType = 9.0f;
   const float kLeftShoulderAtlasType = 11.0f;
   const float kRightShoulderAtlasType = 13.0f;

   if (input.atlasParameters.w >= kKeycapAtlasType) {
      const float typeIndex = floor((input.atlasParameters.w - kKeycapAtlasType) / kKeycapAtlasTypeStride);
      const float atlasType = kKeycapAtlasType + typeIndex * kKeycapAtlasTypeStride;
      const bool shoulder = atlasType == kLeftShoulderAtlasType || atlasType == kRightShoulderAtlasType;
      const float2 size = input.atlasParameters.xy;
      const float border = input.atlasParameters.z;
      const float2 centered = (input.texCoord - 0.5f) * size;
      float distance = length(centered) - 0.5f * size.x;

      if (atlasType == kKeycapAtlasType || shoulder) {
         // 肩ボタンは手前から見た外側だけ丸みを強め、左右の輪郭を鏡写しにする。
         const float kKeyCornerRatio = 0.15f;
         const float kShoulderInnerCornerRatio = 0.17f;
         const float kShoulderOuterCornerRatio = 0.36f;
         const bool outside = (centered.x < 0.0f) == (atlasType == kLeftShoulderAtlasType);
         const float cornerRatio = shoulder
            ? (outside ? kShoulderOuterCornerRatio : kShoulderInnerCornerRatio)
            : kKeyCornerRatio;
         const float radius = cornerRatio * min(size.x, size.y);
         const float2 q = abs(centered) - size * 0.5f + radius;
         distance = length(max(q, 0.0f)) + min(max(q.x, q.y), 0.0f) - radius;
      }

      const float edge = max(fwidth(distance), 1.0e-6f);
      const float outer = saturate(-distance / edge);
      const float inner = saturate((-distance - border) / edge);
      float ring = 0.0f;

      if (atlasType == kGamepadStickAtlasType) {
         const float kRingInset = 2.05f;
         const float kRingWidth = 0.8f;
         ring = saturate((-distance - kRingInset * border) / edge) -
            saturate((-distance - (kRingInset + kRingWidth) * border) / edge);
      }
      const float2 position = input.texCoord * size;
      const float label = KeycapLabelCoverage(input.maskRange, position, fwidth(position));

      // 通常時は枠と文字、反転時は塗りから文字の形を抜き、同じ色のカバレッジだけを補間する。
      const float inversion = saturate(input.atlasParameters.w - atlasType);
      const float normal = max(outer - inner + ring, label);
      const float pressed = outer - max(inner * label, ring);
      const float coverage = lerp(normal, pressed, inversion);
      return float4(input.color.rgb, input.color.a * coverage);
   }

   // 通常画像・円も同じ頂点と描画順で扱い、フォントの距離場評価と区別する。
   const float kSolidCircleAtlasType = 4.0f;
   if (input.atlasParameters.w >= kSolidCircleAtlasType) {
      const float distance = length(input.texCoord * 2.0f - 1.0f);
      const float coverage = saturate((1.0f - distance) / max(fwidth(distance), 1.0e-6f));
      return float4(input.color.rgb, input.color.a * coverage);
   }

   const float kColorTextureAtlasType = 3.0f;
   if (input.atlasParameters.w >= kColorTextureAtlasType) {
      return gFontAtlas.Sample(gImageSampler, input.texCoord) * input.color;
   }

   const float coverage = GlyphCoverage(input.texCoord, fwidth(input.texCoord), input.atlasParameters);
   float4 outputColor = input.color;
   outputColor.a *= coverage;

   if (outputColor.a <= 0.001f) {
      discard;
   }

   return outputColor;
}
