#include "SphereMap.hlsli"

static const float kPi = 3.14159265f;
static const float kLatitudeIntervals = 10.0f;
static const float kMeridianCount = 20.0f;
static const float kWireHalfWidth = 0.40f;     // 線の芯の半幅（UIピクセル）。
static const float kWireGlowReach = 1.65f;     // 線から広がる光の幅（UIピクセル）。
static const float kBackWireIntensity = 0.34f; // 裏側の線の明るさ。手前の線との明暗差で奥行きを示す。
static const float kRimGlowReach = 4.0f; // 円周の周りに光が広がる幅（UIピクセル）。

float Glow(float distancePixels) {
   // 線から離れるほど光を弱める。
   return exp2(-0.24f * distancePixels * distancePixels);
}

float WireLight(float lineDistance, float emphasis) {
   const float core = 1.0f - smoothstep(0.06f, kWireHalfWidth, lineDistance);
   const float halo = Glow(lineDistance) * (1.0f - smoothstep(kWireHalfWidth, kWireGlowReach, lineDistance));
   return core * lerp(0.64f, 0.92f, emphasis) + halo * lerp(0.14f, 0.52f, emphasis);
}

float SphereWires(float3 normal, float samples, float emphasis) {
   const float latitude = asin(clamp(normal.y, -1.0f, 1.0f));
   const float latitudePhase = latitude * (kLatitudeIntervals / kPi);
   const float latitudeRate = length(float2(ddx(latitudePhase), ddy(latitudePhase))) * samples;
   const float latitudeDistance = abs(latitudePhase - round(latitudePhase)) / max(latitudeRate, 0.002f);
   const float latitudeLight = WireLight(latitudeDistance, emphasis) *
      (1.0f - smoothstep(0.55f, 1.15f, latitudeRate));

   const float2 equator = normal.xz;
   const float meridianStep = 2.0f * kPi / kMeridianCount;
   const float longitude = atan2(equator.y, equator.x + 1.0e-6f);
   const float meridian = round(longitude / meridianStep) * meridianStep;
   const float2 planeNormal = float2(-sin(meridian), cos(meridian));
   // 経線を通る平面への距離を使い、経度が定まらない極でも全経線を連続して合流させる。
   const float2 meridianGradient = float2(dot(planeNormal, ddx(equator)), dot(planeNormal, ddy(equator)));
   const float meridianDistance = abs(dot(planeNormal, equator)) / max(length(meridianGradient) * samples, 1.0e-5f);
   return max(latitudeLight, WireLight(meridianDistance, emphasis));
}

float3 ArrowLight(MapVertex input) {
   // ローカルの+Zが先端を指す。左右の翼より後端中央を前へ寄せて切り欠きを作る。
   // 全頂点は原点からの距離を1以下に収め、CPU側の投影範囲に収まるようにする。
   static const float3 kVertices[] = {
      float3(0.0f, 0.0f, 0.94f),
      float3(-0.65f, 0.0f, -0.56f),
      float3(0.65f, 0.0f, -0.56f),
      float3(0.0f, 0.0f, -0.14f),
      float3(0.0f, 0.48f, 0.06f),
      float3(0.0f, -0.29f, 0.02f),
   };
   static const uint kFaceCount = 8;
   static const uint3 kFaces[kFaceCount] = {
      uint3(0, 4, 1), uint3(0, 2, 4), uint3(1, 4, 3), uint3(3, 4, 2),
      uint3(0, 1, 5), uint3(0, 5, 2), uint3(1, 3, 5), uint3(3, 2, 5),
   };
   static const float3 kLightDirection = normalize(float3(-0.45f, -0.60f, -0.66f));
   static const float kAmbientLight = 0.45f;
   static const float kParallelEpsilon = 1.0e-6f;

   const float3x3 viewToArrow = float3x3(input.axisX.xyz, input.axisY.xyz, input.arrowAxisZAndScale.xyz);
   const float inverseScale = rcp(input.arrowAxisZAndScale.w);
   const float3 origin = mul(viewToArrow, -input.sphere.xyz) * inverseScale;
   const float3 ray = mul(viewToArrow, float3(input.local, 1.0f));
   const float3 light = mul(viewToArrow, kLightDirection);
   float nearest = input.sphere.z * inverseScale + 1.0f;
   float surfaceLight = 0.0f;

   // 切り欠きの両側は斜めから見ると重なるため、視線と最初に交わる面だけを発光させる。
   [unroll]
   for (uint index = 0; index < kFaceCount; ++index) {
      const uint3 face = kFaces[index];
      const float3 a = kVertices[face.x];
      const float3 ab = kVertices[face.y] - a;
      const float3 ac = kVertices[face.z] - a;
      const float3 across = cross(ray, ac);
      const float determinant = dot(ab, across);

      if (determinant <= kParallelEpsilon) {
         continue;
      }

      const float3 fromA = origin - a;
      const float3 acrossAb = cross(fromA, ab);
      const float u = dot(fromA, across);
      const float v = dot(ray, acrossAb);
      const float distance = dot(ac, acrossAb) / determinant;

      if (u >= 0.0f && v >= 0.0f && u + v <= determinant && distance >= 0.0f && distance < nearest) {
         nearest = distance;
         const float diffuse = saturate(dot(normalize(cross(ab, ac)), light));
         surfaceLight = lerp(kAmbientLight, 1.0f, diffuse);
      }
   }

   return input.tint.rgb * surfaceLight;
}

