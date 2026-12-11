float3 CalculateLambert(float3 normal, float3 lightDirection) {
   float cos = dot(normal, -lightDirection);
   return float3(1.0f, 1.0f, 1.0f) * max(cos, 0.0f);
}

float3 CalculateHalfLambert(float3 normal, float3 lightDirection) {
   float cos = dot(normal, -lightDirection);
   float halfLambert = cos * 0.5f + 0.5f;
   return float3(1.0f, 1.0f, 1.0f) * pow(halfLambert, 2.0f);
}

float3 CalculatePhongSpecular(float3 normal, float3 lightDirection, float3 toEye, float shininess) {
   float3 reflectLight = reflect(lightDirection, normal);
   float rDotE = dot(reflectLight, toEye);
   float specularPow = pow(saturate(rDotE), shininess);
   return float3(1.0f, 1.0f, 1.0f) * specularPow;
}

float3 CalculateBlinnPhongSpecular(float3 normal, float3 lightDirection, float3 toEye, float shininess) {
   float3 halfVector = normalize(-lightDirection + toEye);
   float nDotH = dot(normal, halfVector);
   float specularPow = pow(saturate(nDotH), shininess);
   return float3(1.0f, 1.0f, 1.0f) * specularPow;
}

// 拡散と鏡面で光の方向規約が異なる呼び出し元もあるため、それぞれの方向を引数で受け取る。
float3 EvaluateDiffuseLighting(int mode, float3 normal, float3 lightDirection) {
   if (mode == LIGHTING_LAMBERT) {
      return CalculateLambert(normal, lightDirection);
   }

   return CalculateHalfLambert(normal, lightDirection);
}

float3 EvaluateSpecularLighting(int mode, float3 normal, float3 lightDirection, float3 toEye, float shininess) {
   if (mode == LIGHTING_PHONG) {
      return CalculatePhongSpecular(normal, lightDirection, toEye, shininess);
   }

   if (mode == LIGHTING_BLINN_PHONG) {
      return CalculateBlinnPhongSpecular(normal, lightDirection, toEye, shininess);
   }

   return float3(0.0f, 0.0f, 0.0f);
}

float3 CalculateRimLight(float3 normal, float3 toEye, float3 color, float intensity, float power) {
   // 視線に対して横を向く面だけを強調し、シルエットに沿った補助光を作る。
   float rimFactor = 1.0f - saturate(dot(normal, toEye));
   rimFactor = pow(rimFactor, max(power, 0.01f));
   return color * rimFactor * max(intensity, 0.0f);
}

float3 CalculateFillLight(float3 albedo, float3 color, float intensity) {
   // 主光源が届かない面にもベース色を残し、黒つぶれを抑える。
   return albedo * color * max(intensity, 0.0f);
}

float CalculatePointLightAttenuation(float distance, float radius, float decay) {
   return pow(saturate(-distance / radius + 1.0f), decay);
}

float CalculateSpotLightAttenuation(float distance, float lightDistance, float decay) {
   return pow(saturate(-distance / lightDistance + 1.0f), decay);
}

float3 CalculateAreaLightContribution(float3 surfacePos, float3 surfaceNormal, float3 lightPos, float3 lightNormal,
   float3 lightTangent, float width, float height, float3 toEye, float shininess, int lightingMode,
   out float3 specular) {
   float3 bitangent = normalize(cross(lightNormal, lightTangent));

   float3 toSurface = surfacePos - lightPos;
   float projDistance = dot(toSurface, lightNormal);

   float3 projPoint = surfacePos - lightNormal * projDistance;

   float3 localOffset = projPoint - lightPos;
   float u = dot(localOffset, lightTangent);
   float v = dot(localOffset, bitangent);

   u = clamp(u, -width * 0.5f, width * 0.5f);
   v = clamp(v, -height * 0.5f, height * 0.5f);

   float3 closestPoint = lightPos + lightTangent * u + bitangent * v;

   float3 toClosestPoint = closestPoint - surfacePos;
   float distToClosest = length(toClosestPoint);
   float3 lightDirFromClosest = normalize(toClosestPoint);

   float cosTheta = dot(surfaceNormal, lightDirFromClosest);

   if (cosTheta <= 0.0f) {
      specular = float3(0.0f, 0.0f, 0.0f);
      return float3(0.0f, 0.0f, 0.0f);
   }

   float lightCosTheta = dot(-lightDirFromClosest, lightNormal);

   if (lightCosTheta <= 0.0f) {
      specular = float3(0.0f, 0.0f, 0.0f);
      return float3(0.0f, 0.0f, 0.0f);
   }

   const float3 diffuse = EvaluateDiffuseLighting(lightingMode, surfaceNormal, -lightDirFromClosest);
   specular = EvaluateSpecularLighting(lightingMode, surfaceNormal, lightDirFromClosest, toEye, shininess);

   float distSq = max(distToClosest * distToClosest, 0.01f);
   float attenuation = lightCosTheta / distSq;

   float falloffDistance = max(width, height) * 3.0f;
   float distanceRatio = distToClosest / falloffDistance;
   float distanceFalloff = 1.0f - saturate(distanceRatio);
   distanceFalloff = distanceFalloff * distanceFalloff;

   attenuation *= distanceFalloff;

   return diffuse * attenuation;
}
