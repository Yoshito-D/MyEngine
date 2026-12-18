#include "GameEngine/pch.h"

#ifdef USE_IMGUI
#include "GameEngine/Editor/Renderer/RendererEditorController.h"
#include "GameEngine/Editor/Renderer/PostProcessInspector.h"
#include "GameEngine/Graphics/PostProcess/PostProcessManager.h"
#include "GameEngine/Editor/EditorSceneContext.h"
#include "GameEngine/Object/Component/Rendering/LightComponent.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Framework/EngineContext.h"
#include "imgui.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace GameEngine {
namespace {
const char* InspectorLabel(const char* japanese, const char* english) {
   return GameEngine::ImGuiHelper::Localize({japanese, english});
}

const char* LocalizeEffectName(const std::string& id, const std::string& fallback) {
   static const std::unordered_map<std::string, GameEngine::ImGuiHelper::LocalizedText> names = {
      {"radialBlur", {"放射ブラー", "Radial Blur"}}, {"grayscale", {"グレースケール", "Grayscale"}},
      {"gaussFilter", {"ガウシアンフィルター", "Gauss Filter"}}, {"boxFilter", {"ボックスフィルター", "Box Filter"}},
      {"chromaticAberration", {"色収差", "Chromatic Aberration"}}, {"vignette", {"ビネット", "Vignette"}},
      {"shockWave", {"ショックウェーブ", "Shock Wave"}}, {"outline", {"アウトライン", "Outline"}},
      {"pixelation", {"ピクセル化", "Pixelation"}}, {"speedLine", {"集中線", "Speed Line"}},
      {"bloom", {"ブルーム", "Bloom"}}, {"whiteNoise", {"ホワイトノイズ", "White Noise"}},
      {"dissolve", {"ディゾルブ", "Dissolve"}}, {"antiAliasing", {"アンチエイリアシング", "Anti Aliasing"}},
      {"linearToSrgb", {"リニアからsRGB", "Linear to sRGB"}}};

   const auto it = names.find(id);
   return it != names.end() ? GameEngine::ImGuiHelper::Localize(it->second) : fallback.c_str();
}

std::string StableEditorLabel(const char* japanese, const char* english, const char* id) {
   return std::string(InspectorLabel(japanese, english)) + "###" + id;
}
} // namespace

bool RendererEditorController::DrawPostProcessInspector(PostProcessManager& postProcess) {
   bool visible =
      imGui_.GetEditorWindowVisibility("PostProcessManager", {"ポストプロセス", "Post Process Manager"}, false);

   if (!visible) {
      return false;
   }

   const std::string windowLabel = StableEditorLabel("ポストプロセス", "Post Process Manager", "PostProcessManager");
   const bool drawContents = ImGuiHelper::BeginScenePanel(windowLabel.c_str(), &visible);
   imGui_.SetEditorWindowVisibility("PostProcessManager", visible);

   if (!drawContents) {
      ImGui::End();
      return false;
   }

   const nlohmann::json stateBeforeEditing = postProcess.SerializeSceneState();
   ImGui::Text("%s", InspectorLabel("ポストプロセス設定", "Post Process Control Panel"));
   ImGui::Separator();

   // 全体制御ボタン
   if (ImGui::Button(InspectorLabel("すべて有効", "Enable All"))) {
      postProcess.EnableAllEffects();
   }

   ImGui::SameLine();

   if (ImGui::Button(InspectorLabel("すべて無効", "Disable All"))) {
      postProcess.DisableAllEffects();
   }

   ImGui::Separator();

   // 各エフェクトの制御
   bool shouldSortEffects = false;

   for (auto& effectInfo : postProcess.effects_) {
      ImGui::PushID(effectInfo.effect.get());

      const std::string effectLabel = std::string(LocalizeEffectName(effectInfo.id, effectInfo.name)) + "###Effect";

      if (ImGui::TreeNode(effectLabel.c_str())) {
         // 有効/無効チェックボックス
         ImGui::Checkbox(InspectorLabel("有効", "Enabled"), &effectInfo.enabled);

         // 優先度設定
         std::int32_t priority = effectInfo.priority;

         if (ImGui::SliderInt(InspectorLabel("実行順", "Priority"), &priority, 0, 100)) {
            effectInfo.priority = priority;
            shouldSortEffects = true;
         }

         // エフェクト固有のパラメータ編集
         if (effectInfo.effect) {
            PostProcessInspector::Draw(*effectInfo.effect);
         }

         ImGui::TreePop();
      }

      ImGui::PopID();
   }

   if (shouldSortEffects) {
      postProcess.SortEffectsByPriority();
   }

   ImGui::End();
   return stateBeforeEditing != postProcess.SerializeSceneState();
}

void RendererEditorController::DrawLightInspector() {
   auto* context = GetActiveEditorContext();
   if (!context || !EngineContext::IsPlayModeEdit()) return;
   bool visible = imGui_.GetEditorWindowVisibility("LightManager", {"ライト", "Light Manager"}, false);

   if (!visible) {
      return;
   }
   const std::string windowLabel = StableEditorLabel("ライト", "Light Manager", "LightManager");
   const bool drawContents = ImGuiHelper::BeginScenePanel(windowLabel.c_str(), &visible);
   imGui_.SetEditorWindowVisibility("LightManager", visible);

   if (drawContents) {
      ImGui::TextWrapped("%s",
         InspectorLabel("ライトを選択し、インスペクターで編集します。", "Select a light to edit it in the Inspector."));
      const auto create = [&](const char* label, auto operation) {
         if (ImGui::Button(label)) {
            FinishInspectorEdit(*context);
            (context->*operation)();
         }
      };
      create(InspectorLabel("平行光源を追加", "Add Directional"), &EditorSceneContext::CreateDirectionalLight);
      create(InspectorLabel("点光源を追加", "Add Point"), &EditorSceneContext::CreatePointLight);
      create(InspectorLabel("スポットを追加", "Add Spot"), &EditorSceneContext::CreateSpotLight);
      create(InspectorLabel("面光源を追加", "Add Area"), &EditorSceneContext::CreateAreaLight);
      ImGui::Separator();
      for (auto* object : context->CollectEditableObjects()) {
         if (!object->GetComponent<LightComponent>()) continue;
         ImGui::PushID(object);
         if (ImGui::Selectable(object->GetObjectName().c_str(), object == context->GetSelectedObject())) {
            FinishInspectorEdit(*context);
            context->SelectObject(object);
         }
         ImGui::PopID();
      }
      auto* selected = context->GetSelectedObject();
      if (selected && selected->GetComponent<LightComponent>() && context->CanDeleteObject(selected) &&
          ImGui::Button(InspectorLabel("選択中のオブジェクトを削除", "Delete selected object"))) {
         FinishInspectorEdit(*context);
         context->DeleteObject(selected);
      }
   }
   ImGui::End();
}

} // namespace GameEngine
#endif
