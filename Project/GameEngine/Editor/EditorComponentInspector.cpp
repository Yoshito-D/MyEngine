#include "GameEngine/pch.h"
#include "GameEngine/Editor/EditorComponentInspector.h"

#ifdef USE_IMGUI
#include "GameEngine/Editor/IEditorInspectable.h"
#include "GameEngine/Editor/ParameterAssetEditor.h"
#include "GameEngine/Object/Object.h"
#include "imgui.h"
#endif

namespace GameEngine {

#ifdef USE_IMGUI
ComponentInspectorAction DrawObjectComponentInspector(Object& object, bool canSaveComponent) {
   ComponentInspectorAction action;
   const ImGuiStyle& style = ImGui::GetStyle();

   // チェックボックスの幅だけを固定し、見出しと内容には残りの幅を渡す。
   // SameLineの折返しや表示言語のラベル幅に、Component行の配置を依存させない。
   if (!ImGui::BeginTable("##ComponentInspector", 2,
          ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings | ImGuiTableFlags_NoPadOuterX)) {
      return action;
   }

   ImGui::TableSetupColumn("##Enabled", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight());
   ImGui::TableSetupColumn("##Content", ImGuiTableColumnFlags_WidthStretch);

   for (auto* component : object.GetComponents()) {
      if (!component) {
         continue;
      }

      // コンポーネントごとにID空間を分け、同じ表示ラベルを使う編集項目同士の衝突を防ぐ。
      ImGui::PushID(component->GetTypeName());
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      bool enabled = component->IsEnabled();

      if (ImGui::Checkbox("##Enabled", &enabled)) {
         component->SetEnabled(enabled);
      }

      if (ImGui::IsItemHovered()) {
         ImGui::SetTooltip("%s", LocalizeEditorText("有効", "Enabled"));
      }

      ImGui::TableSetColumnIndex(1);
      const ImVec2 headerPosition = ImGui::GetCursorScreenPos();
      const float headerWidth = ImGui::GetContentRegionAvail().x;

      if (auto* inspector = dynamic_cast<IEditorInspectable*>(component)) {
         // 各コンポーネントが最初に描くCollapsingHeaderへ、後描画の削除ボタンを重ねられるようにする。
         ImGui::SetNextItemAllowOverlap();
         const auto parametersBefore = component->GetSharedParameters();
         inspector->DrawInspector();
         RecordParameterAssetPreview(*component, parametersBefore);

         const auto headerLabel = MakeObjectComponentHeaderLabel(component->GetTypeName());
         if (ImGui::GetStateStorage()->GetInt(ImGui::GetID(headerLabel.c_str()), 0) != 0) {
            DrawParameterAssetControls(*component);
         }
      } else {
         const auto displayName = LocalizeObjectComponentTypeName(component->GetTypeName());
         ImGui::AlignTextToFramePadding();
         ImGui::TextUnformatted(displayName.c_str());
      }

      const ImVec2 contentEndPosition = ImGui::GetCursorScreenPos();
      const float removeButtonWidth = ImGui::CalcTextSize("X").x + style.FramePadding.x * 2.0f;
      const float removeButtonX =
         headerPosition.x + std::max(headerWidth - removeButtonWidth - style.FramePadding.x, 0.0f);

      if (canSaveComponent) {
         std::string saveButtonText = LocalizeEditorText("保存", "Save");
         float saveButtonWidth = ImGui::CalcTextSize(saveButtonText.c_str()).x + style.FramePadding.x * 2.0f;
         float saveButtonX = removeButtonX - saveButtonWidth - style.ItemSpacing.x;

         if (saveButtonX < headerPosition.x) {
            saveButtonText = "S";
            saveButtonWidth = ImGui::CalcTextSize(saveButtonText.c_str()).x + style.FramePadding.x * 2.0f;
            saveButtonX = removeButtonX - saveButtonWidth - style.ItemSpacing.x;
         }

         // 極端に狭い幅では削除ボタンとの重なりを避け、幅を戻すまで保存操作を隠す。
         if (saveButtonX >= headerPosition.x) {
            const std::string saveButtonLabel = saveButtonText + "##SaveComponent";
            ImGui::SetCursorScreenPos(ImVec2(saveButtonX, headerPosition.y + 1.0f));

            if (ImGui::SmallButton(saveButtonLabel.c_str())) {
               action.savedTypeName = component->GetTypeName();
            }

            if (ImGui::IsItemHovered()) {
               ImGui::SetTooltip(
                  "%s", LocalizeEditorText("このコンポーネントの有効状態と個別設定を保存（共通設定は別に保存）",
                           "Save enabled state and local values. Save shared settings separately."));
            }
         }
      }

      ImGui::SetCursorScreenPos(ImVec2(removeButtonX, headerPosition.y + 1.0f));

      if (ImGui::SmallButton("X##RemoveComponent")) {
         action.removedTypeName = component->GetTypeName();
      }

      if (ImGui::IsItemHovered()) {
         ImGui::SetTooltip("%s", LocalizeEditorText("コンポーネントを外す", "Remove Component"));
      }

      // 絶対座標へ一時移動したカーソルを戻し、次のコンポーネントのレイアウトを維持する。
      ImGui::SetCursorScreenPos(contentEndPosition);

      // Tableのセル終端では、カーソルの復元位置も内容の境界として確定させる。
      ImGui::Dummy(ImVec2(0.0f, 0.0f));
      ImGui::PopID();
   }

   ImGui::EndTable();
   return action;
}
#endif

} // namespace GameEngine
