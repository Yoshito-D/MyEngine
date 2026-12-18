#include "GameProject/App/Component/Race/UI/RaceResultUIComponent.h"
#include "GameEngine/Editor/ParameterAssetEditor.h"

#include "GameProject/App/Component/Race/RaceManagerComponent.h"
#include "GameProject/App/Component/Race/UI/RaceTimeFormatting.h"
#include "GameProject/App/Component/UI/MenuScreen.h"
#include "GameEngine/Framework/EngineContext.h"
#include "GameEngine/Object/Component/Audio/AudioSourceComponent.h"
#include "GameEngine/Object/Component/Rendering/MaterialComponent.h"
#include "GameEngine/Object/Component/UI/UITextComponent.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Scene/SceneWorld.h"
#include "GameEngine/UI/UIComponents.h"
#include <cstddef>
#include <format>

#ifdef USE_IMGUI
#include "GameEngine/Editor/EditorReferenceWidgets.h"
#include "GameEngine/Editor/ImGui/ImGuiManager.h"
#endif

namespace App {

void RaceResultUIComponent::OnSceneLoaded(GameEngine::SceneWorld& sceneWorld) {
   world_ = &sceneWorld;
   screenId_.clear();
   selectedElementId_.clear();

   // 実行時ロードではOnReferencesChangedが自動では呼ばれないため、ここからも参照を解決する。
   OnReferencesChanged(sceneWorld);
}

void RaceResultUIComponent::OnReferencesChanged(GameEngine::SceneWorld& sceneWorld) {
   // シーン再読み込み後に破棄済みオブジェクトを参照しないよう、保存済みIDから解決し直す。
   raceManager_ = nullptr;

   if (auto* managerObject = sceneWorld.FindObjectById(raceManagerId_)) {
      raceManager_ = managerObject->GetComponent<RaceManagerComponent>();
   }
}

void RaceResultUIComponent::Update(float deltaTime) {
   if (!world_ || !HasOwner()) return;

   if (!raceManager_ || raceManager_->GetState() != RaceManagerComponent::State::Finished) {
      if (!screenId_.empty()) {
         CloseResult();
      }
      return;
   }

   if (screenId_.empty()) {
      ShowResult();
      return;
   }

   if (transitionFailed_ != raceManager_->HasAutoSceneChangeFailed()) {
      UpdateMessage();
   }

   auto& ui = world_->GetUI();
   constexpr const char* kOptions[] = {"restart", "title"};
   UpdateSelectionVisuals(ui, screenId_, kOptions, deltaTime);
   const auto focused = ui.GetFocusedElementId(screenId_);

   if (!focused.empty() && focused != selectedElementId_) {
      if (!selectedElementId_.empty()) {
         if (auto* source = GetOwner().GetComponent<GameEngine::AudioSourceComponent>()) {
            source->PlayOneShot("cursor");
         }
      }
      selectedElementId_ = focused;
   }
}

void RaceResultUIComponent::ShowResult() {
   constexpr const char* kScreenAsset = "game/ui/RaceResult.json";
   auto& ui = world_->GetUI();
   screenId_ = ui.InstantiateScreen(kScreenAsset);

   if (screenId_.empty()) {
      Logger::Fail(std::format("Cannot instantiate {}: {}", kScreenAsset, ui.GetLastError()), Logger::LogChannel::Game);
   }

   auto& time = RequireElement<GameEngine::UITextComponent>(ui, screenId_, "time");
   time.SetText(FormatRaceTime(raceManager_->GetElapsedTime()));

   // RaceManagerが保持する昇順の記録を、その並びを崩さず順位表示へ変換する。
   const auto& bestTimes = raceManager_->GetBestTimes();

   // 記録数にかかわらず固定枠を表示し、リザルトUIの高さが変動しないようにする。
   for (size_t index = 0; index < RaceManagerComponent::kBestTimeCount; ++index) {
      auto& row = RequireElement<GameEngine::UITextComponent>(ui, screenId_, std::format("best{}", index + 1));
      row.SetText(index < bestTimes.size() ? FormatRaceTime(bestTimes[index]) : "--:--.---");
   }

   if (const auto rank = raceManager_->GetResultRank()) {
      const auto key = std::format("row{}", *rank);
      auto* background = RequireElement<GameEngine::MaterialComponent>(ui, screenId_, key).EditMaterial();
      if (!background) {
         Logger::Fail(std::format("Missing material on {} in {}", key, kScreenAsset), Logger::LogChannel::Game);
      }

      // クリアタイムと同じ色で行を塗り、色だけに頼らず今回の記録を示す。
      auto& label = RequireElement<GameEngine::UITextComponent>(ui, screenId_, std::format("rank{}", *rank));
      auto& value = RequireElement<GameEngine::UITextComponent>(ui, screenId_, std::format("best{}", *rank));
      const auto ink = background->GetColor();
      background->SetColor(time.GetStyle().color);
      label.SetText(label.GetText() + "　今回");
      label.SetColor(ink);
      value.SetColor(ink);
   }

   UpdateMessage();
   RequireElement<GameEngine::UIButtonComponent>(ui, screenId_, "title")
      .SetOnClick([this]() { ConfirmSelection(false); });
   RequireElement<GameEngine::UIButtonComponent>(ui, screenId_, "restart")
      .SetOnClick([this]() { ConfirmSelection(true); });

   // ゴールしたフレームのジャンプ入力を決定に使わないよう、画面を開く際の入力抑制を利用する。
   if (!ui.Push(screenId_)) {
      Logger::Fail("Cannot open result screen " + screenId_, Logger::LogChannel::Game);
   }
}

void RaceResultUIComponent::UpdateMessage() {
   transitionFailed_ = raceManager_->HasAutoSceneChangeFailed();
   std::string message;

   if (raceManager_->HasRecordUpdateFailed()) {
      message = "記録を保存できませんでした。";
   }
   if (transitionFailed_) {
      message += "次のシーンを開けませんでした。";
   }

   RequireElement<GameEngine::UITextComponent>(world_->GetUI(), screenId_, "message").SetText(message);
}

void RaceResultUIComponent::ConfirmSelection(bool restart) {
   if (!raceManager_ || GameEngine::EngineContext::IsSceneTransitioning()) return;

   const bool accepted = restart ? raceManager_->RequestRestart()
                                 : GameEngine::EngineContext::RequestSceneChange(titleScene_) ==
                                      GameEngine::SceneRequestStatus::Accepted;

   if (accepted) {
      if (auto* source = GetOwner().GetComponent<GameEngine::AudioSourceComponent>()) {
         source->PlayOneShot("decision");
      }
   }
}

void RaceResultUIComponent::OnDisable() {
   CloseResult();
}

void RaceResultUIComponent::CloseResult() {
   if (!world_ || screenId_.empty()) return;

   world_->GetUI().RemoveScreen(screenId_);
   screenId_.clear();
   selectedElementId_.clear();
}

void RaceResultUIComponent::OnDetach() {
   world_ = nullptr;
   raceManager_ = nullptr;
}

nlohmann::json RaceResultUIComponent::Serialize() const {
   return nlohmann::json{{"raceManagerId", raceManagerId_}, {"titleScene", titleScene_}};
}

nlohmann::json RaceResultUIComponent::GetSharedParameters() const {
   return ExtractSharedParameters({"raceManagerId", "titleScene"});
}

void RaceResultUIComponent::Deserialize(const nlohmann::json& data) {
   ReadParameters(data);
}

void RaceResultUIComponent::ApplySharedParameters(const nlohmann::json& data) {
   ReadParameters(data);
}

void RaceResultUIComponent::ReadParameters(const nlohmann::json& data) {
   if (!data.is_object()) return;

   if (data.contains("raceManagerId") && data.at("raceManagerId").is_string()) {
      raceManagerId_ = data.at("raceManagerId").get<std::string>();
   }

   if (data.contains("titleScene") && data.at("titleScene").is_string()) {
      titleScene_ = data.at("titleScene").get<std::string>();
   }
}

#ifdef USE_IMGUI
void RaceResultUIComponent::DrawInspector() {
   const std::string header = GameEngine::MakeObjectComponentHeaderLabel(kTypeName);

   if (!GameEngine::DrawParameterInspectorHeader(header.c_str())) return;

   GameEngine::EditorUI::ObjectReference("Race Manager", raceManagerId_, "RaceManagerComponent");
   GameEngine::EditorUI::SceneReference("Title Scene", titleScene_);
   ImGui::Text("Resolved: %s", raceManager_ ? "true" : "false");
}
#endif

} // namespace App
