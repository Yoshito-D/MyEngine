#include "GameEngine/pch.h"
#include <algorithm>
#include <utility>
#include <array>
#include <cstdint>
#include "GameEngine/Graphics/Renderer/Pass/LineRenderer.h"
#include "GameEngine/Scene/Camera/Camera.h"
#include "GameEngine/Math/MathUtils.h"

namespace GameEngine {
void LineRenderer::Initialize(ID3D12Device* device, size_t maxLines) {
   maxLines_ = maxLines;

   // 各線分の始終点と色はインスタンスデータとして一つの永続Mapバッファへ置く。
   // 2頂点の基本形状を共有することで、線分数に比例した頂点バッファ生成を避ける。
   size_t instanceBufferSize = sizeof(LineInstance) * maxLines;
   CD3DX12_HEAP_PROPERTIES heapProps(D3D12_HEAP_TYPE_UPLOAD);
   CD3DX12_RESOURCE_DESC resourceDesc = CD3DX12_RESOURCE_DESC::Buffer(instanceBufferSize);

   device->CreateCommittedResource(&heapProps, D3D12_HEAP_FLAG_NONE, &resourceDesc, D3D12_RESOURCE_STATE_GENERIC_READ,
      nullptr, IID_PPV_ARGS(&instanceBuffer_));
   instanceBuffer_->Map(0, nullptr, reinterpret_cast<void**>(&mappedInstanceBuffer_));

   instanceVBView_.BufferLocation = instanceBuffer_->GetGPUVirtualAddress();
   instanceVBView_.StrideInBytes = sizeof(LineInstance);
   instanceVBView_.SizeInBytes = static_cast<UINT>(instanceBufferSize);

   // 基本頂点バッファの作成（2点のみ: インデックス0と1）
   BaseVertex baseVertices[2] = {{0.0f}, {1.0f}};

   size_t baseVBSize = sizeof(BaseVertex) * 2;
   CD3DX12_RESOURCE_DESC baseResourceDesc = CD3DX12_RESOURCE_DESC::Buffer(baseVBSize);

   device->CreateCommittedResource(&heapProps, D3D12_HEAP_FLAG_NONE, &baseResourceDesc,
      D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&baseVertexBuffer_));

   UINT8* mappedBaseVB = nullptr;
   baseVertexBuffer_->Map(0, nullptr, reinterpret_cast<void**>(&mappedBaseVB));
   memcpy(mappedBaseVB, baseVertices, baseVBSize);
   baseVertexBuffer_->Unmap(0, nullptr);

   baseVBView_.BufferLocation = baseVertexBuffer_->GetGPUVirtualAddress();
   baseVBView_.StrideInBytes = sizeof(BaseVertex);
   baseVBView_.SizeInBytes = static_cast<UINT>(baseVBSize);

   transformationMatrix_.Create(*device);
}

void LineRenderer::Begin() {
   cameraLineGroups_.clear();
}

void LineRenderer::AddLine(Camera* camera, const Line& line) {
   if (!camera) return;

   // ViewProjectionが異なる線を同じDrawInstancedへ混ぜられないため、カメラ単位でまとめる。
   auto& lines = cameraLineGroups_[camera];

   if (lines.size() >= maxLines_) return;

   auto verts = line.GetVertices();
   LineInstance instance = {};
   instance.start = verts[0].position;
   instance.end = verts[1].position;
   instance.color = verts[0].color;
   lines.push_back(instance);
}

void LineRenderer::End() {
   // カメラごとにデータを整理（必要に応じて）
   // 現在はグループ化のみを行う
}

void LineRenderer::UpdateMatrix(const Matrix4x4& world, const Matrix4x4& viewProj) {
   transformationMatrix_.ApplyWorldTransform(world, viewProj);
}

bool LineRenderer::UploadLines(const std::vector<LineInstance>& lines) {
   if (!mappedInstanceBuffer_ || lines.size() > maxLines_) {
      return false;
   }

   std::memcpy(mappedInstanceBuffer_, lines.data(), sizeof(LineInstance) * lines.size());
   return true;
}

void LineRenderer::Draw(ID3D12GraphicsCommandList* cmdList, UINT transformRootParameterIndex) {
   // このメソッドは描画関数内で呼び出され、
   // 既にインスタンスバッファにデータが書き込まれていることを前提とする

   cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_LINELIST);

   // 頂点バッファとインスタンスバッファを設定
   D3D12_VERTEX_BUFFER_VIEW views[2] = {baseVBView_, instanceVBView_};
   cmdList->IASetVertexBuffers(0, 2, views);

   cmdList->SetGraphicsRootConstantBufferView(
      transformRootParameterIndex, transformationMatrix_.GetTransformationMatrixResource()->GetGPUVirtualAddress());

   // インスタンシング描画は呼び出し元で制御される
   // （lineCountが渡される）
}

