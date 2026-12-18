#include "GameProject/App/Component/UI/MenuScreen.h"
#include "GameProject/App/Component/UI/UIFrameFlow.h"
#include "GameEngine/Object/Component/Rendering/MaterialComponent.h"
#include "GameEngine/UI/UIComponents.h"

namespace App {

void UpdateSelectionVisuals(
   GameEngine::UISystem& ui, const std::string& screenId, std::span<const char* const> keys, float deltaTime) {
   const auto focused = ui.GetFocusedElementId(screenId);

   // 閉じる間は入力先がなくなるため、最後の選択枠を画面と一緒にフェードさせる。
   if (focused.empty()) return;

   // 枠と背景だけを選択に合わせて表示し、文字やスライダーの表示とヒット判定を維持する。
   for (const auto* key : keys) {
      const auto* widgetObject = ui.FindElement(screenId, key);
      const bool selected = widgetObject && widgetObject->GetEntityId() == focused;
      auto* frame = ui.FindElement(screenId, std::string(key) + "Frame");

      if (auto* group = frame ? frame->GetComponent<GameEngine::UIGroupComponent>() : nullptr) {
         auto settings = group->DescribeSettings();

         if (settings.visible != selected) {
            settings.visible = selected;
            group->Configure(settings);
         }
      }

      if (!selected) {
         continue;
      }

      // 選択中のボタン本体は透明にし、背景スプライトの不透明度を保ったまま選択色・押下色を反映する。
      const auto* widget = GameEngine::GetUIWidget(*widgetObject);
      auto* face = ui.FindElement(screenId, std::string(key) + "FrameFace");
      auto* faceComponent = face ? face->GetComponent<GameEngine::MaterialComponent>() : nullptr;
      auto* faceMaterial = faceComponent ? faceComponent->EditMaterial() : nullptr;

      if (widget && faceMaterial) {
         const auto color = widget->GetVisualColor();
         faceMaterial->SetColor({color[0], color[1], color[2], faceMaterial->GetColor().w});
      }

      // 四辺の帯を同じ速度で送り、選択を外した帯は再選択時に同じ位置から流す。
      for (const auto* side : kFrameFlowSides) {
         auto* object = ui.FindElement(screenId, std::string(key) + "Frame" + side);
         auto* component = object ? object->GetComponent<GameEngine::MaterialComponent>() : nullptr;
         auto* material = component ? component->EditMaterial() : nullptr;

         if (!material) {
            continue;
         }

         auto uv = material->GetUVTransform();
         uv.m[3][0] = AdvanceFrameFlow(uv.m[3][0], deltaTime);
         material->SetUVTransform(uv);
      }
   }
}

} // namespace App
