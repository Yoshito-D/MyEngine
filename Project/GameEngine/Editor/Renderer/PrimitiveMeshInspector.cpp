#include "GameEngine/pch.h"

#ifdef USE_IMGUI
#include "GameEngine/Object/Component/Rendering/MeshComponent.h"
#include "GameEngine/Editor/ImGui/ImGuiHelper.h"
#include "imgui.h"
#include <algorithm>

namespace GameEngine {
namespace {
const char* Tr(const char* japanese, const char* english) {
   return ImGuiHelper::Localize({japanese, english});
}
} // namespace

bool MeshComponent::DrawPrimitiveInspector() {
   switch (primitiveType_) {
      case PrimitiveType::Quad: {
         bool changed = false;
         changed |= ImGui::DragFloat2(Tr("サイズ", "Size"), &quadSize_.x, 0.1f, 0.001f, 4096.0f);
         changed |=
            ImGui::DragFloat2(Tr("アンカー", "Anchor"), &quadAnchorPoint_.x, 0.01f, -10.0f, 10.0f);
         changed |= ImGui::Checkbox(Tr("左右反転", "Flip X"), &flipX_);
         changed |= ImGui::Checkbox(Tr("上下反転", "Flip Y"), &flipY_);
         return changed;
      }
      case PrimitiveType::Ring: {
         bool changed = false;
         changed |=
            ImGui::DragFloat(Tr("内半径", "Inner Radius"), &ringInnerRadius_, 0.01f, 0.0f, 1000.0f);
         changed |=
            ImGui::DragFloat(Tr("外半径", "Outer Radius"), &ringOuterRadius_, 0.01f, 0.001f, 1000.0f);
         std::int32_t segments = static_cast<std::int32_t>(ringSegments_);

         if (ImGui::DragInt(Tr("分割数", "Segments"), &segments, 1.0f, 3, 512)) {
            ringSegments_ = static_cast<uint32_t>(std::max(segments, 3));
            changed = true;
         }

         return changed;
      }
      case PrimitiveType::Sphere: {
         bool changed = false;
         changed |= ImGui::DragFloat(Tr("半径", "Radius"), &sphereRadius_, 0.01f, 0.001f, 1000.0f);
         std::int32_t stacks = static_cast<std::int32_t>(sphereStacks_);
         std::int32_t slices = static_cast<std::int32_t>(sphereSlices_);

         if (ImGui::DragInt(Tr("スタック", "Stacks"), &stacks, 1.0f, 2, 256)) {
            sphereStacks_ = static_cast<uint32_t>(std::max(stacks, 2));
            changed = true;
         }

         if (ImGui::DragInt(Tr("スライス", "Slices"), &slices, 1.0f, 3, 512)) {
            sphereSlices_ = static_cast<uint32_t>(std::max(slices, 3));
            changed = true;
         }

         return changed;
      }
      case PrimitiveType::Box: {
         bool changed = false;
         changed |= ImGui::DragFloat3(Tr("サイズ", "Size"), &boxSize_.x, 0.01f, 0.001f, 1000.0f);
         return changed;
      }
      case PrimitiveType::Cylinder: {
         bool changed = false;
         changed |=
            ImGui::DragFloat(Tr("上半径", "Top Radius"), &cylinderTopRadius_, 0.01f, 0.0f, 1000.0f);
         changed |= ImGui::DragFloat(
            Tr("下半径", "Bottom Radius"), &cylinderBottomRadius_, 0.01f, 0.0f, 1000.0f);
         changed |= ImGui::DragFloat(Tr("高さ", "Height"), &cylinderHeight_, 0.01f, 0.001f, 1000.0f);
         std::int32_t segments = static_cast<std::int32_t>(cylinderSegments_);

         if (ImGui::DragInt(Tr("分割数", "Segments"), &segments, 1.0f, 3, 512)) {
            cylinderSegments_ = static_cast<uint32_t>(std::max(segments, 3));
            changed = true;
         }

         return changed;
      }
      case PrimitiveType::Cone: {
         bool changed = false;
         changed |= ImGui::DragFloat(Tr("半径", "Radius"), &coneRadius_, 0.01f, 0.001f, 1000.0f);
         changed |= ImGui::DragFloat(Tr("高さ", "Height"), &coneHeight_, 0.01f, 0.001f, 1000.0f);
         std::int32_t segments = static_cast<std::int32_t>(coneSegments_);

         if (ImGui::DragInt(Tr("分割数", "Segments"), &segments, 1.0f, 3, 512)) {
            coneSegments_ = static_cast<uint32_t>(std::max(segments, 3));
            changed = true;
         }

         return changed;
      }
      case PrimitiveType::Circle: {
         bool changed = false;
         changed |= ImGui::DragFloat(Tr("半径", "Radius"), &circleRadius_, 0.01f, 0.001f, 1000.0f);
         std::int32_t segments = static_cast<std::int32_t>(circleSegments_);

         if (ImGui::DragInt(Tr("分割数", "Segments"), &segments, 1.0f, 3, 512)) {
            circleSegments_ = static_cast<uint32_t>(std::max(segments, 3));
            changed = true;
         }

         return changed;
      }
      case PrimitiveType::Plane: {
         bool changed = false;
         changed |= ImGui::DragFloat(Tr("幅", "Width"), &planeWidth_, 0.01f, 0.001f, 1000.0f);
         changed |= ImGui::DragFloat(Tr("奥行き", "Depth"), &planeDepth_, 0.01f, 0.001f, 1000.0f);
         std::int32_t widthSegments = static_cast<std::int32_t>(planeWidthSegments_);
         std::int32_t depthSegments = static_cast<std::int32_t>(planeDepthSegments_);

         if (ImGui::DragInt(Tr("幅の分割数", "Width Segments"), &widthSegments, 1.0f, 1, 512)) {
            planeWidthSegments_ = static_cast<uint32_t>(std::max(widthSegments, 1));
            changed = true;
         }

         if (ImGui::DragInt(Tr("奥行きの分割数", "Depth Segments"), &depthSegments, 1.0f, 1, 512)) {
            planeDepthSegments_ = static_cast<uint32_t>(std::max(depthSegments, 1));
            changed = true;
         }

         return changed;
      }
      case PrimitiveType::Torus: {
         bool changed = false;
         changed |=
            ImGui::DragFloat(Tr("主半径", "Major Radius"), &torusMajorRadius_, 0.01f, 0.001f, 1000.0f);
         changed |=
            ImGui::DragFloat(Tr("副半径", "Minor Radius"), &torusMinorRadius_, 0.01f, 0.001f, 1000.0f);
         std::int32_t majorSegments = static_cast<std::int32_t>(torusMajorSegments_);
         std::int32_t minorSegments = static_cast<std::int32_t>(torusMinorSegments_);

         if (ImGui::DragInt(Tr("主分割数", "Major Segments"), &majorSegments, 1.0f, 3, 512)) {
            torusMajorSegments_ = static_cast<uint32_t>(std::max(majorSegments, 3));
            changed = true;
         }

         if (ImGui::DragInt(Tr("副分割数", "Minor Segments"), &minorSegments, 1.0f, 3, 512)) {
            torusMinorSegments_ = static_cast<uint32_t>(std::max(minorSegments, 3));
            changed = true;
         }

         return changed;
      }
      case PrimitiveType::Triangle: {
         bool changed = false;
         changed |= ImGui::DragFloat3("V0", &triangleV0_.x, 0.01f);
         changed |= ImGui::DragFloat3("V1", &triangleV1_.x, 0.01f);
         changed |= ImGui::DragFloat3("V2", &triangleV2_.x, 0.01f);
         return changed;
      }
   }

   return false;
}

} // namespace GameEngine
#endif