void LineRenderer::DrawLine(const Vector3& start, const Vector3& end, const Vector4& color, Camera* camera) {
   if (!camera) return;

   AddLine(camera, Line(start, end, color));
}

void LineRenderer::DrawSpline(
   const std::vector<Vector3>& controlPoints, const Vector4& color, size_t segmentCount, Camera* camera) {
   if (!camera || controlPoints.size() < 4 || segmentCount <= 0) return;

   std::vector<Vector3> pointsDrawing;
   pointsDrawing.clear();

   // 区間の両端を含むsegmentCount+1点を評価し、隣接点を線分化して曲線を近似する。
   for (size_t i = 0; i < segmentCount + 1; i++) {
      float t = 1.0f / segmentCount * i;
      Vector3 pos = CatmullRomPosition(controlPoints, t);
      pointsDrawing.push_back(pos);
   }

   for (size_t i = 0; i < pointsDrawing.size() - 1; i++) {
      DrawLine(pointsDrawing[i], pointsDrawing[i + 1], color, camera);
   }
}

void LineRenderer::DrawGrid(Camera* camera, GridPlane plane, float gridSize, std::int32_t thickLineInterval,
   std::int32_t range, bool enableFade, float fadeDistance) {
   if (!camera) return;

   struct GridAxis {
      float Vector3::* coordinate;
      Vector4 color;
   };

   // 平面の組み合わせと各軸の色を定義する。
   constexpr GridAxis kAxes[] = {
      {&Vector3::x, {1.0f, 0.3f, 0.2f, 0.8f}}, // X軸（赤）
      {&Vector3::y, {0.2f, 1.0f, 0.3f, 0.8f}}, // Y軸（緑）
      {&Vector3::z, {0.2f, 0.6f, 1.0f, 0.8f}}, // Z軸（青）
   };
   constexpr std::pair<GridPlane, std::array<size_t, 2>> kPlanes[] = {
      {GridPlane::XZ, {0, 2}},
      {GridPlane::XY, {0, 1}},
      {GridPlane::YZ, {1, 2}},
   };
   const auto definition = std::ranges::find(kPlanes, plane, &std::pair<GridPlane, std::array<size_t, 2>>::first);

   if (definition == std::end(kPlanes)) return;

   // 基本グリッドの色設定
   constexpr Vector4 kGridColor{0.8f, 0.6f, 0.2f, 0.20f};
   constexpr float kMinimumAlpha = 0.01f;
   constexpr float kThickLineMinimumAlpha = 0.1f;
   constexpr float kThickLineAlpha = 0.8f;
   constexpr float kOnAxisTolerance = 0.001f;

   // カメラ座標をグリッド間隔へ丸めた位置を中心に生成範囲を移動させる。
   // ワールド原点の軸色は維持しつつ、広いワールドでも線数を一定に保つ。
   const auto position = camera->GetTransform().translation;
   const auto& axes = definition->second;
   const float cameraCoordinates[] = {position.*kAxes[axes[0]].coordinate, position.*kAxes[axes[1]].coordinate};
   const float starts[] = {
      std::floor(cameraCoordinates[0] / gridSize) * gridSize - range * gridSize,
      std::floor(cameraCoordinates[1] / gridSize) * gridSize - range * gridSize,
   };
   const float span = range * 2 * gridSize;

   // 直交する2方向で同じフェード・太線規則を使う。
   for (size_t axis = 0; axis < axes.size(); ++axis) {
      const size_t along = (axis + 1) % axes.size();
      const auto& positionAxis = kAxes[axes[axis]];
      const auto& lineAxis = kAxes[axes[along]];

      for (float coordinate = starts[axis]; coordinate <= starts[axis] + span; coordinate += gridSize) {
         const float distance = std::abs(coordinate - cameraCoordinates[axis]);
         // フェードが有効な場合のみ距離に応じたフェードを計算する。
         const float fadeFactor = enableFade ? std::clamp(1.0f - distance / fadeDistance, 0.0f, 1.0f) : 1.0f;
         Vector4 color = kGridColor;

         // 原点判定時には、線が伸びる方向の軸色を割り当てる。
         if (std::abs(coordinate) < kOnAxisTolerance) {
            color = lineAxis.color;
            color.w *= fadeFactor;
         } else {
            // 指定間隔ごとに太線用のアルファ範囲を選ぶ。
            const bool thick = thickLineInterval > 0 &&
                               std::fmod(std::abs(coordinate), gridSize * thickLineInterval) < kOnAxisTolerance;
            const std::pair<float, float> alphaRanges[] = {
               {kMinimumAlpha, kGridColor.w},
               {kThickLineMinimumAlpha, kThickLineAlpha},
            };
            const auto [minimum, maximum] = alphaRanges[thick];
            color.w = enableFade ? minimum + (maximum - minimum) * fadeFactor : maximum;
         }

         Vector3 lineStart{};
         Vector3 lineEnd{};
         lineStart.*positionAxis.coordinate = coordinate;
         lineEnd.*positionAxis.coordinate = coordinate;
         lineStart.*lineAxis.coordinate = starts[along];
         lineEnd.*lineAxis.coordinate = starts[along] + span;
         DrawLine(lineStart, lineEnd, color, camera);
      }
   }
}

