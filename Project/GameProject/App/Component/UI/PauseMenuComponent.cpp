#include "GameProject/App/Component/UI/PauseMenuComponent.h"
#include "GameEngine/Object/Component/Audio/AudioSourceComponent.h"
#include "GameProject/App/GameAudioSettings.h"
#include "GameProject/App/Component/UI/IPauseMenuBlocker.h"
#include "GameProject/App/Component/UI/MenuScreen.h"
#include "GameEngine/Audio/Audio.h"
#include "GameEngine/Framework/EngineContext.h"
#include "GameEngine/Object/Component/UI/UITextComponent.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Scene/SceneManager.h"
#include "GameEngine/Scene/SceneWorld.h"
#include "GameEngine/UI/UIAnimationComponent.h"
#include "GameEngine/UI/UIComponents.h"
#include "GameEngine/UI/UISystem.h"
#include "GameEngine/Utility/Logger.h"
#include <format>
#include <utility>

#ifdef USE_IMGUI
#include "GameEngine/Editor/EditorReferenceWidgets.h"
#include "GameEngine/Editor/ImGui/ImGuiManager.h"
#endif

namespace {

constexpr const char* kPauseScreenAsset = "game/ui/PauseMenu.json";
constexpr const char* kSettingsScreenAsset = "game/ui/PauseSettings.json";
constexpr const char* kCursorSlot = "cursor";
constexpr const char* kDecisionSlot = "decision";
constexpr float kVolumePercent = 100.0f;
constexpr float kPausedBgmGain = 0.25f;

}

