#include "GameEngine/pch.h"

#ifdef USE_IMGUI
#include "GameEngine/Editor/Renderer/RendererEditorController.h"
#include "GameEngine/Editor/Renderer/PostProcessInspector.h"
#include "GameEngine/Graphics/PostProcess/PostProcessManager.h"
#include "GameEngine/Graphics/Renderer/Light/LightManager.h"
#include "GameEngine/Scene/Light/DirectionalLight.h"
#include "GameEngine/Scene/Light/PointLight.h"
#include "GameEngine/Scene/Light/SpotLight.h"
#include "GameEngine/Scene/Light/AreaLight.h"
#include "GameEngine/Math/Functions/VectorOperations.h"
#include "imgui.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace GameEngine {
namespace {
const char* LocalizeEditorText(const char* japanese, const char* english) {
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
   return std::string(LocalizeEditorText(japanese, english)) + "###" + id;
}
} // namespace

bool RendererEditorController::DrawPostProcessInspector(PostProcessManager& postProcess) {
   bool visible =
      imGui_.GetEditorWindowVisibility("PostProcessManager", {"ポストプロセス", "Post Process Manager"}, false);

   if (!visible) {
      return false;
   }

   const nlohmann::json stateBeforeEditing = postProcess.SerializeSceneState();
   const std::string windowLabel = StableEditorLabel("ポストプロセス", "Post Process Manager", "PostProcessManager");
   const bool drawContents = ImGui::Begin(windowLabel.c_str(), &visible);
   imGui_.SetEditorWindowVisibility("PostProcessManager", visible);

   if (!drawContents) {
      ImGui::End();
      return false;
   }

   ImGui::Text("%s", LocalizeEditorText("ポストプロセス設定", "Post Process Control Panel"));
   ImGui::Separator();

   // 全体制御ボタン
   if (ImGui::Button(LocalizeEditorText("すべて有効", "Enable All"))) {
      postProcess.EnableAllEffects();
   }

   ImGui::SameLine();

   if (ImGui::Button(LocalizeEditorText("すべて無効", "Disable All"))) {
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
         ImGui::Checkbox(LocalizeEditorText("有効", "Enabled"), &effectInfo.enabled);

         // 優先度設定
         std::int32_t priority = effectInfo.priority;

         if (ImGui::SliderInt(LocalizeEditorText("実行順", "Priority"), &priority, 0, 100)) {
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

bool RendererEditorController::DrawLightInspector(LightManager& lights) {
   bool visible = imGui_.GetEditorWindowVisibility("LightManager", {"ライト", "Light Manager"}, false);

   if (!visible) {
      return false;
   }

   const nlohmann::json stateBeforeEditing = lights.SerializeSceneState();
   const std::string windowLabel = StableEditorLabel("ライト", "Light Manager", "LightManager");
   const bool drawContents = ImGui::Begin(windowLabel.c_str(), &visible);
   imGui_.SetEditorWindowVisibility("LightManager", visible);

   if (drawContents) {
      // ディレクショナルライト
      const std::string directionalLabel =
         StableEditorLabel("ディレクショナルライト", "Directional Light", "DirectionalLightSection");

      if (ImGui::TreeNode(directionalLabel.c_str())) {
         if (lights.directionalLights_.empty() &&
             ImGui::Button(LocalizeEditorText("ディレクショナルライトを追加", "Add Directional Light"))) {
            lights.CreateDirectionalLight("DirectionalLight");
         }

         // 既存のライトを表示・編集
         std::vector<std::string> toRemove;

         for (auto& pair : lights.directionalLights_) {
            ImGui::PushID(pair.first.c_str());

            if (ImGui::TreeNode(pair.first.c_str())) {
               auto edited = *pair.second->GetDirectionalLightData();
               auto* data = &edited;
               ImGui::ColorEdit4(LocalizeEditorText("色", "Color"), &data->color.x);

               if (ImGui::DragFloat3(LocalizeEditorText("方向", "Direction"), &data->direction.x, 0.01f)) {
                  data->direction = Normalize(data->direction);
               }

               ImGui::DragFloat(LocalizeEditorText("強度", "Intensity"), &data->intensity, 0.01f);

               if (ImGui::Button(LocalizeEditorText("削除", "Remove"))) {
                  toRemove.push_back(pair.first);
               }

               pair.second->ApplyIllumination(edited);
               ImGui::TreePop();
            }

            ImGui::PopID();
         }

         for (const auto& name : toRemove) {
            lights.RemoveDirectionalLight(name);
         }

         ImGui::TreePop();
      }

      // ポイントライト
      const std::string pointLabel = StableEditorLabel("ポイントライト", "Point Lights", "PointLightSection");

      if (ImGui::TreeNode(pointLabel.c_str())) {
         static char newPointLightName[128] = "";
         const std::string pointNameLabel = StableEditorLabel("新規名", "New Name", "PointLightName");
         ImGui::InputText(pointNameLabel.c_str(), newPointLightName, sizeof(newPointLightName));
         ImGui::SameLine();
         const std::string addPointLabel = StableEditorLabel("追加", "Add", "AddPointLight");

         if (ImGui::Button(addPointLabel.c_str())) {
            if (strlen(newPointLightName) > 0) {
               lights.CreatePointLight(newPointLightName);
               newPointLightName[0] = '\0';
            }
         }

         ImGui::Separator();

         std::vector<std::string> toRemove;

         for (auto& pair : lights.pointLights_) {
            ImGui::PushID(pair.first.c_str());

            if (ImGui::TreeNode(pair.first.c_str())) {
               auto edited = *pair.second->GetPointLightData();
               auto* data = &edited;
               ImGui::ColorEdit4(LocalizeEditorText("色", "Color"), &data->color.x);
               ImGui::DragFloat3(LocalizeEditorText("位置", "Position"), &data->position.x, 0.1f);
               ImGui::DragFloat(LocalizeEditorText("強度", "Intensity"), &data->intensity, 0.01f);
               ImGui::DragFloat(LocalizeEditorText("半径", "Radius"), &data->radius, 0.1f);
               ImGui::DragFloat(LocalizeEditorText("減衰", "Decay"), &data->decay, 0.01f);

               if (ImGui::Button(LocalizeEditorText("削除", "Remove"))) {
                  toRemove.push_back(pair.first);
               }

               pair.second->ApplyIllumination(edited);
               ImGui::TreePop();
            }

            ImGui::PopID();
         }

         for (const auto& name : toRemove) {
            lights.RemovePointLight(name);
         }

         ImGui::TreePop();
      }

      // スポットライト
      const std::string spotLabel = StableEditorLabel("スポットライト", "Spot Lights", "SpotLightSection");

      if (ImGui::TreeNode(spotLabel.c_str())) {
         static char newSpotLightName[128] = "";
         const std::string spotNameLabel = StableEditorLabel("新規名", "New Name", "SpotLightName");
         ImGui::InputText(spotNameLabel.c_str(), newSpotLightName, sizeof(newSpotLightName));
         ImGui::SameLine();
         const std::string addSpotLabel = StableEditorLabel("追加", "Add", "AddSpotLight");

         if (ImGui::Button(addSpotLabel.c_str())) {
            if (strlen(newSpotLightName) > 0) {
               lights.CreateSpotLight(newSpotLightName);
               newSpotLightName[0] = '\0';
            }
         }

         ImGui::Separator();

         std::vector<std::string> toRemove;

         for (auto& pair : lights.spotLights_) {
            ImGui::PushID(pair.first.c_str());

            if (ImGui::TreeNode(pair.first.c_str())) {
               auto edited = *pair.second->GetSpotLightData();
               auto* data = &edited;
               ImGui::ColorEdit4(LocalizeEditorText("色", "Color"), &data->color.x);
               ImGui::DragFloat3(LocalizeEditorText("位置", "Position"), &data->position.x, 0.1f);
               ImGui::DragFloat(LocalizeEditorText("強度", "Intensity"), &data->intensity, 0.01f);

               if (ImGui::DragFloat3(LocalizeEditorText("方向", "Direction"), &data->direction.x, 0.01f)) {
                  data->direction = Normalize(data->direction);
               }

               ImGui::DragFloat(LocalizeEditorText("距離", "Distance"), &data->distance, 0.1f);
               ImGui::DragFloat(LocalizeEditorText("減衰", "Decay"), &data->decay, 0.01f);
               float angle = std::acos(std::clamp(data->cosAngle, -1.0f, 1.0f));

               if (ImGuiHelper::DragRadiansAsDegrees(LocalizeEditorText("角度 (度)", "Angle (deg)"),
                      angle, 0.1f, 0.0f, 180.0f)) {
                  data->cosAngle = std::cos(angle);
               }

               float falloffStart = std::acos(std::clamp(data->cosFalloffStart, -1.0f, 1.0f));

               if (ImGuiHelper::DragRadiansAsDegrees(LocalizeEditorText("減衰開始角度 (度)", "Falloff Start (deg)"),
                      falloffStart, 0.1f, 0.0f, 180.0f)) {
                  data->cosFalloffStart = std::cos(falloffStart);
               }

               if (ImGui::Button(LocalizeEditorText("削除", "Remove"))) {
                  toRemove.push_back(pair.first);
               }

               pair.second->ApplyIllumination(edited);
               ImGui::TreePop();
            }

            ImGui::PopID();
         }

         for (const auto& name : toRemove) {
            lights.RemoveSpotLight(name);
         }

         ImGui::TreePop();
      }

      // エリアライト
      const std::string areaLabel = StableEditorLabel("エリアライト", "Area Lights", "AreaLightSection");

      if (ImGui::TreeNode(areaLabel.c_str())) {
         static char newAreaLightName[128] = "";
         const std::string areaNameLabel = StableEditorLabel("新規名", "New Name", "AreaLightName");
         ImGui::InputText(areaNameLabel.c_str(), newAreaLightName, sizeof(newAreaLightName));
         ImGui::SameLine();
         const std::string addAreaLabel = StableEditorLabel("追加", "Add", "AddAreaLight");

         if (ImGui::Button(addAreaLabel.c_str())) {
            if (strlen(newAreaLightName) > 0) {
               lights.CreateAreaLight(newAreaLightName);
               newAreaLightName[0] = '\0';
            }
         }

         ImGui::Separator();

         std::vector<std::string> toRemove;

         for (auto& pair : lights.areaLights_) {
            ImGui::PushID(pair.first.c_str());

            if (ImGui::TreeNode(pair.first.c_str())) {
               auto edited = *pair.second->GetAreaLightData();
               auto* data = &edited;
               ImGui::ColorEdit4(LocalizeEditorText("色", "Color"), &data->color.x);
               ImGui::DragFloat3(LocalizeEditorText("位置", "Position"), &data->position.x, 0.1f);
               ImGui::DragFloat(LocalizeEditorText("強度", "Intensity"), &data->intensity, 0.01f);

               if (ImGui::DragFloat3(LocalizeEditorText("法線", "Normal"), &data->normal.x, 0.01f)) {
                  data->normal = Normalize(data->normal);
               }

               ImGui::DragFloat(LocalizeEditorText("幅", "Width"), &data->width, 0.1f);

               if (ImGui::DragFloat3(LocalizeEditorText("接線", "Tangent"), &data->tangent.x, 0.01f)) {
                  data->tangent = Normalize(data->tangent);
               }

               ImGui::DragFloat(LocalizeEditorText("高さ", "Height"), &data->height, 0.1f);

               if (ImGui::Button(LocalizeEditorText("削除", "Remove"))) {
                  toRemove.push_back(pair.first);
               }

               pair.second->ApplyIllumination(edited);
               ImGui::TreePop();
            }

            ImGui::PopID();
         }

         for (const auto& name : toRemove) {
            lights.RemoveAreaLight(name);
         }

         ImGui::TreePop();
      }
   }

   ImGui::End();
   return stateBeforeEditing != lights.SerializeSceneState();
}

} // namespace GameEngine
#endif