void LineRenderer::DrawSphere(const Vector3& center, float radius, const Vector4& color, Camera* camera) {
   if (!camera) return;

   const std::int32_t segments = 16;
   const std::int32_t rings = 8;

   // 緯度リングと経度アークの両方を線分化し、どの視点からも球の輪郭を読めるようにする。
   // 経度方向のライン
   for (std::int32_t i = 0; i <= rings; ++i) {
      float theta = MathConstants::kPi * static_cast<float>(i) / static_cast<float>(rings);
      float sinTheta = std::sin(theta);
      float cosTheta = std::cos(theta);

      for (std::int32_t j = 0; j < segments; ++j) {
         float phi1 = MathConstants::kTwoPi * static_cast<float>(j) / static_cast<float>(segments);
         float phi2 = MathConstants::kTwoPi * static_cast<float>(j + 1) / static_cast<float>(segments);

         Vector3 p1(center.x + radius * sinTheta * std::cos(phi1), center.y + radius * cosTheta,
            center.z + radius * sinTheta * std::sin(phi1));

         Vector3 p2(center.x + radius * sinTheta * std::cos(phi2), center.y + radius * cosTheta,
            center.z + radius * sinTheta * std::sin(phi2));

         DrawLine(p1, p2, color, camera);
      }
   }

   // 緯度方向のライン
   for (std::int32_t j = 0; j < segments; ++j) {
      float phi = MathConstants::kTwoPi * static_cast<float>(j) / static_cast<float>(segments);

      for (std::int32_t i = 0; i < rings; ++i) {
         float theta1 = MathConstants::kPi * static_cast<float>(i) / static_cast<float>(rings);
         float theta2 = MathConstants::kPi * static_cast<float>(i + 1) / static_cast<float>(rings);

         Vector3 p1(center.x + radius * std::sin(theta1) * std::cos(phi), center.y + radius * std::cos(theta1),
            center.z + radius * std::sin(theta1) * std::sin(phi));

         Vector3 p2(center.x + radius * std::sin(theta2) * std::cos(phi), center.y + radius * std::cos(theta2),
            center.z + radius * std::sin(theta2) * std::sin(phi));

         DrawLine(p1, p2, color, camera);
      }
   }
}

void LineRenderer::DrawHemisphere(
   const Vector3& center, float radius, const Vector3& up, const Vector4& color, Camera* camera) {
   if (!camera) return;

   const std::int32_t segments = 16;
   const std::int32_t rings = 8;

   // 半球のみ描画（theta: 0 to π/2）
   for (std::int32_t i = 0; i <= rings; ++i) {
      float theta = MathConstants::kHalfPi * static_cast<float>(i) / static_cast<float>(rings);
      float sinTheta = std::sin(theta);
      float cosTheta = std::cos(theta);

      for (std::int32_t j = 0; j < segments; ++j) {
         float phi1 = MathConstants::kTwoPi * static_cast<float>(j) / static_cast<float>(segments);
         float phi2 = MathConstants::kTwoPi * static_cast<float>(j + 1) / static_cast<float>(segments);

         Vector3 p1(center.x + radius * sinTheta * std::cos(phi1), center.y + radius * cosTheta,
            center.z + radius * sinTheta * std::sin(phi1));

         Vector3 p2(center.x + radius * sinTheta * std::cos(phi2), center.y + radius * cosTheta,
            center.z + radius * sinTheta * std::sin(phi2));

         DrawLine(p1, p2, color, camera);
      }
   }

   // ベースの円
   DrawCircle(center, radius, up, color, camera);
}

