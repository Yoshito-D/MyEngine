#include "GameEngine/pch.h"
#include "GameProject/App/Component/Tutorial/TutorialProgressComponent.h"
#include "GameEngine/Editor/ParameterAssetEditor.h"
#ifdef USE_IMGUI
#include "GameEngine/Editor/EditorReferenceWidgets.h"
#include "GameEngine/Editor/ImGui/ImGuiManager.h"
#endif

namespace App {
#ifdef USE_IMGUI
void TutorialProgressComponent::DrawInspector() {
   const std::string header = GameEngine::MakeObjectComponentHeaderLabel(kTypeName);

   if (!GameEngine::DrawParameterInspectorHeader(header.c_str())) return;

   GameEngine::EditorUI::ObjectReference("Player", playerObjectId_, "TransformComponent");
   GameEngine::EditorUI::ObjectReference("Target Planet", targetPlanetObjectId_, "SphericalGravityAttractor");
   GameEngine::EditorUI::ObjectReference("Goal", goalObjectId_, "TriggerVolumeComponent");
   GameEngine::EditorUI::ObjectReference("Guide Heading", guideIds_.headingObjectId, "UITextComponent");
   GameEngine::EditorUI::ObjectReference("Feedback Text", guideIds_.feedbackObjectId, "UITextComponent");
   GameEngine::EditorUI::ObjectReference("Prompt Text", guideIds_.promptObjectId, "UITextComponent");
   GameEngine::EditorUI::ObjectReference("Next Prompt Text", guideIds_.nextPromptObjectId, "UITextComponent");
   GameEngine::EditorUI::ObjectReference("Next Meter Track", guideIds_.nextMeterTrackObjectId, "RenderComponent");
   GameEngine::EditorUI::ObjectReference("Next Meter Fill", guideIds_.nextMeterFillObjectId, "RenderComponent");
   GameEngine::EditorUI::ObjectReference("Guide Backdrop", guideIds_.backdropObjectId, "MaterialComponent");
   for (size_t side = 0; side < guideIds_.backdropFrameObjectIds.size(); ++side) {
      const std::string label = std::string("Guide Frame ") + kFrameFlowSides[side];
      GameEngine::EditorUI::ObjectReference(label.c_str(), guideIds_.backdropFrameObjectIds[side], "MaterialComponent");
   }

   GameEngine::EditorUI::SceneReference("Next Scene", nextScene_);
   ImGui::DragFloat("Completion Delay", &completionDelay_, 0.1f, 0.0f, 10.0f, "%.1f s");
   ImGui::DragFloat(
      "Next Hold Duration", &nextHoldDuration_, 0.05f, 0.1f, 5.0f, "%.2f s", ImGuiSliderFlags_AlwaysClamp);
   ImGui::DragFloat("Guide Fade Duration", &guideFadeDuration_, 0.01f, 0.01f, 1.0f, "%.2f s");
   ImGui::DragFloat("Transfer Surface Gap", &transferSurfaceGap_, 0.5f, 10.0f, 150.0f);
   ImGui::Text("Phase: %s  Mini Turbo: %d / %d", GetPhaseName(), miniTurboCount_, kRequiredMiniTurbos);
   ImGui::Text("References: %s", HasRequiredReferences() ? "Ready" : "Missing");
}
#endif
} // namespace App
