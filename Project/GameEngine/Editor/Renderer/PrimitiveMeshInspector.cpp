#include "GameEngine/pch.h"

#ifdef USE_IMGUI
#include "GameEngine/Object/Component/Rendering/MeshComponent.h"
#include "GameEngine/Editor/ImGui/ImGuiHelper.h"
#include "imgui.h"
#include <algorithm>

namespace GameEngine {
bool MeshComponent::DrawPrimitiveInspector() {
   struct FloatField {
      PrimitiveType shape;
      ImGuiHelper::LocalizedText label;
      float* value;
      decltype(&ImGui::DragFloat) draw;
      float step;
      float minimum;
      float maximum;
   };

   const FloatField floatFields[] = {
      {PrimitiveType::Quad, {"サイズ", "Size"}, &quadSize_.x, ImGui::DragFloat2, 0.1f, 0.001f, 4096.0f},
      {PrimitiveType::Quad, {"アンカー", "Anchor"}, &quadAnchorPoint_.x, ImGui::DragFloat2, 0.01f, -10.0f, 10.0f},
      {PrimitiveType::Ring, {"内半径", "Inner Radius"}, &ringInnerRadius_, ImGui::DragFloat, 0.01f, 0.0f, 1000.0f},
      {PrimitiveType::Ring, {"外半径", "Outer Radius"}, &ringOuterRadius_, ImGui::DragFloat, 0.01f, 0.001f, 1000.0f},
      {PrimitiveType::Sphere, {"半径", "Radius"}, &sphereRadius_, ImGui::DragFloat, 0.01f, 0.001f, 1000.0f},
      {PrimitiveType::Box, {"サイズ", "Size"}, &boxSize_.x, ImGui::DragFloat3, 0.01f, 0.001f, 1000.0f},
      {PrimitiveType::Cylinder, {"上半径", "Top Radius"}, &cylinderTopRadius_, ImGui::DragFloat, 0.01f, 0.0f, 1000.0f},
      {PrimitiveType::Cylinder, {"下半径", "Bottom Radius"}, &cylinderBottomRadius_, ImGui::DragFloat, 0.01f, 0.0f,
         1000.0f},
      {PrimitiveType::Cylinder, {"高さ", "Height"}, &cylinderHeight_, ImGui::DragFloat, 0.01f, 0.001f, 1000.0f},
      {PrimitiveType::Cone, {"半径", "Radius"}, &coneRadius_, ImGui::DragFloat, 0.01f, 0.001f, 1000.0f},
      {PrimitiveType::Cone, {"高さ", "Height"}, &coneHeight_, ImGui::DragFloat, 0.01f, 0.001f, 1000.0f},
      {PrimitiveType::Circle, {"半径", "Radius"}, &circleRadius_, ImGui::DragFloat, 0.01f, 0.001f, 1000.0f},
      {PrimitiveType::Plane, {"幅", "Width"}, &planeWidth_, ImGui::DragFloat, 0.01f, 0.001f, 1000.0f},
      {PrimitiveType::Plane, {"奥行き", "Depth"}, &planeDepth_, ImGui::DragFloat, 0.01f, 0.001f, 1000.0f},
      {PrimitiveType::Torus, {"主半径", "Major Radius"}, &torusMajorRadius_, ImGui::DragFloat, 0.01f, 0.001f, 1000.0f},
      {PrimitiveType::Torus, {"副半径", "Minor Radius"}, &torusMinorRadius_, ImGui::DragFloat, 0.01f, 0.001f, 1000.0f},
      {PrimitiveType::Triangle, {"V0", "V0"}, &triangleV0_.x, ImGui::DragFloat3, 0.01f, 0.0f, 0.0f},
      {PrimitiveType::Triangle, {"V1", "V1"}, &triangleV1_.x, ImGui::DragFloat3, 0.01f, 0.0f, 0.0f},
      {PrimitiveType::Triangle, {"V2", "V2"}, &triangleV2_.x, ImGui::DragFloat3, 0.01f, 0.0f, 0.0f},
   };

   struct IntegerField {
      PrimitiveType shape;
      ImGuiHelper::LocalizedText label;
      std::uint32_t* value;
      float step;
      std::int32_t minimum;
      std::int32_t maximum;
   };

   const IntegerField integerFields[] = {
      {PrimitiveType::Ring, {"分割数", "Segments"}, &ringSegments_, 1.0f, 3, 512},
      {PrimitiveType::Sphere, {"スタック", "Stacks"}, &sphereStacks_, 1.0f, 2, 256},
      {PrimitiveType::Sphere, {"スライス", "Slices"}, &sphereSlices_, 1.0f, 3, 512},
      {PrimitiveType::Cylinder, {"分割数", "Segments"}, &cylinderSegments_, 1.0f, 3, 512},
      {PrimitiveType::Cone, {"分割数", "Segments"}, &coneSegments_, 1.0f, 3, 512},
      {PrimitiveType::Circle, {"分割数", "Segments"}, &circleSegments_, 1.0f, 3, 512},
      {PrimitiveType::Plane, {"幅の分割数", "Width Segments"}, &planeWidthSegments_, 1.0f, 1, 512},
      {PrimitiveType::Plane, {"奥行きの分割数", "Depth Segments"}, &planeDepthSegments_, 1.0f, 1, 512},
      {PrimitiveType::Torus, {"主分割数", "Major Segments"}, &torusMajorSegments_, 1.0f, 3, 512},
      {PrimitiveType::Torus, {"副分割数", "Minor Segments"}, &torusMinorSegments_, 1.0f, 3, 512},
   };

   struct ToggleField {
      PrimitiveType shape;
      ImGuiHelper::LocalizedText label;
      bool* value;
   };

   const ToggleField toggleFields[] = {
      {PrimitiveType::Quad, {"左右反転", "Flip X"}, &flipX_},
      {PrimitiveType::Quad, {"上下反転", "Flip Y"}, &flipY_},
   };
   bool changed = false;

   for (const auto& field : floatFields) {
      if (field.shape == primitiveType_) {
         changed |= field.draw(
            ImGuiHelper::Localize(field.label), field.value, field.step, field.minimum, field.maximum, "%.3f", 0);
      }
   }

   for (const auto& field : integerFields) {
      if (field.shape != primitiveType_) {
         continue;
      }

      auto value = static_cast<std::int32_t>(*field.value);

      if (ImGui::DragInt(ImGuiHelper::Localize(field.label), &value, field.step, field.minimum, field.maximum)) {
         *field.value = static_cast<std::uint32_t>(std::max(value, field.minimum));
         changed = true;
      }
   }

   for (const auto& field : toggleFields) {
      if (field.shape == primitiveType_) {
         changed |= ImGui::Checkbox(ImGuiHelper::Localize(field.label), field.value);
      }
   }

   return changed;
}

} // namespace GameEngine
#endif