void LineRenderer::DrawCone(
   const Vector3& apex, float radius, float height, const Vector3& direction, const Vector4& color, Camera* camera) {
   if (!camera) return;

   const std::int32_t segments = 16;
   Vector3 dir = direction.Normalize();
   Vector3 base = apex + dir * height;

   // directionとほぼ平行な補助軸を避けて外積し、底面上の安定した直交基底を作る。
   Vector3 perpendicular = std::abs(dir.y) < 0.9f ? Vector3(0.0f, 1.0f, 0.0f) : Vector3(1.0f, 0.0f, 0.0f);
   Vector3 right = dir.Cross(perpendicular).Normalize();
   Vector3 upVec = right.Cross(dir).Normalize();

   // 円周上の点を計算して頂点から線を引く
   for (std::int32_t i = 0; i < segments; ++i) {
      float angle1 = MathConstants::kTwoPi * static_cast<float>(i) / static_cast<float>(segments);
      float angle2 = MathConstants::kTwoPi * static_cast<float>(i + 1) / static_cast<float>(segments);

      Vector3 p1 = base + right * (radius * std::cos(angle1)) + upVec * (radius * std::sin(angle1));
      Vector3 p2 = base + right * (radius * std::cos(angle2)) + upVec * (radius * std::sin(angle2));

      // 底面の円
      DrawLine(p1, p2, color, camera);

      // 頂点から底面への線
      DrawLine(apex, p1, color, camera);
   }
}

void LineRenderer::DrawBox(const Vector3& center, const Vector3& size, const Vector4& color, Camera* camera) {
   if (!camera) return;

   Vector3 halfSize = size * 0.5f;

   // 8つの頂点
   Vector3 vertices[8] = {center + Vector3(-halfSize.x, -halfSize.y, -halfSize.z),
      center + Vector3(halfSize.x, -halfSize.y, -halfSize.z), center + Vector3(halfSize.x, halfSize.y, -halfSize.z),
      center + Vector3(-halfSize.x, halfSize.y, -halfSize.z), center + Vector3(-halfSize.x, -halfSize.y, halfSize.z),
      center + Vector3(halfSize.x, -halfSize.y, halfSize.z), center + Vector3(halfSize.x, halfSize.y, halfSize.z),
      center + Vector3(-halfSize.x, halfSize.y, halfSize.z)};

   // 12本のエッジ
   // 底面
   DrawLine(vertices[0], vertices[1], color, camera);
   DrawLine(vertices[1], vertices[2], color, camera);
   DrawLine(vertices[2], vertices[3], color, camera);
   DrawLine(vertices[3], vertices[0], color, camera);

   // 上面
   DrawLine(vertices[4], vertices[5], color, camera);
   DrawLine(vertices[5], vertices[6], color, camera);
   DrawLine(vertices[6], vertices[7], color, camera);
   DrawLine(vertices[7], vertices[4], color, camera);

   // 縦のエッジ
   DrawLine(vertices[0], vertices[4], color, camera);
   DrawLine(vertices[1], vertices[5], color, camera);
   DrawLine(vertices[2], vertices[6], color, camera);
   DrawLine(vertices[3], vertices[7], color, camera);
}

void LineRenderer::DrawCircle(
   const Vector3& center, float radius, const Vector3& normal, const Vector4& color, Camera* camera) {
   if (!camera) return;

   const std::int32_t segments = 32;
   Vector3 n = normal.Normalize();

   // 法線とほぼ平行な補助軸を避け、円平面を張る直交基底を外積から構成する。
   Vector3 perpendicular = std::abs(n.y) < 0.9f ? Vector3(0.0f, 1.0f, 0.0f) : Vector3(1.0f, 0.0f, 0.0f);
   Vector3 right = n.Cross(perpendicular).Normalize();
   Vector3 upVec = right.Cross(n).Normalize();

   // 円を描画
   for (std::int32_t i = 0; i < segments; ++i) {
      float angle1 = MathConstants::kTwoPi * static_cast<float>(i) / static_cast<float>(segments);
      float angle2 = MathConstants::kTwoPi * static_cast<float>(i + 1) / static_cast<float>(segments);

      Vector3 p1 = center + right * (radius * std::cos(angle1)) + upVec * (radius * std::sin(angle1));
      Vector3 p2 = center + right * (radius * std::cos(angle2)) + upVec * (radius * std::sin(angle2));

      DrawLine(p1, p2, color, camera);
   }
}

void LineRenderer::Clear() {
   cameraLineGroups_.clear();
}
}

namespace GameEngine {

const std::unordered_map<Camera*, std::vector<LineRenderer::LineInstance>>& LineRenderer::GetCameraLineGroups() const {
   return cameraLineGroups_;
}

} // namespace GameEngine
