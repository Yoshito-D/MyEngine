#include "GameProject/App/Component/Title/TitleStartComponent.h"
#include <algorithm>

#include "GameProject/App/Component/UI/MenuSelectionAnimationComponent.h"
#include "GameProject/App/Component/UI/PauseMenuComponent.h"
#include "GameEngine/Framework/EngineContext.h"
#include "GameEngine/Math/Functions/EasingFunctions.h"
#include "GameEngine/Object/Component/Audio/AudioSourceComponent.h"
#include "GameEngine/Object/Component/Base/TransformComponent.h"
#include "GameEngine/Object/Component/UI/UITextComponent.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Scene/SceneWorld.h"
#include "GameEngine/Utility/JsonValue.h"
#include "GameEngine/Utility/Logger.h"
#include <Windows.h>
#include <cstddef>

#ifdef USE_IMGUI
#include "GameEngine/Editor/EditorReferenceWidgets.h"
#include "GameEngine/Editor/ImGui/ImGuiManager.h"
#endif

namespace App {
TitleStartComponent::TitleStartComponent() {
   ConfigureStates();
}

void TitleStartComponent::ConfigureStates() {
   stateMachine_.AddState(State::Intro,
      {.onUpdate = [this](float seconds) { UpdateIntro(seconds); }, .onExit = [this]() { RestoreTitleText(); }});
   stateMachine_.AddState(State::Main, {.onUpdate = [this](float) { UpdateMainMenu(); }});
   stateMachine_.AddState(State::StartSelection, {.onUpdate = [this](float) { UpdateStartSelection(); }});
   // 演出中にSelectで表示状態を戻さず、完了を確認してから次のメニューへ切り替える。
   stateMachine_.AddState(State::OpeningStartMenu, {.onUpdate = [this](float) {
      if (GetAnimation()->IsReactionComplete()) {
         stateMachine_.RequestState(State::StartSelection);
      }
   }});
   stateMachine_.AddState(State::OpeningSettings, {.onUpdate = [this](float) {
      if (GetAnimation()->IsReactionComplete()) {
         OpenSettings();
      }
   }});
   stateMachine_.AddState(State::Settings, {.onUpdate =
                                                 [this](float) {
                                                    const auto* menu = GetOwner().GetComponent<PauseMenuComponent>();

                                                    if (!menu || !menu->IsSettingsVisible()) {
                                                       stateMachine_.RequestState(State::Main);
                                                    }
                                                 },
                                              .onExit = [this]() { RestoreTitleText(); }});
   stateMachine_.AddState(State::Quitting, {.onUpdate = [this](float) {
      if (GetAnimation()->IsReactionComplete()) {
         stateMachine_.RequestState(State::Exiting);
      }
   }});
   stateMachine_.AddState(State::StartingScene, {.onUpdate = [this](float) {
      // 暗転後もタイトルが残っていれば、表示が戻ってから選択を再開する。
      if (!GameEngine::EngineContext::IsSceneTransitioning()) {
         stateMachine_.RequestState(State::StartSelection);
      }
   }});
   stateMachine_.AddState(State::Exiting, {.onEnter = [this]() { ExitApplication(); }});
   stateMachine_.SetTransitionRule(State::Intro, {State::Main});
   stateMachine_.SetTransitionRule(State::Main, {State::OpeningStartMenu, State::OpeningSettings, State::Quitting});
   stateMachine_.SetTransitionRule(State::StartSelection, {State::Main, State::StartingScene});
   stateMachine_.SetTransitionRule(State::OpeningStartMenu, {State::StartSelection});
   stateMachine_.SetTransitionRule(State::OpeningSettings, {State::Settings, State::Main});
   stateMachine_.SetTransitionRule(State::Settings, {State::Main});
   stateMachine_.SetTransitionRule(State::Quitting, {State::Exiting});
   stateMachine_.SetTransitionRule(State::StartingScene, {State::StartSelection});
   stateMachine_.SetTransitionRule(State::Exiting, {});
   stateMachine_.SetTransitionCallback([this](State previous, State next) {
      // タイトル名の登場後もメニュー間の移動時と同じ表示演出を使う。
      if (next == State::Main || next == State::StartSelection) {
         if (previous != State::Settings && previous != State::OpeningSettings) {
            navigation_.Select(-1);
         }

         RevealMenu(*GetAnimation());
      }
   });
}

void TitleStartComponent::OnSceneLoaded(GameEngine::SceneWorld&) {
   stateMachine_.Stop();
   navigation_.Select(-1);
   navigation_.ResetInput();
   introElapsed_ = 0.0f;
   stateMachine_.Start(introDuration_ > 0.0f ? State::Intro : State::Main);
}

void TitleStartComponent::OnDetach() {
   RestoreTitleText();
}

MenuSelectionAnimationComponent* TitleStartComponent::GetAnimation() {
   return HasOwner() ? GetOwner().GetComponent<MenuSelectionAnimationComponent>() : nullptr;
}

void TitleStartComponent::Update(float deltaTime) {
   auto* animation = GetAnimation();

   if (!animation || !animation->IsEnabled()) return;

   stateMachine_.Update(deltaTime);
   // 同じ決定入力を遷移先でも消費せず、入場処理だけをこのフレームに反映する。
   stateMachine_.ResolveRequests();
}

void TitleStartComponent::UpdateIntro(float deltaTime) {
   auto* text = GetTitleText();
   auto* transform = text ? text->GetOwner().GetComponent<GameEngine::TransformComponent>() : nullptr;

   if (!transform) {
      Logger::Error("Title intro requires UIText and Transform: " + titleTextId_, Logger::LogChannel::Game);
      stateMachine_.RequestState(State::Main);
      return;
   }

   // 編集中の配置は変えず、再生開始時のサイズと不透明度を基準にする。
   auto pose = transform->GetLocalPose();

   if (!titleScale_) {
      titleScale_ = GameEngine::Vector2{pose.scale.x, pose.scale.y};
      titleOpacity_ = text->GetStyle().color.w;
   }

   // シーン読み込みを含む最初のフレームで演出が終わらないよう、暗転が明けてから進める。
   if (GameEngine::EngineContext::IsSceneTransitioning()) {
      text->SetOpacity(0.0f);
      return;
   }

   introElapsed_ += deltaTime;
   const auto& confirm = GameEngine::EngineContext::GetInputActionState("UI", "UI.Confirm", 0);

   // 決定で演出を省略しても、同じ入力で「はじめる」を選ばない。
   if (introElapsed_ >= introDuration_ || confirm.triggered) {
      stateMachine_.RequestState(State::Main);
      return;
   }

   const float progress = introElapsed_ / introDuration_;
   const auto scale = *titleScale_ * GameEngine::Easing::EaseOutBack(introStartScale_, 1.0f, progress);
   pose.scale.x = scale.x;
   pose.scale.y = scale.y;
   transform->ApplyLocalPose(pose);
   text->SetOpacity(GameEngine::Easing::EaseOutCubic(0.0f, *titleOpacity_, progress));
}

void TitleStartComponent::UpdateMainMenu() {
   auto* animation = GetAnimation();

   if (ReadMenuInput(*animation) != MenuInput::Confirm || !ConfirmSelection(*animation)) return;

   const auto index = navigation_.GetSelectedIndex();
   const auto& item = kMainMenu[index];
   Logger::GameInfo(std::string("Title menu selected: ") + item.name);
   stateMachine_.RequestState(item.value);
}

void TitleStartComponent::UpdateStartSelection() {
   auto* animation = GetAnimation();
   const auto input = ReadMenuInput(*animation);

   if (input == MenuInput::Cancel) {
      if (auto* audioSource = GetOwner().GetComponent<GameEngine::AudioSourceComponent>()) {
         audioSource->PlayOneShot("cursor");
      }

      stateMachine_.RequestState(State::Main);
      return;
   }

   if (input != MenuInput::Confirm) return;

   const auto index = static_cast<size_t>(navigation_.GetSelectedIndex());

   if (index >= std::size(kStartMenu)) return;

   const auto& selectedScene = startScenes_[index];

   // 空の遷移先や、演出対象を失った項目は決定できない状態として扱う。
   if (selectedScene.empty() || !ConfirmSelection(*animation)) return;

   if (GameEngine::EngineContext::RequestSceneChange(selectedScene) == GameEngine::SceneRequestStatus::Accepted) {
      Logger::GameInfo("Title start selected: " + selectedScene);
      stateMachine_.RequestState(State::StartingScene);
   } else {
      RevealMenu(*animation);
   }
}

void TitleStartComponent::OpenSettings() {
   auto* menu = GetOwner().GetComponent<PauseMenuComponent>();

   if (!menu || !menu->OpenSettings()) {
      stateMachine_.RequestState(State::Main);
      return;
   }

   // 画面が重なる間はタイトル名を隠し、閉じたときに元の不透明度を戻す。
   if (auto* text = GetTitleText()) {
      titleOpacity_ = text->GetStyle().color.w;
      text->SetOpacity(0.0f);
   }

   stateMachine_.RequestState(State::Settings);
}

GameEngine::UITextComponent* TitleStartComponent::GetTitleText() {
   auto* world = GetOwner().GetWorld();
   auto* object = world ? world->FindObjectById(titleTextId_) : nullptr;
   return object ? object->GetComponent<GameEngine::UITextComponent>() : nullptr;
}

void TitleStartComponent::RestoreTitleText() {
   if (!titleOpacity_) return;

   if (auto* text = GetTitleText()) {
      text->SetOpacity(*titleOpacity_);

      if (auto* transform = text->GetOwner().GetComponent<GameEngine::TransformComponent>(); titleScale_ && transform) {
         auto pose = transform->GetLocalPose();
         pose.scale.x = titleScale_->x;
         pose.scale.y = titleScale_->y;
         transform->ApplyLocalPose(pose);
      }
   }

   titleScale_.reset();
   titleOpacity_.reset();
}

TitleStartComponent::MenuInput TitleStartComponent::ReadMenuInput(MenuSelectionAnimationComponent& animation) {
   // 表示される前の項目への決定や、押し続けによる次画面への入力持ち越しを防ぐ。
   if (animation.IsRevealing()) {
      return MenuInput::None;
   }

   const auto optionCount = GetMenuLabels().size();

   // 初回の選択は全コンポーネントの参照解決後に行い、ロード時の通知順序に依存させない。
   if (navigation_.GetSelectedIndex() < 0 ||
       !animation.IsOptionAvailable(static_cast<std::size_t>(navigation_.GetSelectedIndex()))) {
      navigation_.Select(-1);
      navigation_.Move(animation, 1, optionCount);

      // 表示できる項目がないままシーン遷移だけを受け付けない。
      if (navigation_.GetSelectedIndex() < 0) {
         return MenuInput::None;
      }
   }

   auto* audioSource = GetOwner().GetComponent<GameEngine::AudioSourceComponent>();
   animation.Select(navigation_.GetSelectedIndex(), false);
   RefreshSelectionText(animation);
   const auto& cancelAction = GameEngine::EngineContext::GetInputActionState("UI", "UI.Cancel", 0);

   if (stateMachine_.GetCurrentState() == State::StartSelection && cancelAction.triggered) {
      return MenuInput::Cancel;
   }

   const auto& navigationAction = GameEngine::EngineContext::GetInputActionState("UI", "UI.Navigate", 0);
   const auto navigationDirection = navigation_.ReadDirection(navigationAction.value.x);
   if (navigation_.Move(animation, navigationDirection, optionCount)) {
      animation.Select(navigation_.GetSelectedIndex());
      RefreshSelectionText(animation);

      if (audioSource) {
         audioSource->PlayOneShot("cursor");
      }
   }

   const auto& confirmAction = GameEngine::EngineContext::GetInputActionState("UI", "UI.Confirm", 0);
   return confirmAction.triggered ? MenuInput::Confirm : MenuInput::None;
}

bool TitleStartComponent::ConfirmSelection(MenuSelectionAnimationComponent& animation) {
   if (!animation.ConfirmSelection()) {
      return false;
   }

   if (auto* audioSource = GetOwner().GetComponent<GameEngine::AudioSourceComponent>()) {
      audioSource->PlayOneShot("decision");
   }

   return true;
}

void TitleStartComponent::ExitApplication() {
#ifdef USE_IMGUI
   // エディターではゲームの再生を終了し、編集中のシーンへ戻す。
   GameEngine::EngineContext::RequestPlayModeStop();
#else
   PostQuitMessage(0);
#endif
}

nlohmann::json TitleStartComponent::Serialize() const {
   nlohmann::json data{
      {"titleTextId", titleTextId_}, {"introDuration", introDuration_}, {"introStartScale", introStartScale_}};

   for (size_t index = 0; index < startScenes_.size(); ++index) {
      data[kStartMenu[index].sceneKey] = startScenes_[index];
   }

   return data;
}

void TitleStartComponent::Deserialize(const nlohmann::json& data) {
   if (!data.is_object()) return;

   const float duration = GameEngine::JsonValue::ReadFloat(data, "introDuration", introDuration_);
   const float startScale = GameEngine::JsonValue::ReadFloat(data, "introStartScale", introStartScale_);

   if (duration < 0.0f || startScale < 0.0f || startScale > 1.0f) {
      Logger::Fail(
         "TitleStartComponent requires introDuration >= 0 and introStartScale in [0, 1]", Logger::LogChannel::Game);
   }

   introDuration_ = duration;
   introStartScale_ = startScale;

   for (size_t index = 0; index < startScenes_.size(); ++index) {
      const auto scene = data.find(kStartMenu[index].sceneKey);

      if (scene != data.end() && scene->is_string()) {
         startScenes_[index] = scene->get<std::string>();
      }
   }

   if (data.contains("titleTextId") && data.at("titleTextId").is_string()) {
      titleTextId_ = data.at("titleTextId").get<std::string>();
   }
}

void TitleStartComponent::RevealMenu(MenuSelectionAnimationComponent& animation) {
   animation.Hide();

   if (!animation.Reveal(navigation_.GetSelectedIndex())) {
      navigation_.Select(-1);
      navigation_.Move(animation, 1, GetMenuLabels().size());
      animation.Reveal(navigation_.GetSelectedIndex());
   }

   RefreshSelectionText(animation);
}

std::span<const char* const> TitleStartComponent::GetMenuLabels() const {
   static constexpr auto kMainLabels = GameEngine::NamedValueLabels(kMainMenu);
   static constexpr auto kStartLabels = [] {
      std::array<const char*, std::size(kStartMenu)> labels{};
      std::ranges::transform(kStartMenu, labels.begin(), &StartOption::label);
      return labels;
   }();

   if (stateMachine_.GetCurrentState() == State::StartSelection) {
      return kStartLabels;
   }

   return kMainLabels;
}

void TitleStartComponent::RefreshSelectionText(MenuSelectionAnimationComponent& animation) {
   const auto labels = GetMenuLabels();

   for (std::size_t index = 0; index < labels.size(); ++index) {
      if (auto* text = animation.GetOptionText(index)) {
         text->SetText(labels[index]);
         const float brightness = navigation_.GetSelectedIndex() == static_cast<std::int32_t>(index) ? 1.0f : 0.45f;
         auto color = text->GetStyle().color;
         color.x = brightness;
         color.y = brightness;
         color.z = brightness;
         text->SetColor(color);
      }
   }
}

#ifdef USE_IMGUI
void TitleStartComponent::DrawInspector() {
   const std::string header = GameEngine::MakeObjectComponentHeaderLabel(kTypeName);

   if (!ImGui::CollapsingHeader(header.c_str())) return;

   for (size_t index = 0; index < startScenes_.size(); ++index) {
      GameEngine::EditorUI::SceneReference(kStartMenu[index].editorLabel, startScenes_[index]);
   }

   GameEngine::EditorUI::ObjectReference("Title Text", titleTextId_, "UITextComponent");
   ImGui::DragFloat("Intro Duration", &introDuration_, 0.01f, 0.0f, 3.0f, "%.2f s", ImGuiSliderFlags_AlwaysClamp);
   ImGui::SliderFloat("Intro Start Scale", &introStartScale_, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
   const auto state = stateMachine_.GetCurrentState();
   const bool startMenu = state == State::StartSelection || state == State::StartingScene;
   const bool requested = state == State::StartingScene || state == State::Exiting;
   const bool settings = state == State::OpeningSettings || state == State::Settings;
   const char* menu = startMenu ? "Start Selection" : (settings ? "Settings" : "Main");
   ImGui::Text("Menu: %s", state == State::Intro ? "Intro" : menu);
   ImGui::Text("Selected Option: %d", navigation_.GetSelectedIndex());
   ImGui::Text("Start Requested: %s", requested ? "true" : "false");
}
#endif

} // namespace App
