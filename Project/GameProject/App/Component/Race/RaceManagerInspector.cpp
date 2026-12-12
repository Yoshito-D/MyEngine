#include "GameEngine/pch.h"
#ifdef USE_IMGUI
#include "GameProject/App/Component/Race/RaceManagerComponent.h"
#include "GameEngine/Editor/ParameterAssetEditor.h"
#include <cstdint>
#include "GameEngine/Framework/EngineContext.h"
#include "GameEngine/Editor/EditorReferenceWidgets.h"
#include "GameEngine/Editor/ImGui/ImGuiHelper.h"
#include "GameEngine/Editor/ImGui/ImGuiManager.h"

namespace App {
namespace {
void DrawIntroInspector(StageIntroSettings& settings) {
   if (!ImGui::TreeNode(GameEngine::LocalizeEditorText("ステージ紹介", "Stage Intro"))) return;

   ImGui::Checkbox(GameEngine::LocalizeEditorText("ステージ紹介を再生", "Enable Stage Intro"), &settings.enabled);
   GameEngine::EditorUI::CameraReference(
      GameEngine::LocalizeEditorText("導入専用カメラ", "Intro Camera"), settings.cameraId);
   ImGui::DragFloat(GameEngine::LocalizeEditorText("ゴール紹介の移動時間（秒）", "Goal Focus Move Seconds"),
      &settings.goalFocusSeconds, 0.1f, 0.0f, 120.0f);
   ImGui::DragFloat(
      GameEngine::LocalizeEditorText("移動時間（秒）", "Move Seconds"), &settings.moveSeconds, 0.1f, 0.0f, 120.0f);
   ImGui::DragFloat(GameEngine::LocalizeEditorText("暗転時間（秒）", "Fade Out Seconds"), &settings.fadeOutSeconds,
      0.05f, 0.0f, 10.0f);
   ImGui::DragFloat(
      GameEngine::LocalizeEditorText("明転時間（秒）", "Fade In Seconds"), &settings.fadeInSeconds, 0.05f, 0.0f, 10.0f);

   auto drawPose = [](const char* id, const char* captureLabel, std::optional<GameEngine::CameraState>& pose) {
      ImGui::PushID(id);

      if (ImGui::Button(captureLabel)) {
         if (const auto* brain = GameEngine::EngineContext::GetActiveBrain()) {
            // ビュー行列指定のカメラもTRSへ揃え、画面で確認した構図をそのまま保存する。
            pose = GameEngine::CameraState::Lerp(brain->GetCurrentState(), brain->GetCurrentState(), 0.0f);
         }
      }

      if (pose) {
         ImGui::DragFloat3(GameEngine::LocalizeEditorText("位置", "Position"), &pose->transform.translation.x, 1.0f);
         auto degrees = pose->transform.GetActiveEuler() * GameEngine::MathConstants::kRadiansToDegrees;

         if (ImGui::DragFloat3(GameEngine::LocalizeEditorText("回転（度）", "Rotation (deg)"), &degrees.x, 0.1f)) {
            pose->transform.SetRotationEuler(degrees * GameEngine::MathConstants::kDegreesToRadians);
         }

         ImGui::SliderAngle(GameEngine::LocalizeEditorText("画角（度）", "FOV (deg)"), &pose->fov, 1.0f, 179.0f);
      } else {
         ImGui::TextUnformatted(GameEngine::LocalizeEditorText("構図が未保存です。", "Pose has not been captured."));
      }

      ImGui::PopID();
   };

   ImGui::Separator();
   ImGui::TextUnformatted(GameEngine::LocalizeEditorText("1. ゴール紹介（横移動）", "1. Goal Focus (Sideways Pass)"));
   drawPose("GoalFocusStartPose",
      GameEngine::LocalizeEditorText(
         "現在のカメラをゴール紹介の始点として保存", "Capture Current Camera for Goal Focus Start"),
      settings.goalFocusStartPose);
   drawPose("GoalFocusEndPose",
      GameEngine::LocalizeEditorText(
         "現在のカメラをゴール紹介の終点として保存", "Capture Current Camera for Goal Focus End"),
      settings.goalFocusEndPose);
   ImGui::Separator();
   ImGui::TextUnformatted(GameEngine::LocalizeEditorText("2. ゴールからスタートへ移動", "2. Goal to Start"));
   drawPose("GoalPose",
      GameEngine::LocalizeEditorText("現在のカメラを移動始点として保存", "Capture Current Camera for Move Start"),
      settings.goalPose);
   drawPose("StartPose",
      GameEngine::LocalizeEditorText("現在のカメラを移動終点として保存", "Capture Current Camera for Move End"),
      settings.startPose);

   if (settings.enabled && !settings.IsValid()) {
      ImGui::TextWrapped(GameEngine::LocalizeEditorText(
         "ゴール紹介と俯瞰移動、それぞれの始点・終点を保存してください。未設定時は導入を省略します。",
         "Capture both endpoints for the goal focus and overview shots. Invalid settings skip the intro."));
   }

   ImGui::TreePop();
}
}

void RaceManagerComponent::DrawInspector() {
   const std::string header = GameEngine::MakeObjectComponentHeaderLabel(kTypeName);

   if (!GameEngine::DrawParameterInspectorHeader(header.c_str())) return;

   std::array<const char*, std::size(kStartModes)> modeLabels{};
   std::ranges::transform(kStartModes, modeLabels.begin(), &StartPresentation::name);
   std::int32_t mode = static_cast<std::int32_t>(startMode_);

   if (ImGui::Combo("Start Mode", &mode, modeLabels.data(), static_cast<int>(modeLabels.size()))) {
      startMode_ = kStartModes[mode].mode;
   }

   ImGui::DragFloat("Countdown Seconds", &countdownSeconds_, 0.1f, 0.0f, 60.0f);
   DrawIntroInspector(introSettings_);
   ImGui::DragFloat("Start Camera Blend Seconds", &startCameraBlendSeconds_, 0.05f, 0.0f, 10.0f);
   auto easingIndex = static_cast<std::int32_t>(startCameraBlendEasing_);

   if (ImGui::Combo("Start Camera Blend Easing", &easingIndex, kCameraBlendEasingNames.data(),
          static_cast<std::int32_t>(kCameraBlendEasingNames.size()))) {
      startCameraBlendEasing_ = static_cast<GameEngine::CinemachineBrain::BlendEasing>(easingIndex);
   }

   ImGui::Checkbox("Use Countdown Camera Pose", &useCountdownCameraPose_);

   if (ImGui::Button("Capture Current Camera for Countdown")) {
      if (const auto* brain = GameEngine::EngineContext::GetActiveBrain()) {
         // 追従カメラのビュー行列指定もTRSへ正規化し、見えている姿勢を保存する。
         const auto state = GameEngine::CameraState::Lerp(brain->GetCurrentState(), brain->GetCurrentState(), 0.0f);
         countdownCameraPosition_ = state.transform.translation;
         countdownCameraRotation_ = state.transform.GetActiveEuler();
         countdownCameraFov_ = state.fov;
         useCountdownCameraPose_ = true;
      }
   }

   if (useCountdownCameraPose_) {
      ImGui::DragFloat3("Countdown Camera Position", &countdownCameraPosition_.x, 0.1f);
      auto rotationDegrees = countdownCameraRotation_ * GameEngine::MathConstants::kRadiansToDegrees;

      if (ImGui::DragFloat3("Countdown Camera Rotation (deg)", &rotationDegrees.x, 0.1f)) {
         countdownCameraRotation_ = rotationDegrees * GameEngine::MathConstants::kDegreesToRadians;
      }

      ImGui::SliderAngle("Countdown Camera FOV (deg)", &countdownCameraFov_, 1.0f, 179.0f);
      ImGui::TextWrapped("Save the scene to keep the countdown camera pose and start blend time.");
   }

   ImGui::DragFloat("Start Text Duration", &startTextDuration_, 0.05f, 0.0f, 60.0f);
   std::int32_t count = static_cast<std::int32_t>(std::min(checkpointCount_, size_t{100000}));

   if (ImGui::InputInt("Checkpoint Count", &count)) {
      checkpointCount_ = static_cast<size_t>(std::max(count, 0));
   }

   GameEngine::EditorUI::ObjectReference("Player", playerObjectId_, "TransformComponent");
   GameEngine::EditorUI::CameraReference("Finish Camera", finishCameraId_);
   GameEngine::EditorUI::SceneReference("Restart Scene", restartScene_);
   GameEngine::EditorUI::SceneReference("Next Scene", nextScene_);
   GameEngine::ImGuiHelper::DrawInputString("Record Key", recordKey_);
   GameEngine::ImGuiHelper::DrawInputString("Record File", recordFile_);
   ImGui::Checkbox("Lock Player During Countdown", &lockPlayerDuringCountdown_);
   ImGui::Checkbox("Lock Player On Finish", &lockPlayerOnFinish_);
   ImGui::DragFloat("Finish Delay", &finishDelay_, 0.1f, 0.0f, 60.0f);
   static const char* stateNames[] = {"Waiting", "Intro", "Countdown", "Running", "Finished"};
   ImGui::Text("State: %s", stateNames[static_cast<std::int32_t>(GetState())]);
   ImGui::Text("Time: %.3f", progress_.Elapsed());
   ImGui::Text("Checkpoint: %zu / %zu", progress_.NextCheckpoint(), checkpointCount_);

   for (size_t index = 0; index < records_.GetBestTimes().size(); ++index) {
      ImGui::Text("Best %zu: %.3f", index + 1, records_.GetBestTimes()[index]);
   }

   if (ImGui::Button("Restart State")) {
      Restart();
   }
}
} // namespace App
#endif