namespace App {
void PauseMenuComponent::SavePendingAudioSettings() {
   if (!audioSettingsDirty_) return;

   if (const auto* audio = GameEngine::EngineContext::GetAudio()) {
      if (GameAudioSettings::Save(*audio)) {
         audioSettingsDirty_ = false;
      }
   } else {
      Logger::Error("Cannot save audio settings: audio service is unavailable", Logger::LogChannel::Game);
   }
}

void PauseMenuComponent::OnSceneLoaded(GameEngine::SceneWorld& world) {
   world_ = &world;
   pauseScreenId_.clear();
   settingsScreenId_.clear();
   selectionScreenId_.clear();
   selectedElementId_.clear();
}

void PauseMenuComponent::Update(float deltaTime) {
   if (!world_) return;

   auto& ui = world_->GetUI();
   const auto* pauseScreen = world_->FindObjectById(pauseScreenId_);
   const bool showingSettings = IsSettingsVisible();
   const bool showingPause = (pauseScreen && ui.IsUpdateVisible(*pauseScreen)) || showingSettings;
   UpdatePresentation(showingPause, showingSettings);

   constexpr const char* kSettingsKeys[] = {"master", "bgm", "se", "back"};
   constexpr const char* kPauseKeys[] = {"resume", "settings", "restart", "title"};

   if (showingSettings) {
      UpdateSelectionVisuals(ui, settingsScreenId_, kSettingsKeys, deltaTime);
   } else if (showingPause) {
      UpdateSelectionVisuals(ui, pauseScreenId_, kPauseKeys, deltaTime);
   }

   if (settingsOnly_) {
      UpdateSelectionSound(showingSettings ? settingsScreenId_ : std::string{});
      return;
   }

   if (auto* audio = GameEngine::EngineContext::GetAudio()) {
      audio->SetBgmDucking(showingPause ? kPausedBgmGain : 1.0f);
   }

   if (IsPresentationActive()) return;

   UpdateSelectionSound(showingSettings ? settingsScreenId_ : (showingPause ? pauseScreenId_ : std::string{}));

   // 閉じる演出中と入力解放待ちにも新たな画面を重ねず、再開入力の持ち越しを防ぐ。
   if (ui.BlocksGameplayInput() ||
       !GameEngine::EngineContext::GetInputActionState("Gameplay", "Gameplay.Pause").triggered) {
      return;
   }

   // 編集用スナップショットへ実行時画面を混入させないよう、初回操作時にだけ生成する。
   if (pauseScreenId_.empty() && !CreatePauseScreen()) return;

   if (ui.Push(pauseScreenId_)) {
      PlayUISound(kDecisionSlot);
      Logger::GameInfo("Pause menu opened");
   }
}

void PauseMenuComponent::UpdatePresentation(bool showingPause, bool showingSettings) {
   if (!showingPause && !presentationApplied_) return;

   auto& ui = world_->GetUI();
   using Animation = GameEngine::UIAnimationComponent;
   const bool settingsInFront =
      showingSettings &&
      !RequireElement<Animation>(ui, settingsScreenId_, "root").IsPlaying(GameEngine::UIAnimationEvent::Hide);

   if (settingsInFront != settingsWereVisible_) {
      settingsWereVisible_ = settingsInFront;

      if (!settingsInFront) {
         SavePendingAudioSettings();
      }

      // 背景と枠は下の画面に残し、設定の表示中はメニューの中身だけを隠す。
      // 入力は画面スタックが遮断する。選択候補を外さず、閉じ始めから元の選択位置へ戻す。
      if (!settingsOnly_ && showingPause) {
         auto& content = RequireElement<Animation>(ui, pauseScreenId_, "content");

         if (settingsInFront) {
            content.NotifyHiding();
         } else {
            content.NotifyShown();
         }
      }
   }

   // ポーズ固有の適用条件と演出値はゲーム側で決め、エンジンへは汎用の描画・音量操作だけを渡す。
   // 一番下の画面のフェードに合わせ、設定との往復ではブラーの強さを保つ。
   const auto& baseId = settingsOnly_ ? settingsScreenId_ : pauseScreenId_;
   const float opacity = showingPause ? RequireElement<Animation>(ui, baseId, "root").GetPose().opacity : 0.0f;
   GameEngine::EngineContext::SetOverlayBackgroundBlur(opacity);
   presentationApplied_ = showingPause;
}

bool PauseMenuComponent::IsPresentationActive() const {
   if (GameEngine::EngineContext::IsSceneTransitioning()) {
      return true;
   }

   // 導入カメラの移動と明暗転はシーン管理とは別に進むため、ゲーム側の進行状態も確認する。
   for (const auto* object : world_->GetObjectStore().GetObjects()) {
      const auto* blocker = object->GetComponentDerived<IPauseMenuBlocker>();

      if (blocker && blocker->BlocksPauseMenu()) {
         return true;
      }
   }

   return false;
}

bool PauseMenuComponent::CreatePauseScreen() {
   auto& ui = world_->GetUI();
   pauseScreenId_ = ui.InstantiateScreen(kPauseScreenAsset);

   if (pauseScreenId_.empty()) {
      Logger::Error("Pause menu could not be created: " + ui.GetLastError(), Logger::LogChannel::Game);
      return false;
   }

   BindButton(pauseScreenId_, "restart", [this]() { RequestSceneChange(true); });
   BindButton(pauseScreenId_, "title", [this]() { RequestSceneChange(false); });
   BindButton(pauseScreenId_, "settings", [this]() {
      if (OpenSettings()) {
         PlayUISound(kDecisionSlot);
      }
   });
   BindButton(pauseScreenId_, "resume", [this]() { CloseTopScreen(); });
   return true;
}

void PauseMenuComponent::BindButton(const std::string& rootId, const char* key, std::function<void()> callback) {
   RequireElement<GameEngine::UIButtonComponent>(world_->GetUI(), rootId, key).SetOnClick(std::move(callback));
}

bool PauseMenuComponent::IsSettingsVisible() const {
   const auto* screen = world_ ? world_->FindObjectById(settingsScreenId_) : nullptr;
   return screen && world_->GetUI().IsUpdateVisible(*screen);
}

bool PauseMenuComponent::OpenSettings() {
   if (!world_ || !IsEnabled() || GameEngine::EngineContext::IsSceneTransitioning()) {
      return false;
   }

   auto& ui = world_->GetUI();

   if (settingsScreenId_.empty()) {
      settingsScreenId_ = ui.InstantiateScreen(kSettingsScreenAsset);

      if (settingsScreenId_.empty()) {
         Logger::Error("Audio settings could not be created: " + ui.GetLastError(), Logger::LogChannel::Game);
         return false;
      }

      BindButton(settingsScreenId_, "back", [this]() { CloseTopScreen(); });

      // タイトルから直接開いたときだけ、設定画面自身の背景と枠を表示する。
      auto& backdrop = RequireElement<GameEngine::UIGroupComponent>(ui, settingsScreenId_, "backdrop");
      auto group = backdrop.DescribeSettings();
      group.visible = settingsOnly_;
      backdrop.Configure(group);

      if (settingsOnly_) {
         auto* screen = world_->FindObjectById(settingsScreenId_)->GetComponent<GameEngine::UIScreenComponent>();
         auto settings = screen->DescribeSettings();
         settings.pausesGameplay = false;
         screen->Configure(settings);
      }
   }

   // 音量はシーンより長く生存するAudioが保持し、リスタートやタイトル遷移後も引き継ぐ。
   if (auto* audio = GameEngine::EngineContext::GetAudio()) {
      BindVolumeSlider("master", audio->GetMasterVolume(), [audio](float value) { audio->SetMasterVolume(value); });
      BindVolumeSlider("bgm", audio->GetBusVolume(GameEngine::AudioBus::Bgm),
         [audio](float value) { audio->SetBusVolume(GameEngine::AudioBus::Bgm, value); });
      BindVolumeSlider("se", audio->GetBusVolume(GameEngine::AudioBus::Se),
         [audio](float value) { GameAudioSettings::SetSoundEffectVolume(*audio, value); });
   }

   if (!ui.Push(settingsScreenId_)) {
      return false;
   }

   Logger::GameInfo("Audio settings opened");
   return true;
}

void PauseMenuComponent::BindVolumeSlider(const char* key, float volume, std::function<void(float)> callback) {
   auto& slider = RequireElement<GameEngine::UISliderComponent>(world_->GetUI(), settingsScreenId_, key);
   slider.SetValue(volume, false);
   UpdateVolumeDisplay(key, slider.GetValue());
   slider.SetOnValueChanged([this, key = std::string(key), callback = std::move(callback)](float value) {
      callback(value);

      if (UpdateVolumeDisplay(key, value)) {
         RequireElement<GameEngine::UIAnimationComponent>(world_->GetUI(), settingsScreenId_, key + "Value")
            .Play(GameEngine::UIAnimationEvent::Click);
         PlayUISound(kCursorSlot);
         // 選択と音量変更が同じフレームに起きても、カーソル音を二重に鳴らさない。
         selectionScreenId_ = settingsScreenId_;
         selectedElementId_ = world_->GetUI().GetFocusedElementId(settingsScreenId_);
      }

      // 連続操作は即座に試聴できるよう適用し、保存は画面を閉じたときにまとめる。
      audioSettingsDirty_ = true;
   });
}

bool PauseMenuComponent::UpdateVolumeDisplay(const std::string& key, float volume) {
   auto& ui = world_->GetUI();
   auto& thumb = RequireElement<GameEngine::UIRectTransformComponent>(ui, settingsScreenId_, key + "Thumb");
   auto rect = thumb.DescribeSettings();
   // 端でもつまみが枠に重ならないよう、親の基準点とつまみ自身の基準点を同じ割合にする。
   rect.anchor[0] = rect.pivot[0] = volume;
   thumb.Configure(rect);

   auto& text = RequireElement<GameEngine::UITextComponent>(ui, settingsScreenId_, key + "Value");
   const auto label = std::format("{:.0f}%", volume * kVolumePercent);

   if (text.GetText() == label) {
      return false;
   }

   text.SetText(label);
   return true;
}

void PauseMenuComponent::CloseTopScreen() {
   if (!world_ || GameEngine::EngineContext::IsSceneTransitioning()) return;

   PlayUISound(kDecisionSlot);
   world_->GetUI().Pop();
   Logger::GameInfo("Pause or settings screen close requested");
}

void PauseMenuComponent::RequestSceneChange(bool restart) {
   auto* manager = GameEngine::EngineContext::GetSceneManager();

   if (!manager || manager->IsSceneTransitioning()) return;

   // シーンの切替完了までポーズ画面を残し、暗転中にゲームが再開することを防ぐ。
   const auto request = restart ? manager->RequestReload() : manager->RequestSceneChange(titleScene_);

   if (request == GameEngine::SceneRequestStatus::Accepted) {
      PlayUISound(kDecisionSlot);
      Logger::GameInfo(restart ? "Pause menu selected restart" : "Pause menu selected return to title");
   }
}

void PauseMenuComponent::UpdateSelectionSound(const std::string& screenId) {
   const auto focused = world_->GetUI().GetFocusedElementId(screenId);

   // 初回選択と画面の切り替えでは決定音と重ねず、同じ画面内で選択を動かしたときだけ鳴らす。
   if (screenId == selectionScreenId_ && !selectedElementId_.empty() && !focused.empty() &&
       focused != selectedElementId_) {
      PlayUISound(kCursorSlot);
   }

   selectionScreenId_ = screenId;
   selectedElementId_ = focused;
}

void PauseMenuComponent::PlayUISound(const char* slot) {
   auto* source = GetOwner().GetComponent<GameEngine::AudioSourceComponent>();

   if (!source) {
      Logger::Fail("Missing menu audio source on " + GetOwner().GetEntityId(), Logger::LogChannel::Game);
   }

   source->PlayOneShot(slot);
}

void PauseMenuComponent::OnDisable() {
   if (!world_) return;

   SavePendingAudioSettings();
   settingsWereVisible_ = false;

   if (presentationApplied_) {
      GameEngine::EngineContext::SetOverlayBackgroundBlur(0.0f);

      if (!settingsOnly_) {
         if (auto* audio = GameEngine::EngineContext::GetAudio()) {
            audio->SetBgmDucking(1.0f);
         }
      }

      presentationApplied_ = false;
   }

   // 入力配送中でも削除とコールバック解除はUISystemの安全な境界で確定する。
   auto& ui = world_->GetUI();
   ui.RemoveScreen(settingsScreenId_);
   ui.RemoveScreen(pauseScreenId_);
   settingsScreenId_.clear();
   pauseScreenId_.clear();
   selectionScreenId_.clear();
   selectedElementId_.clear();
}

void PauseMenuComponent::OnDetach() {
   world_ = nullptr;
}

nlohmann::json PauseMenuComponent::Serialize() const {
   return {{"titleScene", titleScene_}, {"settingsOnly", settingsOnly_}};
}

void PauseMenuComponent::Deserialize(const nlohmann::json& data) {
   if (!data.is_object()) return;

   if (data.contains("titleScene") && data.at("titleScene").is_string()) {
      titleScene_ = data.at("titleScene").get<std::string>();
   }

   if (data.contains("settingsOnly") && data.at("settingsOnly").is_boolean()) {
      settingsOnly_ = data.at("settingsOnly").get<bool>();
   }
}

#ifdef USE_IMGUI
void PauseMenuComponent::DrawInspector() {
   const auto header = GameEngine::MakeObjectComponentHeaderLabel(kTypeName);

   if (!ImGui::CollapsingHeader(header.c_str())) return;

   ImGui::Checkbox("Settings Only", &settingsOnly_);

   if (!settingsOnly_) {
      GameEngine::EditorUI::SceneReference("Title Scene", titleScene_);
   }
}
#endif
}