float4 main(MapVertex input) : SV_Target0 {
   const float samples = input.axisY.w;
   const float2 fromMapCenter = input.position.xy / samples - input.aperture.xy;
   const float apertureEdge = input.aperture.z - length(fromMapCenter);

   if (input.sphere.w == kArrowItem) {
      return float4(ArrowLight(input), input.tint.a * input.axisX.w * saturate(apertureEdge));
   }

   if (input.sphere.w < 0.0f) {
      const float edgeDistance = abs(apertureEdge);
      const float core = 1.0f - smoothstep(0.3f, 1.0f, edgeDistance);
      const float glow = Glow(edgeDistance) * (1.0f - smoothstep(1.0f, kRimGlowReach, edgeDistance));
      return float4(input.tint.rgb, (core * 0.65f + glow * 0.35f) * input.tint.a);
   }

   if (input.sphere.w == 0.0f) {
      // 遮蔽時も光点の中心部分は読み取れる明るさに保つ。
      const float radialSquared = dot(input.local, input.local);
      const float radius = sqrt(radialSquared);
      const float core = 1.0f - smoothstep(0.24f, 0.38f, radius);
      const float glow = exp(-3.8f * radialSquared) * (1.0f - smoothstep(0.66f, 1.0f, radius));
      // ゴールの輪は地図の縁でも欠けないよう、光点の描画範囲に収める。
      static const float kRingRadius = 0.78f;
      static const float kRingHalfWidth = 0.10f;
      const float edge = abs(radius - kRingRadius) - kRingHalfWidth;
      const float ring = 1.0f - smoothstep(-0.05f, 0.05f, edge);
      const float3 light = lerp(input.tint.rgb, float3(1.0f, 1.0f, 1.0f), core * 0.45f);
      return float4(light, saturate((glow * 0.88f + core + ring) * input.axisX.w) * input.tint.a);
   }

   // 透視カメラからの視線と球面との交点を両側で求め、裏面も薄く透けて見えるようにする。
   const float3 ray = normalize(float3(input.local, 1.0f));
   const float nearest = dot(ray, input.sphere.xyz);
   const float3 offset = ray * nearest - input.sphere.xyz;
   const float radius = input.sphere.w;
   const float discriminant = radius * radius - dot(offset, offset);
   const float halfChordLength = sqrt(max(discriminant, 0.0f));
   const float3 halfChord = ray * halfChordLength;
   // ミニマップはYが下向きなので、外積の順序を逆にして惑星ローカルのZ軸を復元する。
   const float3x3 viewToPlanet = float3x3(input.axisX.xyz, input.axisY.xyz, cross(input.axisY.xyz, input.axisX.xyz));
   const float3 localOffset = mul(viewToPlanet, offset) / radius;
   const float3 localHalfChord = mul(viewToPlanet, halfChord) / radius;
   const float emphasis = input.axisX.w;
   const float nearDistance = input.aperture.w / ray.z;
   const float frontWires = SphereWires(localOffset - localHalfChord, samples, emphasis) *
      step(nearDistance, nearest - halfChordLength);
   const float backWires = SphereWires(localOffset + localHalfChord, samples, emphasis) *
      step(nearDistance, nearest + halfChordLength);

   // 球面を外れる位置では発光せず、接線付近の線は約1 UIピクセルの範囲で滑らかに消す。
   const float edgeWidth = length(float2(ddx(discriminant), ddy(discriminant))) * samples;
   const float coverage = smoothstep(0.0f, max(edgeWidth, 1.0e-5f), discriminant);
   const float wires = saturate(frontWires + backWires * kBackWireIntensity);
   return float4(input.tint.rgb, wires * coverage * saturate(apertureEdge) * input.tint.a);
}
