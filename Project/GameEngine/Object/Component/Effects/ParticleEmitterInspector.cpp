#include "GameEngine/pch.h"
#include "GameEngine/Utility/NamedValue.h"
#include "GameEngine/Scene/SceneWorld.h"
#include "GameEngine/Editor/ParameterAssetEditor.h"
#include <cstdint>
#include "GameEngine/Object/Component/Effects/ParticleEmitterComponent.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Object/Component/Base/TransformComponent.h"
#include "GameEngine/Object/Component/Rendering/MeshComponent.h"
#include "GameEngine/Effects/Particles/ParticleSystem.h"
#include "GameEngine/Effects/Particles/Modules/EmissionModule.h"
#include "GameEngine/Math/MathUtils.h"
#include "GameEngine/Framework/EngineContext.h"

#ifdef USE_IMGUI
#include "imgui.h"
#include "GameEngine/Editor/EditorReferenceWidgets.h"
#include "GameEngine/Editor/ImGui/ImGuiHelper.h"
#endif

namespace GameEngine {

// ============================================================
// エディタ
// ============================================================

#ifdef USE_IMGUI
void ParticleEmitterComponent::DrawInspector() {
   auto tr = [](const char* japanese, const char* english) { return ImGuiHelper::Localize({japanese, english}); };

   const std::string componentHeader = MakeObjectComponentHeaderLabel(GetTypeName());

   if (!GameEngine::DrawParameterInspectorHeader(componentHeader.c_str())) return;

   // ── コンポーネント共通設定 ─────────────────────
   ImGui::DragFloat(tr("カリング距離", "Cull Distance"), &maxCullDistance, 1.0f, 0.0f, 10000.0f);
   ImGui::Checkbox(tr("アタッチ先をデバッグ描画", "Debug Draw Attachments"), &debugDrawAttachments);

   const Skeleton* ownerSkeleton = nullptr;

   if (const auto* meshComponent = GetOwner().GetComponent<MeshComponent>()) {
      if (const ModelAsset* modelAsset = meshComponent->GetModelAsset()) {
         ownerSkeleton = modelAsset->GetBindSkeleton();
      }
   }

   // ── 全スロット一括制御 ────────────────────────
   ImGui::SeparatorText(tr("全体制御", "Global Control"));

   if (ImGui::Button(tr("全て再生", "Play All"))) {
      Play();
   }

   ImGui::SameLine();

   if (ImGui::Button(tr("全て停止", "Stop All"))) {
      Stop();
   }

   ImGui::SameLine();

   if (ImGui::Button(tr("全て一時停止", "Pause All"))) {
      Pause();
   }

   ImGui::SameLine();

   if (ImGui::Button(tr("全て再開", "Resume All"))) {
      Resume();
   }

   ImGui::SameLine();

   if (ImGui::Button(tr("全て再スタート", "Restart All"))) {
      Restart();
   }

   // ── スロット追加 ──────────────────────────────
   ImGui::SeparatorText(tr("スロット", "Slots"));

   if (ImGui::Button(tr("+ スロット追加", "+ Add Slot"))) {
      AddSlot("");
   }

   // ── 各スロット ────────────────────────────────
   std::int32_t removeIdx = -1;

   for (std::int32_t i = 0; i < static_cast<std::int32_t>(slots_.size()); ++i) {
      EmitterSlot& slot = slots_[i];

      ImGui::PushID(i);
      const std::string header = std::string(tr("スロット", "Slot")) + " " + std::to_string(i) +
                                 (slot.jsonPath.empty() ? "" : " [" + slot.jsonPath + "]") + "###ParticleEmitterSlot";
      const bool open = ImGui::CollapsingHeader(header.c_str());

      if (ImGui::BeginPopupContextItem("SlotContext")) {
         if (ImGui::MenuItem(tr("スロットを削除", "Remove Slot"))) {
            removeIdx = i;
         }

         ImGui::EndPopup();
      }

      if (open) {
         std::string nextPath = slot.jsonPath;

         if (EditorUI::AssetFileReference(tr("パーティクル", "Particle"), nextPath, EditorAssetType::Particle)) {
            SlotConfiguration next = slot;
            next.jsonPath = nextPath;
            ConfigureSlot(i, next);
         }

         if (ImGui::Button(tr("再読み込み", "Reload")) && !slot.jsonPath.empty()) {
            ConfigureSlot(i, slot);
         }

         // 再生制御
         ImGui::SeparatorText(tr("再生制御", "Playback"));
         const bool playing = IsPlaying(i);
         ImGui::BeginDisabled(playing);

         if (ImGui::Button(tr("再生", "Play"))) {
            Play(i);
         }

         ImGui::EndDisabled();
         ImGui::SameLine();
         ImGui::BeginDisabled(!playing);

         if (ImGui::Button(tr("停止", "Stop"))) {
            Stop(i);
         }

         ImGui::SameLine();

         if (ImGui::Button(tr("一時停止", "Pause"))) {
            Pause(i);
         }

         ImGui::SameLine();

         if (ImGui::Button(tr("再開", "Resume"))) {
            Resume(i);
         }

         ImGui::EndDisabled();
         ImGui::SameLine();

         if (ImGui::Button(tr("再スタート", "Restart"))) {
            Restart(i);
         }

         const bool systemPlaying = slot.particleSystem && slot.particleSystem->IsPlaying();
         const std::pair<ImGuiHelper::LocalizedText, bool> status[] = {
            {{"再生中", "Playing"}, systemPlaying},
            {{"完了", "Finished"}, slot.particleSystem && !systemPlaying && IsFinished(i)},
            {{"停止中", "Stopped"}, true},
         };
         const auto currentStatus = std::ranges::find_if(status, [](const auto& entry) { return entry.second; });
         ImGui::Text("%s: %s", tr("状態", "Status"), ImGuiHelper::Localize(currentStatus->first));

         SlotConfiguration& settings = slot;
         ImGui::Checkbox(tr("自動再生", "Auto Play"), &settings.autoPlay);
         ImGui::SameLine();
         ImGui::Checkbox(tr("ループ", "Loop"), &settings.loop);
         ImGui::SameLine();
         ImGui::Checkbox(tr("1回再生して破棄", "Once & Destroy"), &settings.playOnceAndDestroy);

         // 追従設定
         ImGui::SeparatorText(tr("追従設定", "Attachment"));
         ImGui::Checkbox(tr("位置", "Pos"), &settings.attachConfig.followPosition);
         ImGui::SameLine();
         ImGui::Checkbox(tr("回転", "Rot"), &settings.attachConfig.followRotation);
         ImGui::SameLine();
         ImGui::Checkbox(tr("スケール", "Scale"), &settings.attachConfig.followScale);
         ImGui::DragFloat3(tr("位置オフセット", "Pos Offset"), &settings.attachConfig.positionOffset.x, 0.05f);
         Vector3 rotationOffsetDegrees = ImGuiHelper::RadiansToDegrees(settings.attachConfig.rotationOffset);

         if (ImGui::DragFloat3(tr("回転オフセット (deg)", "Rot Offset (deg)"), &rotationOffsetDegrees.x, 0.1f)) {
            settings.attachConfig.rotationOffset = ImGuiHelper::DegreesToRadians(rotationOffsetDegrees);
         }

         ImGui::DragFloat3(
            tr("スケールオフセット", "Scale Offset"), &settings.attachConfig.scaleOffset.x, 0.01f, 0.001f, 100.0f);

         const char* spaceItems[] = {tr("ワールド", "World"), tr("ローカル", "Local")};
         std::int32_t spaceIdx = (settings.attachConfig.simulationSpace == AttachmentConfig::Space::Local) ? 1 : 0;

         if (ImGui::Combo(tr("シミュレーション空間", "Sim Space"), &spaceIdx, spaceItems, 2)) {
            settings.attachConfig.simulationSpace =
               (spaceIdx == 1) ? AttachmentConfig::Space::Local : AttachmentConfig::Space::World;
         }

         bool hasSelectedJoint =
            settings.attachConfig.boneName.empty() ||
            (ownerSkeleton && ownerSkeleton->GetJointMap().contains(settings.attachConfig.boneName));
         std::string jointPreview = settings.attachConfig.boneName.empty() ? tr("<ルートTransform>", "<Root Transform>")
                                                                           : settings.attachConfig.boneName;

         if (!hasSelectedJoint) {
            jointPreview += tr(" (見つかりません)", " (Not Found)");
         }

         if (ImGui::BeginCombo(tr("アタッチ先ジョイント", "Attachment Joint"), jointPreview.c_str())) {
            const bool usesRootTransform = settings.attachConfig.boneName.empty();

            if (ImGui::Selectable(tr("<ルートTransform>", "<Root Transform>"), usesRootTransform)) {
               settings.attachConfig.boneName.clear();
               hasSelectedJoint = true;
            }

            if (usesRootTransform) {
               ImGui::SetItemDefaultFocus();
            }

            if (ownerSkeleton) {
               for (const Joint& joint : ownerSkeleton->GetJoints()) {
                  size_t hierarchyDepth = 0;
                  std::optional<int32_t> parentIndex = joint.parent;

                  while (parentIndex && hierarchyDepth < ownerSkeleton->GetJoints().size()) {
                     ++hierarchyDepth;
                     const int32_t index = *parentIndex;

                     if (index < 0 || static_cast<size_t>(index) >= ownerSkeleton->GetJoints().size()) {
                        break;
                     }

                     parentIndex = ownerSkeleton->GetJoints()[static_cast<size_t>(index)].parent;
                  }

                  const std::string jointLabel = std::string(hierarchyDepth * 2, ' ') + joint.name;
                  ImGui::PushID(joint.index);
                  const bool isSelected = settings.attachConfig.boneName == joint.name;

                  if (ImGui::Selectable(jointLabel.c_str(), isSelected)) {
                     settings.attachConfig.boneName = joint.name;
                     hasSelectedJoint = true;
                  }

                  if (isSelected) {
                     ImGui::SetItemDefaultFocus();
                  }

                  ImGui::PopID();
               }
            } else {
               ImGui::TextDisabled("%s", tr("スケルトンを持つモデルが必要です", "A model with a skeleton is required"));
            }

            ImGui::EndCombo();
         }

         if (ownerSkeleton) {
            ImGui::TextDisabled("%s: %zu", tr("ジョイント数", "Joint Count"), ownerSkeleton->GetJoints().size());
         }

         if (!hasSelectedJoint) {
            ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.25f, 1.0f), "%s",
               tr("選択中のジョイントは現在のモデルに存在しません",
                  "The selected joint does not exist in the current model"));
         }

         ApplySlotSettings(slot);
         if (slot.particleSystem) {
            ImGui::SeparatorText(tr("パーティクルシステム (実行中)", "ParticleSystem (Live)"));
         }
      }

      ImGui::PopID();
   }

   if (removeIdx >= 0) {
      RemoveSlot(removeIdx);
   }

   ImGui::Spacing();
}
#endif

} // namespace GameEngine
