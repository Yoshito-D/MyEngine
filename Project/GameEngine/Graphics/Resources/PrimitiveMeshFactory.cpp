#include "GameEngine/pch.h"
#include "GameEngine/Graphics/Resources/PrimitiveMeshFactory.h"
#include "GameEngine/Graphics/Resources/Mesh.h"
#include <algorithm>


namespace GameEngine {
namespace {
GameEngine::Mesh::PlaneOrientation ToMeshPlaneOrientation(GameEngine::MeshComponent::PlaneOrientation orientation) {
   using MeshOrientation = Mesh::PlaneOrientation;
   constexpr MeshOrientation kOrientations[] = {MeshOrientation::XY, MeshOrientation::XZ, MeshOrientation::YZ};
   static_assert(std::size(kOrientations) == static_cast<size_t>(MeshComponent::PlaneOrientation::YZ) + 1);
   const auto index = static_cast<size_t>(orientation);
   return index < std::size(kOrientations) ? kOrientations[index] : MeshOrientation::XY;
}

} // namespace

std::span<const PrimitiveMeshDefinition> PrimitiveMeshFactory::GetDefinitions() {
   // 名前と生成処理を同じ登録へ置き、生成できる形状の一覧を一か所にまとめる。
   static constexpr PrimitiveMeshDefinition definitions[] = {
      {
         .type = MeshComponent::PrimitiveType::Quad,
         .name = "Quad",
         .supportsPlaneOrientation = false,
         .supportsOriginY = false,
         .build =
            [](Mesh& mesh, const MeshComponent& component) {
               mesh.CreateSprite(component.quadSize_.x, component.quadSize_.y);

               // Sprite生成後にAnchor/Flipを頂点位置へ反映する必要があるのはQuadだけである。
               component.ApplyToMesh(&mesh);
            },
      },
      {
         .type = MeshComponent::PrimitiveType::Ring,
         .name = "Ring",
         .supportsPlaneOrientation = true,
         .supportsOriginY = false,
         .build =
            [](Mesh& mesh, const MeshComponent& component) {
               mesh.CreateRing(component.ringInnerRadius_, component.ringOuterRadius_, component.ringSegments_,
                  ToMeshPlaneOrientation(component.planeOrientation_));
            },
      },
      {
         .type = MeshComponent::PrimitiveType::Sphere,
         .name = "Sphere",
         .supportsPlaneOrientation = false,
         .supportsOriginY = true,
         .build =
            [](Mesh& mesh, const MeshComponent& component) {
               mesh.CreateSphere(
                  component.sphereRadius_, component.sphereStacks_, component.sphereSlices_, component.originY_);
            },
      },
      {
         .type = MeshComponent::PrimitiveType::Box,
         .name = "Box",
         .supportsPlaneOrientation = false,
         .supportsOriginY = true,
         .build =
            [](Mesh& mesh, const MeshComponent& component) {
               mesh.CreateBox(component.boxSize_.x, component.boxSize_.y, component.boxSize_.z, component.originY_);
            },
      },
      {
         .type = MeshComponent::PrimitiveType::Cylinder,
         .name = "Cylinder",
         .supportsPlaneOrientation = false,
         .supportsOriginY = true,
         .build =
            [](Mesh& mesh, const MeshComponent& component) {
               mesh.CreateCylinder(component.cylinderTopRadius_, component.cylinderBottomRadius_,
                  component.cylinderHeight_, component.cylinderSegments_, component.originY_);
            },
      },
      {
         .type = MeshComponent::PrimitiveType::Cone,
         .name = "Cone",
         .supportsPlaneOrientation = false,
         .supportsOriginY = true,
         .build =
            [](Mesh& mesh, const MeshComponent& component) {
               mesh.CreateCone(
                  component.coneRadius_, component.coneHeight_, component.coneSegments_, component.originY_);
            },
      },
      {
         .type = MeshComponent::PrimitiveType::Circle,
         .name = "Circle",
         .supportsPlaneOrientation = true,
         .supportsOriginY = false,
         .build =
            [](Mesh& mesh, const MeshComponent& component) {
               mesh.CreateCircle(component.circleRadius_, component.circleSegments_,
                  ToMeshPlaneOrientation(component.planeOrientation_));
            },
      },
      {
         .type = MeshComponent::PrimitiveType::Plane,
         .name = "Plane",
         .supportsPlaneOrientation = true,
         .supportsOriginY = false,
         .build =
            [](Mesh& mesh, const MeshComponent& component) {
               mesh.CreatePlane(component.planeWidth_, component.planeDepth_, component.planeWidthSegments_,
                  component.planeDepthSegments_, ToMeshPlaneOrientation(component.planeOrientation_));
            },
      },
      {
         .type = MeshComponent::PrimitiveType::Torus,
         .name = "Torus",
         .supportsPlaneOrientation = false,
         .supportsOriginY = true,
         .build =
            [](Mesh& mesh, const MeshComponent& component) {
               mesh.CreateTorus(component.torusMajorRadius_, component.torusMinorRadius_, component.torusMajorSegments_,
                  component.torusMinorSegments_, component.originY_);
            },
      },
      {
         .type = MeshComponent::PrimitiveType::Triangle,
         .name = "Triangle",
         .supportsPlaneOrientation = true,
         .supportsOriginY = false,
         .build =
            [](Mesh& mesh, const MeshComponent& component) {
               mesh.CreateTriangle(component.triangleV0_, component.triangleV1_, component.triangleV2_,
                  ToMeshPlaneOrientation(component.planeOrientation_));
            },
      }};

   return definitions;
}

const PrimitiveMeshDefinition* PrimitiveMeshFactory::Find(MeshComponent::PrimitiveType type) {
   for (const auto& definition : GetDefinitions()) {
      if (definition.type == type) {
         return &definition;
      }
   }

   return nullptr;
}

const PrimitiveMeshDefinition* PrimitiveMeshFactory::Find(std::string_view name) {
   for (const auto& definition : GetDefinitions()) {
      if (name == definition.name) {
         return &definition;
      }
   }

   return nullptr;
}

std::unique_ptr<Mesh> PrimitiveMeshFactory::Create(const MeshComponent& component, ID3D12Device& device) {
   const auto* definition = Find(component.primitiveType_);

   if (!definition) {
      Logger::Warning("[PrimitiveMeshFactory] Primitive type is not registered");
      return nullptr;
   }

   // 編集済み頂点を残さず、選択中パラメーターからGPUバッファまで一括で再構築する。
   auto mesh = std::make_unique<Mesh>(device);
   definition->build(*mesh, component);
   return mesh;
}
} // namespace GameEngine
