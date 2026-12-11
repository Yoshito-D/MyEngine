#include "GameEngine/pch.h"
#include <algorithm>
#include "GameEngine/Math/Functions/ColorUtils.h"
#include <random>

namespace GameEngine {

Vector4 ConvertUIntToColor(uint32_t color) {
   // パック形式を上位からRGBAの順として、各8bitチャンネルを0～1へ正規化する。
   float r = ((color >> 24) & 0xFF) / 255.0f;
   float g = ((color >> 16) & 0xFF) / 255.0f;
   float b = ((color >> 8) & 0xFF) / 255.0f;
   float a = (color & 0xFF) / 255.0f;
   return Vector4(r, g, b, a);
}

uint32_t LerpRGBAColor(uint32_t colorA, uint32_t colorB, float t) {
   t = std::clamp(t, 0.0f, 1.0f);

   uint8_t rA = (colorA >> 24) & 0xFF;
   uint8_t gA = (colorA >> 16) & 0xFF;
   uint8_t bA = (colorA >> 8) & 0xFF;
   uint8_t aA = colorA & 0xFF;

   uint8_t rB = (colorB >> 24) & 0xFF;
   uint8_t gB = (colorB >> 16) & 0xFF;
   uint8_t bB = (colorB >> 8) & 0xFF;
   uint8_t aB = colorB & 0xFF;

   uint8_t r = static_cast<uint8_t>(rA + (rB - rA) * t);
   uint8_t g = static_cast<uint8_t>(gA + (gB - gA) * t);
   uint8_t b = static_cast<uint8_t>(bA + (bB - bA) * t);
   uint8_t a = static_cast<uint8_t>(aA + (aB - aA) * t);

   return (r << 24) | (g << 16) | (b << 8) | a;
}

uint32_t RandomLerpRGBAColor(uint32_t colorA, uint32_t colorB) {
   static std::mt19937 rng(std::random_device{}());
   std::uniform_real_distribution<float> dist(0.0f, 1.0f);
   // 全チャンネルに同じ係数を使い、2色を結ぶ線分から選ぶ。
   return LerpRGBAColor(colorA, colorB, dist(rng));
}

void HSVtoRGB(float h, float s, float v, uint8_t& outR, uint8_t& outG, uint8_t& outB) {
   // 彩度から色成分幅cを作り、色相60度ごとの区間でRGB成分を並べ替える。
   float c = v * s;
   float x = c * (1.0f - std::fabs(fmod(h / 60.0f, 2.0f) - 1.0f));
   float m = v - c;

   enum Component {
      Zero,
      Chroma,
      Secondary
   };

   const float components[] = {0.0f, c, x};

   struct HueSector {
      float upperDegrees;
      Component red;
      Component green;
      Component blue;
   };

   constexpr HueSector kSectors[] = {
      {60.0f, Chroma, Secondary, Zero},
      {120.0f, Secondary, Chroma, Zero},
      {180.0f, Zero, Chroma, Secondary},
      {240.0f, Zero, Secondary, Chroma},
      {300.0f, Secondary, Zero, Chroma},
   };
   constexpr HueSector kLastSector{360.0f, Chroma, Zero, Secondary};
   const auto sector = std::ranges::find_if(kSectors, [h](const HueSector& entry) { return h < entry.upperDegrees; });
   const auto& order = sector != std::end(kSectors) ? *sector : kLastSector;
   const float r = components[order.red];
   const float g = components[order.green];
   const float b = components[order.blue];

   outR = static_cast<uint8_t>((r + m) * 255.0f);
   outG = static_cast<uint8_t>((g + m) * 255.0f);
   outB = static_cast<uint8_t>((b + m) * 255.0f);
}

uint32_t GetLoopingHueColor(float t, float saturation, float value, uint8_t alpha) {
   // fmodが負値を返す場合も加算して、任意のtを連続な0～1周期へ折り返す。
   t = fmod(t, 1.0f); // 0〜1 にループ

   if (t < 0.0f) {
      t += 1.0f;
   }

   float hue = t * 360.0f; // 色相に変換（0〜360°）

   uint8_t r, g, b;
   HSVtoRGB(hue, saturation, value, r, g, b);

   return (r << 24) | (g << 16) | (b << 8) | alpha;
}

} // namespace GameEngine
