#include "GameEngine/pch.h"
#include "GameEngine/Editor/ParameterAssetEditor.h"
#include <cstdint>
#include "GameEngine/Editor/Renderer/RendererEditorController.h"
#include "GameEngine/Editor/EditorComponentInspector.h"

#ifdef USE_IMGUI

#include "GameEngine/Assets/AssetManager.h"
#include "GameEngine/Assets/Material/MaterialManager.h"
#include "GameEngine/Assets/Texture/TextureManager.h"
#include "GameEngine/Object/Component/Rendering/MaterialComponent.h"
#include "GameEngine/Object/Component/Base/TransformComponent.h"
#include "GameEngine/Object/Component/Rendering/RenderComponent.h"
#include "GameEngine/Graphics/Resources/Material.h"
#include "GameEngine/Object/Component/Base/ComponentRegistry.h"
#include "GameEngine/Object/Component/Base/IObjectComponent.h"
#include "GameEngine/Object/Model/Model.h"
#include "GameEngine/Object/Sprite/Sprite.h"
#include "GameEngine/Object/Text/UIText.h"
#include "GameEngine/Object/Skybox/Skybox.h"
#include "GameEngine/Effects/Particles/ParticleSystem.h"
#include "GameEngine/Editor/Particle/ParticleSystemEditor.h"
#include "GameEngine/Editor/EditorAssetRegistry.h"
#include "GameEngine/Editor/EditorSceneContext.h"
#include "GameEngine/Editor/EditorReferenceWidgets.h"
#include "GameEngine/Utility/JsonFile.h"
#include <shellapi.h>
#include "GameEngine/Framework/EngineContext.h"
#include "GameEngine/Graphics/Resources/Texture.h"
#include "GameEngine/Editor/ImGui/ImGuiHelper.h"
#include "GameEngine/Scene/Scene.h"
#include "GameEngine/Editor/EditorSceneSession.h"
#include "GameEngine/Scene/SceneCatalog.h"
#include "imgui.h"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <functional>
#include <nlohmann/json.hpp>
#include <unordered_map>
#include <unordered_set>

namespace GameEngine {

namespace {
constexpr std::int32_t kJsonIndentSize = 3;
constexpr unsigned char kUtf8ContinuationByteMask = 0xC0;
constexpr unsigned char kUtf8ContinuationByteTag = 0x80;
constexpr float kHierarchyDropGuideThickness = 2.0f;
constexpr size_t kInspectorNameBufferSize = 256;
constexpr const char* kFolderIconAssetId = "ic_system_folder_01_128";
constexpr float kTimeScaleSliderWidthInEm = 8.0f;
constexpr float kMinToolbarTimeScale = 0.0f;
constexpr float kMaxToolbarTimeScale = 2.0f;

void ContinueRowIfFits(float nextWidth) {
   const float right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;

   if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + nextWidth <= right) {
      ImGui::SameLine();
   }
}

float ButtonWidth(const char* caption) {
   return ImGui::CalcTextSize(caption, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2.0f;
}

std::string ParentAssetId(const std::string& id) {
   const auto separator = id.find_last_of('/');
   return separator == std::string::npos ? std::string{} : id.substr(0, separator);
}

const char* Tr(const char* japanese, const char* english) {
   return ImGuiHelper::Localize({japanese, english});
}

std::string StableWindowLabel(const char* visibleLabel, const char* stableId) {
   // 表示言語が変わってもImGuiのウィンドウ状態を保持するため、###以降に固定IDを置く。
   return std::string(visibleLabel) + "###" + stableId;
}

void PopLastUtf8Codepoint(std::string& text) {
   if (text.empty()) return;

   size_t erasePos = text.size() - 1;

   // UTF-8継続バイトをさかのぼり、切り詰め時に不正な文字列を作らない。
   while (erasePos > 0) {
      const unsigned char c = static_cast<unsigned char>(text[erasePos]);

      if ((c & kUtf8ContinuationByteMask) != kUtf8ContinuationByteTag) {
         break;
      }

      --erasePos;
   }

   text.erase(erasePos);
}

std::string TruncateTextWithEllipsis(const std::string& text, float maxWidth) {
   if (text.empty() || maxWidth <= 0.0f) {
      return {};
   }

   if (ImGui::CalcTextSize(text.c_str()).x <= maxWidth) {
      return text;
   }

   constexpr const char* kEllipsis = "...";

   if (ImGui::CalcTextSize(kEllipsis).x >= maxWidth) {
      return kEllipsis;
   }

   std::string truncated = text;

   while (!truncated.empty()) {
      std::string candidate = truncated + kEllipsis;

      if (ImGui::CalcTextSize(candidate.c_str()).x <= maxWidth) {
         return candidate;
      }

      PopLastUtf8Codepoint(truncated);
   }

   return kEllipsis;
}

void DrawHierarchyInsertionDropTarget(
   EditorSceneContext& editorContext, Object* targetObject, EditorSceneContext::HierarchyDropPosition dropPosition) {
   if (!targetObject) return;

   // 通常のItemSpacingを実際にドロップできる領域へ置き換え、行間を大きく広げずに
   // オブジェクト同士の境界を狙えるようにする。
   const ImGuiStyle& style = ImGui::GetStyle();
   constexpr float kMinimumDropTargetHeight = 6.0f;
   const float dropTargetHeight = std::max(style.ItemSpacing.y, kMinimumDropTargetHeight);
   ImGui::SetCursorPosY(ImGui::GetCursorPosY() - style.ItemSpacing.y);
   ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(style.ItemSpacing.x, 0.0f));
   ImGui::PushID(targetObject);
   ImGui::PushID(static_cast<std::int32_t>(dropPosition));
   ImGui::InvisibleButton(
      "##HierarchyInsertionDropTarget", ImVec2(std::max(ImGui::GetContentRegionAvail().x, 1.0f), dropTargetHeight));

   if (ImGui::BeginDragDropTarget()) {
      constexpr ImGuiDragDropFlags kAcceptFlags =
         ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect;

      if (auto* draggedObject = EditorUI::ResolveObjectDragPayload(editorContext.GetObjectStore())) {
         const auto* payload = ImGui::AcceptDragDropPayload(EditorUI::kObjectDragPayloadType, kAcceptFlags);

         if (payload && payload->IsPreview()) {
            const ImVec2 targetMin = ImGui::GetItemRectMin();
            const ImVec2 targetMax = ImGui::GetItemRectMax();
            const float guideY = (targetMin.y + targetMax.y) * 0.5f;
            ImGui::GetWindowDrawList()->AddLine(ImVec2(targetMin.x, guideY), ImVec2(targetMax.x, guideY),
               ImGui::GetColorU32(ImGuiCol_DragDropTarget), kHierarchyDropGuideThickness);
         }

         if (payload && payload->IsDelivery()) {
            editorContext.ReorderObject(draggedObject, targetObject, dropPosition);
         }
      }

      ImGui::EndDragDropTarget();
   }

   ImGui::PopID();
   ImGui::PopID();
   ImGui::PopStyleVar();
}
} // namespace

void RendererEditorController::Initialize(AssetManager& assetManager, Window& window, GraphicsDevice& device) {
   assetManager_ = &assetManager;
   imGui_.Initialize(window.GetHwnd(), &device);
   RefreshSceneCatalog();
}

void RendererEditorController::ShowPanels(LightManager& lights) {
   if (DrawLightInspector(lights)) {
      MarkActiveSceneDirty();
   }

   ShowPlayModeToolbar();
   ShowAssetWindow();
   ShowSceneManagementWindow();
   ShowInspectorWindow();
   ShowHierarchyWindow();
   ShowSceneDialogs();
}

bool RendererEditorController::DrawFrameOutput(
   OffscreenRenderTarget& output, PostProcessManager& postProcess, bool playing) {
   bool docked = UsesDockedView();
   imGui_.ShowEngineSettings(docked);

   if (!docked) {
      sceneHovered_ = false;
      gameView_ = {};
      wasPlaying_ = false;
      return false;
   }

   imGui_.ShowViewport(&output, sceneHovered_,
      [this](float x, float y, float width, float height) { ShowSceneOverlay(x, y, width, height); });

   if (playing && !wasPlaying_) {
      ImGui::SetNextWindowFocus();
   }

   wasPlaying_ = playing;
   gameView_ = {};
   bool gameHovered = false;
   imGui_.ShowViewport(&output, gameHovered, [this](float x, float y, float width, float height) {
      gameView_.origin = {x, y};
      gameView_.size = {width, height};
      gameView_.focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
      gameView_.clientCoordinates = !imGui_.IsMultiViewportEnabled();
   }, true);

   if (DrawPostProcessInspector(postProcess)) {
      MarkActiveSceneDirty();
   }

   return true;
}

void RendererEditorController::EndEditorFrame(ID3D12GraphicsCommandList* commandList) {
   imGui_.ShowLogWindow();
   imGui_.EndFrame(commandList);
}

void RendererEditorController::PresentPlatformWindows() {
   imGui_.PresentPlatformWindows();
}

void RendererEditorController::Finalize() {
   imGui_.Finalize();
}

void RendererEditorController::SetSession(EditorSceneSession* session) {
   if (session_ == session) return;

   session_ = session;
   RefreshSceneCatalog();
}

void RendererEditorController::BeginEditorFrame() {
   imGui_.BeginFrame();
   UpdateEditorState();
   imGui_.ShowMainMenuBar([this] { ShowMainMenuItems(); });

   if (UsesDockedView()) {
      imGui_.ShowDockSpace();
   }
}

void RendererEditorController::UpdateEditorState() {
   auto* context = GetActiveEditorContext();

   if (!context) return;

   const auto scenePath = context->GetSceneFilePath();

   if (editorActiveScenePath_ != scenePath) {
      editorActiveScenePath_ = scenePath;
      editorAssetQueryKey_.clear();
      editorAssetCheckKey_.clear();
      editorAssetOperation_ = EditorAssetOperation::None;
      editorInspectorEntityId_.clear();
      editorInspectorBefore_ = {};
      editorInspectorAfter_ = {};
      editorComponentSaveStatusEntityId_.clear();
      editorComponentSaveStatus_.clear();
      editorSceneReloadRequested_ = false;
   }

   context->FinishEditingFrame();

   if (editorSceneReloadRequested_) {
      editorSceneReloadRequested_ = false;

      if (editorSceneReloadFilePath_ == scenePath) {
         editorInspectorEntityId_.clear();
         editorAssetQueryKey_.clear();
         editorAssetCheckKey_.clear();
         if (auto* manager = EngineContext::GetSceneManager()) {
            manager->RequestReload();
         }
      }

      editorSceneReloadFilePath_.clear();
   }

   const auto& registry = context->GetAssetRegistry();

   if (!editorSelectedAssetId_.empty() && !registry.FindAsset(editorSelectedAssetId_)) {
      editorSelectedAssetId_.clear();
   }

   if (!editorCurrentFolder_.empty() && !registry.FindAsset(editorCurrentFolder_, EditorAssetType::Folder)) {
      editorCurrentFolder_.clear();
   }

   if (std::string reveal = EditorUI::TakeAssetRevealRequest(); !reveal.empty() && registry.FindAsset(reveal)) {
      NavigateToFolder(ParentAssetId(reveal));
      editorAssetSearch_[0] = '\0';
      editorAssetTypeFilter_ = 0;
      editorSearchAllFolders_ = false;
      SelectAsset(*context, reveal);
      editorRevealAsset_ = true;
      EngineContext::GetEditorWindowVisibility("Assets", {"プロジェクト", "Project"});
      EngineContext::SetEditorWindowVisibility("Assets", true);
   }
}

void RendererEditorController::ShowMainMenuItems() {
   auto* context = GetActiveEditorContext();

   if (ImGui::BeginMenu(Tr("ファイル", "File"))) {
      const bool editable = context && EngineContext::IsPlayModeEdit();
      ImGui::BeginDisabled(!editable);

      if (ImGui::MenuItem(Tr("シーン保存", "Save Scene"), "Ctrl+S")) {
         FinishInspectorEdit(*context);
         context->Save();
      }

      if (ImGui::MenuItem(Tr("シーン再読込", "Reload Scene"))) {
         RequestSceneOpen({}, true);
      }

      if (ImGui::BeginMenu(Tr("シーンを開く", "Open Scene"))) {
         for (const auto& name : editorSceneNames_) {
            if (ImGui::MenuItem(name.c_str())) {
               RequestSceneOpen(name);
            }
         }

         ImGui::EndMenu();
      }

      if (ImGui::BeginMenu(Tr("シーン作成", "Create Scene"))) {
         ImGui::InputText("Name", editorNewSceneName_, sizeof(editorNewSceneName_));

         if (ImGui::Button("Create") && CreateEditorScene(editorNewSceneName_)) {
            if (context) {
               context->RefreshAssets();
            }
         }

         ImGui::EndMenu();
      }

      ImGui::EndDisabled();

      if (ImGui::MenuItem(Tr("一覧を更新", "Refresh Catalog"))) {
         RefreshSceneCatalog();
      }

      ImGui::EndMenu();
   }

   const bool canEdit = context && EngineContext::IsPlayModeEdit();
   const auto& io = ImGui::GetIO();
   const bool handleHistoryKeys = canEdit && !io.WantTextInput && !ImGui::IsAnyItemActive();
   bool undo = handleHistoryKeys && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z, false);
   bool redo = handleHistoryKeys && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Y, false);

   if (ImGui::BeginMenu(Tr("編集", "Edit"), canEdit)) {
      undo |= ImGui::MenuItem(Tr("元に戻す", "Undo"), "Ctrl+Z", false, context->CanUndo());
      redo |= ImGui::MenuItem(Tr("やり直す", "Redo"), "Ctrl+Y", false, context->CanRedo());
      ImGui::EndMenu();
   }

   if (undo || redo) {
      FinishInspectorEdit(*context);

      if (undo) {
         context->Undo();
      } else {
         context->Redo();
      }
   }

   if (ImGui::BeginMenu(Tr("設定", "Settings"))) {
      ImGui::BeginDisabled(!EngineContext::IsPlayModeEdit());

      if (ImGui::BeginMenu(Tr("開始シーン", "Start Scene"))) {
         std::string selectedStartScene;

         for (const auto& name : editorSceneNames_) {
            if (ImGui::MenuItem(name.c_str(), nullptr, name == editorReleaseStartSceneName_)) {
               selectedStartScene = name;
            }
         }

         ImGui::EndMenu();

         if (!selectedStartScene.empty()) {
            SetReleaseStartScene(selectedStartScene);
         }
      }

      ImGui::EndDisabled();
      ImGui::EndMenu();
   }
}

void RendererEditorController::ShowSceneDialogs() {
   if (auto* context = GetActiveEditorContext()) {
      DrawUnsavedSceneDialog(*context);
   } else if (editorUnsavedDialogRequested_ && editorPendingAction_ == PendingAction::CloseApplication) {
      PostQuitMessage(0);
   }
}

void RendererEditorController::ShowPlayModeToolbar() {
   bool visible = EngineContext::GetEditorWindowVisibility("PlayModeToolbar", {"再生操作", "Playback"});

   if (!visible) return;

   const std::string label = StableWindowLabel(Tr("再生操作", "Playback"), "PlayModeToolbar");
   const bool drawContents = ImGui::Begin(label.c_str(), &visible);
   EngineContext::SetEditorWindowVisibility("PlayModeToolbar", visible);

   if (!drawContents) {
      ImGui::End();
      return;
   }

   auto* context = GetActiveEditorContext();
   const PlayMode mode = EngineContext::GetPlayMode();
   const char* play = Tr("再生###Play", "Play###Play");
   const char* resume = Tr("再開###Play", "Resume###Play");
   const char* pause = Tr("一時停止###Pause", "Pause###Pause");
   const char* stop = Tr("停止###Stop", "Stop###Stop");
   const char* step = Tr("1フレーム進む###Step", "Step Frame###Step");

   ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_Header));
   ImGui::BeginDisabled(mode == PlayMode::Playing);

   if (ImGui::Button(
          mode == PlayMode::Paused ? resume : play, ImVec2(std::max(ButtonWidth(play), ButtonWidth(resume)), 0))) {
      if (context) {
         FinishInspectorEdit(*context);
         session_->FinishViewportEdits();
      }

      EngineContext::RequestPlayModeStart();
   }

   ImGui::EndDisabled();
   ImGui::PopStyleColor();

   ContinueRowIfFits(ButtonWidth(pause));
   ImGui::BeginDisabled(mode != PlayMode::Playing);

   if (ImGui::Button(pause)) {
      EngineContext::RequestPlayModePause();
   }

   ImGui::EndDisabled();
   ContinueRowIfFits(ButtonWidth(step));
   ImGui::BeginDisabled(mode != PlayMode::Paused);

   if (ImGui::Button(step)) {
      EngineContext::RequestPlayModeStep();
   }

   ImGui::EndDisabled();
   ContinueRowIfFits(ButtonWidth(stop));
   ImGui::BeginDisabled(mode == PlayMode::Edit);

   if (ImGui::Button(stop)) {
      EngineContext::RequestPlayModeStop();
   }

   ImGui::EndDisabled();

   const char* timeScaleLabel = Tr("再生速度", "Playback Speed");
   const float sliderWidth = ImGui::GetFontSize() * kTimeScaleSliderWidthInEm;
   const float timeScaleLabelWidth = ImGui::CalcTextSize(timeScaleLabel).x;
   ContinueRowIfFits(timeScaleLabelWidth + ImGui::GetStyle().ItemSpacing.x + sliderWidth);
   ImGui::AlignTextToFramePadding();
   ImGui::TextUnformatted(timeScaleLabel);
   ContinueRowIfFits(sliderWidth);
   ImGui::SetNextItemWidth(std::max(1.0f, std::min(sliderWidth, ImGui::GetContentRegionAvail().x)));
   float timeScale = EngineContext::GetTimeScale();

   if (ImGui::SliderFloat("##PlaybackTimeScale", &timeScale, kMinToolbarTimeScale, kMaxToolbarTimeScale, "%.2fx")) {
      EngineContext::SetTimeScale(timeScale);
   }

   const char* editStatus = Tr("編集中", "Editing");
   const char* playingStatus = Tr("再生中", "Playing");
   const char* pausedStatus = Tr("一時停止中", "Paused");
   ContinueRowIfFits(std::max(
      {ImGui::CalcTextSize(editStatus).x, ImGui::CalcTextSize(playingStatus).x, ImGui::CalcTextSize(pausedStatus).x}));
   ImGui::AlignTextToFramePadding();
   const char* status = mode == PlayMode::Edit ? editStatus : mode == PlayMode::Playing ? playingStatus : pausedStatus;
   ImGui::TextUnformatted(status);
   ImGui::End();
}

void RendererEditorController::ShowSceneManagementWindow() {
   bool visible =
      EngineContext::GetEditorWindowVisibility("SceneManagement", {"シーン管理", "Scene Management"}, false);

   if (!visible) return;

   const std::string label = StableWindowLabel(Tr("シーン管理", "Scene Management"), "SceneManagement");
   const auto* viewport = ImGui::GetMainViewport();
   const float scale = ImGui::GetFontSize() / 13.0f;
   ImGui::SetNextWindowSize(ImVec2(std::min(420.0f * scale, std::max(120.0f, viewport->WorkSize.x - 32.0f)),
                               std::min(560.0f * scale, std::max(100.0f, viewport->WorkSize.y - 32.0f))),
      ImGuiCond_FirstUseEver);
   ImGui::SetNextWindowPos(
      ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f, viewport->WorkPos.y + viewport->WorkSize.y * 0.5f),
      ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));

   // 初期表示だけ浮動位置を指定し、その後のドッキングと保存済み配置はImGuiに任せる。
   const bool drawContents = ImGui::Begin(label.c_str(), &visible);
   EngineContext::SetEditorWindowVisibility("SceneManagement", visible);

   if (!drawContents) {
      ImGui::End();
      return;
   }

   auto* context = GetActiveEditorContext();
   const auto* scene = EngineContext::GetCurrentScene();
   const bool editable = context && EngineContext::IsPlayModeEdit();
   ImGui::TextWrapped("%s: %s%s", Tr("現在のシーン", "Current scene"),
      scene ? scene->GetDefinition().name.c_str() : "<none>", context && context->IsDirty() ? " *" : "");

   if (context) {
      const auto pathUtf8 = context->GetSceneFilePath().generic_u8string();
      const std::string path(pathUtf8.begin(), pathUtf8.end());
      ImGui::TextWrapped("%s", path.c_str());
      const auto& io = ImGui::GetIO();

      if (editable && !io.WantTextInput && !ImGui::IsAnyItemActive() &&
          ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && io.KeyCtrl &&
          ImGui::IsKeyPressed(ImGuiKey_S, false)) {
         FinishInspectorEdit(*context);
         context->Save();
      }
   }

   ImGui::BeginDisabled(!editable);

   if (ImGui::Button(Tr("保存", "Save"))) {
      FinishInspectorEdit(*context);
      context->Save();
   }

   const char* reloadLabel = Tr("再読込", "Reload");
   ContinueRowIfFits(ImGui::CalcTextSize(reloadLabel).x + ImGui::GetStyle().FramePadding.x * 2);

   if (ImGui::Button(reloadLabel)) {
      RequestSceneOpen({}, true);
   }

   ImGui::EndDisabled();
   ImGui::Separator();
   ImGui::TextWrapped("%s", Tr("シーンを切り替える", "Switch scene"));
   ImGui::SetNextItemWidth(-1.0f);

   if (ImGui::BeginCombo(
          "##SceneToOpen", editorSelectedSceneName_.empty() ? "<none>" : editorSelectedSceneName_.c_str())) {
      for (const auto& name : editorSceneNames_) {
         if (ImGui::Selectable(name.c_str(), name == editorSelectedSceneName_)) {
            editorSelectedSceneName_ = name;
         }
      }

      ImGui::EndCombo();
   }

   ImGui::BeginDisabled(!editable || editorSelectedSceneName_.empty());

   if (ImGui::Button(Tr("選択シーンを開く", "Open"), ImVec2(std::max(1.0f, ImGui::GetContentRegionAvail().x), 0))) {
      RequestSceneOpen(editorSelectedSceneName_);
   }

   ImGui::EndDisabled();

   if (ImGui::Button(Tr("一覧更新", "Refresh"), ImVec2(std::max(1.0f, ImGui::GetContentRegionAvail().x), 0))) {
      RefreshSceneCatalog();
   }

   ImGui::Separator();
   ImGui::TextWrapped("%s", Tr("新しいシーン", "New scene"));
   ImGui::BeginDisabled(!editable);
   ImGui::SetNextItemWidth(-1.0f);
   ImGui::InputText("##NewSceneName", editorNewSceneName_, sizeof(editorNewSceneName_));

   if (ImGui::Button(Tr("シーンを作成", "Create"), ImVec2(std::max(1.0f, ImGui::GetContentRegionAvail().x), 0)) &&
       CreateEditorScene(editorNewSceneName_)) {
      context->RefreshAssets();
   }

   ImGui::EndDisabled();
   ImGui::Separator();
   ImGui::TextWrapped("%s", Tr("Releaseの開始シーン", "Release Start Scene"));
   ImGui::BeginDisabled(!EngineContext::IsPlayModeEdit());
   ImGui::SetNextItemWidth(-1.0f);

   if (ImGui::BeginCombo(
          "##StartScene", editorReleaseStartSceneName_.empty() ? "<none>" : editorReleaseStartSceneName_.c_str())) {
      std::string selectedStartScene;

      for (const auto& name : editorSceneNames_) {
         if (ImGui::Selectable(name.c_str(), name == editorReleaseStartSceneName_)) {
            selectedStartScene = name;
         }
      }

      ImGui::EndCombo();

      if (!selectedStartScene.empty()) {
         SetReleaseStartScene(selectedStartScene);
      }
   }

   ImGui::EndDisabled();
   ImGui::TextWrapped(
      "%s", Tr("Release起動時の開始シーンです。エディタは最後に開いたシーンを優先し、現在のシーンは切り替わりません。",
               "Release starts here. The editor resumes the last open scene, and the current scene stays open."));

   if (context && !context->GetLastStatusMessage().empty()) {
      ImGui::TextWrapped("%s", context->GetLastStatusMessage().c_str());
   }

   if (auto* manager = EngineContext::GetSceneManager()) {
      if (!manager->GetLastRequestError().empty()) {
         ImGui::TextWrapped("%s", manager->GetLastRequestError().c_str());
      } else if (manager->GetLastResult().status != SceneLoadStatus::Succeeded) {
         ImGui::TextWrapped("%s", manager->GetLastResult().message.c_str());
      }
   }

   if (!editorSceneCatalogStatus_.empty()) {
      ImGui::TextWrapped("%s", editorSceneCatalogStatus_.c_str());
   }

   ImGui::End();
}

void RendererEditorController::ShowAssetWindow() {
   bool visible = EngineContext::GetEditorWindowVisibility("Assets", {"プロジェクト", "Project"});

   if (!visible) return;

   const std::string label = StableWindowLabel(Tr("プロジェクト", "Project"), "Assets");
   const bool drawContents = ImGui::Begin(label.c_str(), &visible);
   EngineContext::SetEditorWindowVisibility("Assets", visible);

   if (!drawContents) {
      ImGui::End();
      return;
   }

   auto* context = GetActiveEditorContext();

   if (!context) {
      ImGui::TextUnformatted("No editor scene");
      ImGui::End();
      return;
   }

   HandlePanelShortcuts(*context, true);
   DrawParameterAssetSummary();

   const char* rescanLabel = Tr("再スキャン", "Rescan");

   if (ImGui::Button(rescanLabel)) {
      if (assetManager_ && assetManager_->GetTextureManager()) {
         assetManager_->GetTextureManager()->RefreshFailedLoads();
      }

      context->RefreshAssets();
      editorAssetQueryKey_.clear();
   }

   const char* showGrid = Tr("グリッド表示###ViewMode", "Show Grid###ViewMode");
   const char* showList = Tr("リスト表示###ViewMode", "Show List###ViewMode");
   const float viewModeWidth = std::max(ButtonWidth(showGrid), ButtonWidth(showList));
   ContinueRowIfFits(viewModeWidth);

   if (ImGui::Button(editorAssetIconView_ ? showList : showGrid, ImVec2(viewModeWidth, 0))) {
      editorAssetIconView_ = !editorAssetIconView_;
   }

   const float scale = ImGui::GetFontSize() / 13.0f;

   if (editorAssetIconView_) {
      ContinueRowIfFits(100.0f * scale);
      ImGui::SetNextItemWidth(std::max(1.0f, std::min(100.0f * scale, ImGui::GetContentRegionAvail().x)));
      ImGui::SliderFloat("##Thumbnail", &editorThumbnailSize_, 32.0f, 128.0f, "%.0f px");
   }

   // 幅がある時は一行へまとめ、狭い時だけ折り返してブラウザーの高さを確保する。
   ContinueRowIfFits(220.0f * scale);
   ImGui::SetNextItemWidth(std::max(1.0f, std::min(220.0f * scale, ImGui::GetContentRegionAvail().x)));
   ImGui::InputTextWithHint(
      "##Search", Tr("名前を検索", "Search names"), editorAssetSearch_, sizeof(editorAssetSearch_));
   const char* filters[] = {"All types", "Folder", "Model", "Texture", "Audio", "Particle", "Scene", "Material",
      "Prefab", "UI Screen", "Json", "Unknown"};
   ContinueRowIfFits(125.0f * scale);
   ImGui::SetNextItemWidth(std::max(1.0f, std::min(125.0f * scale, ImGui::GetContentRegionAvail().x)));
   ImGui::Combo("##Type", &editorAssetTypeFilter_, filters, IM_ARRAYSIZE(filters));
   const char* scopes[] = {"This folder", "All Resources"};
   std::int32_t scope = editorSearchAllFolders_ ? 1 : 0;
   ContinueRowIfFits(125.0f * scale);
   ImGui::SetNextItemWidth(std::max(1.0f, std::min(125.0f * scale, ImGui::GetContentRegionAvail().x)));

   if (ImGui::Combo("##SearchScope", &scope, scopes, IM_ARRAYSIZE(scopes))) {
      editorSearchAllFolders_ = scope == 1;
   }

   if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip(
         "%s", editorSearchAllFolders_ ? "Search scope: all Resources" : "Search scope: current folder only");
   }

   // パンくずは横スクロールでき、狭い幅でも各フォルダへ移動できる。
   ImGui::BeginChild("Breadcrumb", ImVec2(0, ImGui::GetFrameHeightWithSpacing() + 6), ImGuiChildFlags_None,
      ImGuiWindowFlags_HorizontalScrollbar);

   if (ImGui::SmallButton("Resources")) {
      NavigateToFolder({});
   }

   const std::string folder = editorCurrentFolder_;
   size_t begin = 0;

   while (begin < folder.size()) {
      const auto end = folder.find('/', begin);
      const std::string part = folder.substr(begin, end == std::string::npos ? end : end - begin);
      const std::string path = folder.substr(0, end);
      ImGui::SameLine();
      ImGui::TextUnformatted("/");
      ImGui::SameLine();
      ImGui::PushID(path.c_str());

      if (ImGui::SmallButton(part.c_str())) {
         NavigateToFolder(path);
      }

      ImGui::PopID();

      if (end == std::string::npos) {
         break;
      }

      begin = end + 1;
   }

   ImGui::EndChild();
   const float width = ImGui::GetContentRegionAvail().x;
   const float treeWidth = std::clamp(editorFolderPaneWidth_, 60.0f, std::max(60.0f, width * 0.6f));
   const float statusHeight = editorAssetStatus_.empty() && context->GetAssetRegistry().GetScanError().empty()
                                 ? 0.0f
                                 : ImGui::GetTextLineHeightWithSpacing() * 2.0f;
   ImGui::BeginChild("Folders", ImVec2(treeWidth, -statusHeight), ImGuiChildFlags_Borders);
   DrawAssetTree(*context);
   ImGui::EndChild();
   ImGui::SameLine(0, 0);
   ImGui::InvisibleButton("FolderSplitter", ImVec2(6, std::max(1.0f, ImGui::GetContentRegionAvail().y - statusHeight)));

   if (ImGui::IsItemActive()) {
      editorFolderPaneWidth_ =
         std::clamp(editorFolderPaneWidth_ + ImGui::GetIO().MouseDelta.x, 60.0f, std::max(60.0f, width * 0.6f));
   }

   ImGui::SameLine(0, 0);
   ImGui::BeginChild("FolderContents", ImVec2(0, -statusHeight), ImGuiChildFlags_Borders);
   const auto& registry = context->GetAssetRegistry();
   const std::string key = std::to_string(registry.GetRevision()) + "|" + editorCurrentFolder_ + "|" +
                           editorAssetSearch_ + "|" + std::to_string(editorAssetTypeFilter_) + "|" +
                           std::to_string(editorSearchAllFolders_);

   if (key != editorAssetQueryKey_) {
      editorAssetQueryKey_ = key;
      editorVisibleAssets_.clear();
      std::string search = editorAssetSearch_;
      std::transform(search.begin(), search.end(), search.begin(),
         [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

      for (const auto& entry : registry.GetAllAssets()) {
         if (!editorSearchAllFolders_ && ParentAssetId(entry.assetId) != editorCurrentFolder_) {
            continue;
         }

         if (editorAssetTypeFilter_ && static_cast<std::int32_t>(entry.type) != editorAssetTypeFilter_ - 1) {
            continue;
         }

         std::string name = entry.displayName;
         std::transform(
            name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

         if (name.find(search) == std::string::npos) {
            continue;
         }

         editorVisibleAssets_.push_back(entry.assetId);
      }

      std::sort(
         editorVisibleAssets_.begin(), editorVisibleAssets_.end(), [&](const std::string& a, const std::string& b) {
            const auto* lhs = registry.FindAsset(a);
            const auto* rhs = registry.FindAsset(b);

            if ((lhs->type == EditorAssetType::Folder) != (rhs->type == EditorAssetType::Folder)) {
               return lhs->type == EditorAssetType::Folder;
            }

            return a < b;
         });
   }

   const float cellWidth = editorThumbnailSize_ + ImGui::GetStyle().FramePadding.x * 2.0f + 12.0f;
   const std::int32_t columns =
      editorAssetIconView_ ? std::max(1, static_cast<std::int32_t>(ImGui::GetContentRegionAvail().x / cellWidth)) : 1;

   if (editorVisibleAssets_.empty()) {
      ImGui::TextWrapped("%s", editorAssetSearch_[0] || editorAssetTypeFilter_
                                  ? Tr("条件に一致するアセットがありません", "No matching assets")
                                  : Tr("このフォルダーにアセットはありません", "This folder is empty"));
   } else if (ImGui::BeginTable("AssetContents", columns)) {
      for (const auto& id : editorVisibleAssets_) {
         if (const auto* entry = registry.FindAsset(id)) {
            ImGui::TableNextColumn();
            DrawAssetEntry(*context, *entry);
         }
      }

      ImGui::EndTable();
   }

   if (ImGui::BeginPopupContextWindow(
          "FolderCreate", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
      if (ImGui::MenuItem("Create Folder", nullptr, false, EngineContext::IsPlayModeEdit())) {
         editorAssetOperation_ = EditorAssetOperation::CreateFolder;
         editorAssetOperationId_ = editorCurrentFolder_;
         std::snprintf(editorAssetName_, sizeof(editorAssetName_), "%s", "New Folder");
      }

      ImGui::EndPopup();
   }

   ImGui::EndChild();

   if (!editorAssetStatus_.empty()) {
      ImGui::TextWrapped("%s", editorAssetStatus_.c_str());
   }

   if (!registry.GetScanError().empty()) {
      ImGui::TextWrapped("%s", registry.GetScanError().c_str());
   }

   DrawAssetDialogs(*context);
   ImGui::End();
}

void RendererEditorController::ShowHierarchyWindow() {
   const std::string windowLabel = StableWindowLabel(Tr("ヒエラルキー", "Hierarchy"), "Hierarchy");

   if (!ImGui::Begin(windowLabel.c_str())) {
      ImGui::End();
      return;
   }

   auto* editorContext = GetActiveEditorContext();

   if (editorContext) {
      HandlePanelShortcuts(*editorContext, false);

      if (ImGui::Button(Tr("オブジェクトを追加###AddObject", "Add Object###AddObject"))) {
         ImGui::OpenPopup("HierarchyCreateContext");
      }
   }

   if (editorContext && ImGui::BeginPopupContextWindow("HierarchyCreateContext", ImGuiPopupFlags_MouseButtonRight)) {
      if (ImGui::MenuItem(Tr("空のオブジェクト", "Empty Object"))) {
         editorContext->CreateEmptyObject();
      }

      const auto drawAssetMenu = [&](const char* label, EditorAssetType type) {
         if (!ImGui::BeginMenu(label)) return;

         bool any = false;

         for (const auto& entry : editorContext->GetAssetRegistry().GetAllAssets()) {
            if (entry.type != type) {
               continue;
            }

            any = true;

            if (ImGui::MenuItem(entry.assetId.c_str())) {
               FinishInspectorEdit(*editorContext);

               if (type == EditorAssetType::Texture) {
                  editorContext->CreateSpriteFromTexture(entry.assetId);
               } else {
                  editorContext->PlaceAsset(entry.assetId);
               }
            }
         }

         if (!any) {
            ImGui::TextDisabled("No compatible assets");
         }

         ImGui::EndMenu();
      };
      drawAssetMenu(Tr("モデル", "Model"), EditorAssetType::Model);
      drawAssetMenu(Tr("スプライト", "Sprite"), EditorAssetType::Texture);
      drawAssetMenu(Tr("パーティクル", "Particle System"), EditorAssetType::Particle);
      drawAssetMenu(Tr("UI画面を配置", "Place UI Screen"), EditorAssetType::UIScreen);
      if (ImGui::BeginMenu(Tr("共通UI", "UI Foundation"))) {
         using Kind = CreateObjectCommand::Kind;
         if (ImGui::MenuItem(Tr("画面", "Screen"))) {
            editorContext->CreateUIElement(Kind::UICanvas);
         }
         if (ImGui::MenuItem(Tr("ボタン", "Button"))) {
            editorContext->CreateUIElement(Kind::UIButton);
         }
         if (ImGui::MenuItem(Tr("スライダー", "Slider"))) {
            editorContext->CreateUIElement(Kind::UISlider);
         }
         if (ImGui::MenuItem(Tr("トグル", "Toggle"))) {
            editorContext->CreateUIElement(Kind::UIToggle);
         }
         if (ImGui::MenuItem(Tr("ラベル", "Label"))) {
            editorContext->CreateUIElement(Kind::UILabel);
         }
         static char assetName[128] = "Screen";
         ImGui::InputText("Asset name", assetName, sizeof(assetName));
         if (ImGui::MenuItem(Tr("選択画面を保存", "Save Selected Screen"))) {
            if (EditorAssetRegistry::IsValidName(assetName)) {
               editorContext->SaveSelectedUIScreen(std::string("game/ui/") + assetName + ".json");
            }
         }
         ImGui::EndMenu();
      }

      if (ImGui::MenuItem(Tr("UIテキスト", "UI Text"))) {
         editorContext->CreateUIText();
      }

      if (ImGui::MenuItem(Tr("スカイボックス", "Skybox"))) {
         editorContext->CreateSkybox();
      }

      if (ImGui::BeginMenu(Tr("ライト", "Light"))) {
         if (ImGui::MenuItem(Tr("ディレクショナル", "Directional"))) {
            editorContext->CreateDirectionalLight();
         }

         if (ImGui::MenuItem(Tr("ポイント", "Point"))) {
            editorContext->CreatePointLight();
         }

         if (ImGui::MenuItem(Tr("スポット", "Spot"))) {
            editorContext->CreateSpotLight();
         }

         if (ImGui::MenuItem(Tr("エリア", "Area"))) {
            editorContext->CreateAreaLight();
         }

         ImGui::EndMenu();
      }

      Object* selected = editorContext->GetSelectedObject();

      if (selected || editorContext->GetSelectedParticleSystem()) {
         ImGui::Separator();

         if (ImGui::MenuItem(Tr("選択を複製", "Duplicate Selected"), "Ctrl+D")) {
            editorContext->DuplicateSelectedObject();
         }

         if (selected && !selected->GetParentEntityId().empty() &&
             ImGui::MenuItem(Tr("親子関係を解除", "Unparent Selected"))) {
            editorContext->ReorderObject(selected, nullptr, EditorSceneContext::HierarchyDropPosition::After);
         }

         if (ImGui::MenuItem(Tr("選択を削除", "Delete Selected"), "Delete")) {
            editorContext->DeleteSelection();
         }
      }

      ImGui::EndPopup();
   }

   // 現在のシーンに所属する編集対象だけを列挙する。
   const auto sceneObjects = editorContext ? editorContext->CollectEditableObjects() : std::vector<Object*>{};
   const auto particleSystems =
      editorContext ? editorContext->CollectEditableParticleSystems() : std::vector<ParticleSystem*>{};

   // メニューから生成した結果もこのフレームの選択検証へ含める。
   if (editorContext && (editorContext->GetSelectedObject() || editorContext->GetSelectedParticleSystem())) {
      editorSelectedAssetId_.clear();
   }

   Object* selectedObject = editorContext ? editorContext->GetSelectedObject() : nullptr;
   ParticleSystem* selectedParticleSystem = editorContext ? editorContext->GetSelectedParticleSystem() : nullptr;

   if (selectedObject) {
      // シーン切り替えや外部削除で一覧から消えた選択ポインターをインスペクターへ渡さない。
      if (std::find(sceneObjects.begin(), sceneObjects.end(), selectedObject) == sceneObjects.end()) {
         if (editorContext) {
            editorContext->SelectObject(nullptr);
         }

         selectedObject = nullptr;
      }
   }

   if (selectedParticleSystem) {
      if (std::find(particleSystems.begin(), particleSystems.end(), selectedParticleSystem) == particleSystems.end()) {
         if (editorContext) {
            editorContext->SelectParticleSystem(nullptr);
         }

         selectedParticleSystem = nullptr;
      }
   }

   ImGui::SetNextItemOpen(true, ImGuiCond_Once);
   const std::string sceneObjectsLabel =
      std::string(Tr("シーンオブジェクト", "Scene Objects")) + "###HierarchySceneObjects";
   const bool sceneObjectsOpen =
      ImGui::TreeNodeEx(sceneObjectsLabel.c_str(), ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth);

   if (editorContext) {
      ImGui::SetItemTooltip("%s", Tr("モデル・パーティクル・UI画面をここにドロップしてルートに配置",
                                     "Drop a model, particle system, or UI screen here to place it at the root"));

      if (ImGui::BeginDragDropTarget()) {
         if (auto* draggedObject = EditorUI::ResolveObjectDragPayload(editorContext->GetObjectStore());
             draggedObject && ImGui::AcceptDragDropPayload(EditorUI::kObjectDragPayloadType)) {
            editorContext->ReorderObject(draggedObject, nullptr, EditorSceneContext::HierarchyDropPosition::After);
         }

         if (const auto* entry = EditorUI::AcceptAssetDrop(EditorAssetType::Unknown, [](const EditorAssetEntry& entry) {
                return entry.type == EditorAssetType::Model || entry.type == EditorAssetType::Particle ||
                       entry.type == EditorAssetType::UIScreen;
             })) {
            FinishInspectorEdit(*editorContext);

            if (editorContext->PlaceAsset(entry->assetId)) {
               editorSelectedAssetId_.clear();
            }
         }

         ImGui::EndDragDropTarget();
      }
   }

   if (sceneObjectsOpen) {
      if (sceneObjects.empty()) {
         ImGui::TextDisabled("%s", Tr("オブジェクトがありません", "No objects"));
      }

      std::unordered_set<Object*> renderedObjects;
      std::function<void(Object*)> drawEntityNode;
      std::function<void(const std::vector<Object*>&)> drawEntityList;
      drawEntityNode = [&](Object* object) {
         if (!object || renderedObjects.contains(object)) return;

         // 再帰へ入る前に記録し、循環した親子参照でも無限再帰しないようにする。
         renderedObjects.insert(object);

         std::vector<Object*> children;

         for (Object* candidate : sceneObjects) {
            if (candidate && candidate->GetParentEntityId() == object->GetEntityId()) {
               children.push_back(candidate);
            }
         }

         ImGui::PushID(object);
         const std::string objectName = object->GetObjectName();
         ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;

         if (children.empty()) {
            flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
         }

         if (selectedObject == object) {
            flags |= ImGuiTreeNodeFlags_Selected;
         }

         const bool isOpen = ImGui::TreeNodeEx(objectName.c_str(), flags);
         const bool selected =
            ImGui::IsItemClicked() || (ImGui::IsItemFocused() && ImGui::IsKeyPressed(ImGuiKey_Enter, false));
         const float labelWidth = ImGui::GetItemRectSize().x - ImGui::GetTreeNodeToLabelSpacing();

         if (ImGui::CalcTextSize(objectName.c_str(), nullptr, true).x > labelWidth) {
            ImGui::SetItemTooltip("%s", objectName.c_str());
         }

         if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID | ImGuiDragDropFlags_PayloadAutoExpire)) {
            // シーン切替などで元の行が描画されなくなれば、ドロップを受け付けない。
            EditorUI::SetObjectDragPayload(*object);
            ImGui::Text("%s", objectName.c_str());
            ImGui::TextDisabled(
               "%s", Tr("行間: 並び替え  オブジェクト上: 子にする", "Between rows: reorder  On object: make child"));
            ImGui::EndDragDropSource();
         }

         if (ImGui::BeginDragDropTarget()) {
            if (editorContext) {
               if (const auto* entry = EditorUI::AcceptAssetDrop(EditorAssetType::Model)) {
                  FinishInspectorEdit(*editorContext);

                  if (editorContext->PlaceAsset(entry->assetId, object)) {
                     editorSelectedAssetId_.clear();
                  }
               }
            }

            if (editorContext) {
               auto* draggedObject = EditorUI::ResolveObjectDragPayload(editorContext->GetObjectStore());

               if (draggedObject && ImGui::AcceptDragDropPayload(EditorUI::kObjectDragPayloadType)) {
                  editorContext->ReorderObject(draggedObject, object, EditorSceneContext::HierarchyDropPosition::Into);
               }
            }

            ImGui::EndDragDropTarget();
         }

         if (selected && editorContext) {
            FinishInspectorEdit(*editorContext);
            editorSelectedAssetId_.clear();
            editorContext->SelectObject(object);
         }

         if (isOpen && !children.empty()) {
            drawEntityList(children);
            ImGui::TreePop();
         }

         ImGui::PopID();
      };

      drawEntityList = [&](const std::vector<Object*>& objects) {
         Object* lastObject = nullptr;

         for (Object* object : objects) {
            if (!object || renderedObjects.contains(object)) {
               continue;
            }

            if (editorContext) {
               DrawHierarchyInsertionDropTarget(
                  *editorContext, object, EditorSceneContext::HierarchyDropPosition::Before);
            }

            drawEntityNode(object);
            lastObject = object;
         }

         if (editorContext && lastObject) {
            DrawHierarchyInsertionDropTarget(
               *editorContext, lastObject, EditorSceneContext::HierarchyDropPosition::After);
         }
      };

      std::vector<Object*> rootObjects;
      rootObjects.reserve(sceneObjects.size());

      for (Object* object : sceneObjects) {
         if (!object) {
            continue;
         }

         const std::string& parentId = object->GetParentEntityId();
         const bool hasVisibleParent =
            !parentId.empty() &&
            std::any_of(sceneObjects.begin(), sceneObjects.end(),
               [&parentId](const Object* candidate) { return candidate && candidate->GetEntityId() == parentId; });

         // 親が非表示・欠損している子もルート扱いにし、編集不能な孤児を作らない。
         if (!hasVisibleParent) {
            rootObjects.push_back(object);
         }
      }

      drawEntityList(rootObjects);

      // 循環や壊れた参照があってもEntityをヒエラルキーから消さない。
      std::vector<Object*> remainingObjects;
      remainingObjects.reserve(sceneObjects.size() - renderedObjects.size());

      for (Object* object : sceneObjects) {
         if (object && !renderedObjects.contains(object)) {
            remainingObjects.push_back(object);
         }
      }

      drawEntityList(remainingObjects);
      ImGui::TreePop();
   }

   ImGui::SetNextItemOpen(true, ImGuiCond_Once);
   const std::string particleSystemsLabel =
      std::string(Tr("パーティクルシステム", "Particle Systems")) + "###HierarchyParticleSystems";

   if (ImGui::TreeNodeEx(particleSystemsLabel.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
      for (size_t i = 0; i < particleSystems.size(); ++i) {
         auto* particleSystem = particleSystems[i];

         if (!particleSystem) {
            continue;
         }

         ImGui::PushID(static_cast<std::int32_t>(sceneObjects.size() + i));

         std::string label = particleSystem->GetName();
         label += "##ParticleSystem_" + std::to_string(i);

         const bool isSelected = (selectedParticleSystem == particleSystem);
         ImGuiTreeNodeFlags flags =
            ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAvailWidth;

         if (isSelected) {
            flags |= ImGuiTreeNodeFlags_Selected;
         }

         ImGui::TreeNodeEx(label.c_str(), flags);

         if (ImGui::IsItemClicked() || (ImGui::IsItemFocused() && ImGui::IsKeyPressed(ImGuiKey_Enter, false))) {
            if (editorContext) {
               FinishInspectorEdit(*editorContext);
               editorSelectedAssetId_.clear();
               editorContext->SelectParticleSystem(particleSystem);
            }
         }

         ImGui::PopID();
      }

      ImGui::TreePop();
   }

   ImGui::End();
}

void RendererEditorController::RefreshSceneCatalog() {
   auto* catalog = EngineContext::GetSceneCatalog();
   if (!catalog) return;
   if (!catalog->Reload()) {
      editorSceneCatalogStatus_ = catalog->GetLastError();
      return;
   }
   editorSceneNames_ = catalog->GetNames();
   editorReleaseStartSceneName_ = catalog->GetInitialSceneName();
   if (!catalog->Contains(editorSelectedSceneName_)) {
      const auto* scene = EngineContext::GetCurrentScene();
      editorSelectedSceneName_ = scene ? scene->GetDefinition().name : editorReleaseStartSceneName_;
   }
   editorSceneCatalogStatus_.clear();
}

bool RendererEditorController::CreateEditorScene(const std::string& name) {
   auto* catalog = EngineContext::GetSceneCatalog();
   if (!catalog || !catalog->CreateScene(name)) {
      editorSceneCatalogStatus_ = catalog ? catalog->GetLastError() : "Scene service is unavailable";
      return false;
   }
   RefreshSceneCatalog();
   editorSelectedSceneName_ = name;
   editorSceneCatalogStatus_ = "Created scene: " + name;
   return true;
}

bool RendererEditorController::SetReleaseStartScene(const std::string& name) {
   auto* catalog = EngineContext::GetSceneCatalog();
   if (!catalog || !catalog->SetInitialScene(name)) {
      editorSceneCatalogStatus_ = catalog ? catalog->GetLastError() : "Scene service is unavailable";
      return false;
   }
   editorReleaseStartSceneName_ = name;
   editorSceneCatalogStatus_ = "Release start scene: " + name;
   return true;
}

void RendererEditorController::ShowInspectorWindow() {
   const std::string windowLabel = StableWindowLabel(Tr("インスペクター", "Inspector"), "Inspector");
   ImGui::Begin(windowLabel.c_str());

   auto* editorContext = GetActiveEditorContext();

   if (editorContext) {
      HandlePanelShortcuts(*editorContext, false);
   }

   if (editorContext && !editorSelectedAssetId_.empty()) {
      if (const auto* entry = editorContext->GetAssetRegistry().FindAsset(editorSelectedAssetId_)) {
         ImGui::TextWrapped("%s", entry->displayName.c_str());
         ImGui::TextDisabled("%s", EditorAssetRegistry::GetAssetTypeLabel(entry->type));
         ImGui::TextWrapped("%s", entry->assetId.c_str());

         if (entry->type == EditorAssetType::Texture) {
            if (Texture* texture = EngineContext::GetTexture(entry->displayName)) {
               ImGui::Text("%u x %u", texture->GetWidth(), texture->GetHeight());

               if (!texture->GetMetadata().IsCubemap()) {
                  const float width = std::max(1.0f, ImGui::GetContentRegionAvail().x);
                  ImGui::Image(ImTextureRef(texture->GetTextureSrvHandleGpu().ptr),
                     ImVec2(width, width * texture->GetHeight() / std::max<size_t>(1, texture->GetWidth())));
               } else {
                  ImGui::TextUnformatted("Cubemap");
               }
            } else {
               ImGui::TextWrapped(
                  "Preview unavailable. Restart the editor to regenerate CookedTextures from the source image.");
            }
         }

         if ((entry->type == EditorAssetType::Model || entry->type == EditorAssetType::Particle ||
                entry->type == EditorAssetType::UIScreen) &&
             ImGui::Button("Place in Scene")) {
            const auto id = entry->assetId;

            if (editorContext->PlaceAsset(id)) {
               editorSelectedAssetId_.clear();
            }
         }

         DrawAssetContextMenu(*editorContext, *entry);
      }

      ImGui::End();
      return;
   }

   Object* selectedObject = editorContext ? editorContext->GetSelectedObject() : nullptr;
   ParticleSystem* selectedParticleSystem = editorContext ? editorContext->GetSelectedParticleSystem() : nullptr;

   if (!selectedObject && !selectedParticleSystem) {
      editorComponentSaveStatusEntityId_.clear();
      editorComponentSaveStatus_.clear();
      ImGui::TextWrapped("%s", Tr("ヒエラルキーでオブジェクト、またはプロジェクトでアセットを選択してください。",
                                  "Select an object in Hierarchy or an asset in Project."));
      ImGui::End();
      return;
   }

   const bool particleEdit = selectedParticleSystem != nullptr;
   const auto before = particleEdit ? editorContext->GetParticleSnapshot(selectedParticleSystem)
                                    : editorContext->GetObjectSnapshot(selectedObject);
   const std::string id = before.value("id", "");

   if (!editorInspectorEntityId_.empty() &&
       (id != editorInspectorEntityId_ || particleEdit != editorInspectorParticle_)) {
      FinishInspectorEdit(*editorContext);
   }

   const auto revision = editorContext->GetEditRevision();
   auto recordInspector = [&]() {
      if (!editorContext || !EngineContext::IsPlayModeEdit() || revision != editorContext->GetEditRevision()) return;

      const auto after = particleEdit ? editorContext->GetParticleSnapshot(selectedParticleSystem)
                                      : editorContext->GetObjectSnapshot(selectedObject);

      if (before != after) {
         if (editorInspectorEntityId_.empty()) {
            editorInspectorEntityId_ = id;
            editorInspectorParticle_ = particleEdit;
            editorInspectorBefore_ = before;
         }

         editorInspectorAfter_ = after;
      }

      if (!ImGui::IsAnyItemActive()) {
         FinishInspectorEdit(*editorContext);
      }
   };

   if (selectedParticleSystem) {
      editorComponentSaveStatusEntityId_.clear();
      editorComponentSaveStatus_.clear();
      std::string particleSystemName = selectedParticleSystem->GetName();
      char particleSystemNameBuffer[kInspectorNameBufferSize]{};
      {
         const size_t copySize = std::min(particleSystemName.size(), sizeof(particleSystemNameBuffer) - 1);
         std::memcpy(particleSystemNameBuffer, particleSystemName.c_str(), copySize);
      }

      if (editorFocusName_) {
         ImGui::SetKeyboardFocusHere();
         editorFocusName_ = false;
      }

      if (ImGui::InputText(Tr("名前", "Name"), particleSystemNameBuffer, sizeof(particleSystemNameBuffer))) {
         selectedParticleSystem->SetName(particleSystemNameBuffer);
      }

      if (editorContext && editorContext->CanDeleteParticleSystem(selectedParticleSystem)) {
         if (ImGui::Button(Tr("削除", "Delete"))) {
            recordInspector();
            FinishInspectorEdit(*editorContext);
            editorContext->DeleteParticleSystem(selectedParticleSystem);
            ImGui::End();
            return;
         }
      }

      if (editorContext) {
         session_->DrawGizmoInspectorControls();
      }

      ImGui::Spacing();

      ParticleSystemEditor::Edit(selectedParticleSystem);
      recordInspector();
      ImGui::End();
      return;
   }

   // 前の選択対象に対する保存結果を別Objectのメッセージとして表示しない。
   if (editorComponentSaveStatusEntityId_ != selectedObject->GetEntityId()) {
      editorComponentSaveStatusEntityId_ = selectedObject->GetEntityId();
      editorComponentSaveStatus_.clear();
   }

   std::string objectName = selectedObject->GetObjectName();
   char objectNameBuffer[kInspectorNameBufferSize]{};
   {
      const size_t copySize = std::min(objectName.size(), sizeof(objectNameBuffer) - 1);
      std::memcpy(objectNameBuffer, objectName.c_str(), copySize);
   }

   if (editorFocusName_) {
      ImGui::SetKeyboardFocusHere();
      editorFocusName_ = false;
   }

   if (ImGui::InputText(Tr("名前", "Name"), objectNameBuffer, sizeof(objectNameBuffer))) {
      selectedObject->SetObjectName(objectNameBuffer);
   }

   if (editorContext) {
      const char* deleteLabel = Tr("削除", "Delete");
      const char* duplicateLabel = Tr("複製", "Duplicate");

      if (editorContext->CanDeleteObject(selectedObject)) {
         if (ImGui::Button(deleteLabel)) {
            recordInspector();
            FinishInspectorEdit(*editorContext);
            editorContext->DeleteSelectedObject();
            ImGui::End();
            return;
         }

         ContinueRowIfFits(ButtonWidth(duplicateLabel));
      }

      if (ImGui::Button(duplicateLabel)) {
         recordInspector();
         FinishInspectorEdit(*editorContext);
         editorContext->DuplicateSelectedObject();
      }

      if (ImGui::TreeNode(Tr("エンティティ情報###EntityDetails", "Entity Details###EntityDetails"))) {
         ImGui::TextWrapped("%s: %s", Tr("エンティティID", "Entity ID"), selectedObject->GetEntityId().c_str());

         if (!selectedObject->GetParentEntityId().empty()) {
            ImGui::TextWrapped(
               "%s: %s", Tr("親エンティティID", "Parent ID"), selectedObject->GetParentEntityId().c_str());
         }

         ImGui::TreePop();
      }

      ImGui::Spacing();
   }

   // Inspector描画中にComponentコンテナを変更せず、描画完了後に要求を処理してiteratorを安定させる。
   const ComponentInspectorAction componentAction =
      DrawObjectComponentInspector(*selectedObject, EngineContext::IsInPlayMode());

   if (!componentAction.savedTypeName.empty()) {
      const std::string componentDisplayName = LocalizeObjectComponentTypeName(componentAction.savedTypeName.c_str());

      if (EngineContext::SavePlayModeComponent(*selectedObject, componentAction.savedTypeName)) {
         editorComponentSaveStatus_ = std::string(Tr("保存しました: ", "Saved: ")) + componentDisplayName;
      } else {
         editorComponentSaveStatus_ =
            std::string(Tr("保存できませんでした: ", "Could not save: ")) + componentDisplayName;
      }
   }

   if (!editorComponentSaveStatus_.empty()) {
      ImGui::TextWrapped("%s", editorComponentSaveStatus_.c_str());
      ImGui::Spacing();
   }

   if (!componentAction.removedTypeName.empty()) {
      if (editorContext) {
         recordInspector();
         FinishInspectorEdit(*editorContext);
         editorContext->RemoveComponentFromSelectedObject(componentAction.removedTypeName);
      } else {
         selectedObject->RemoveComponentByTypeName(componentAction.removedTypeName);
      }
   }

   ImGui::PushID("InspectorAddComponent");
   const std::string addComponentHeader =
      std::string(Tr("コンポーネント追加", "Add Component")) + "###InspectorAddComponentHeader";

   if (ImGui::CollapsingHeader(addComponentHeader.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
      std::vector<std::string> addableComponentTypeNames;
      const auto registeredTypeNames = ComponentRegistry::GetInstance().GetRegisteredTypeNames(*selectedObject);
      addableComponentTypeNames.reserve(registeredTypeNames.size());

      for (const auto& typeName : registeredTypeNames) {
         if (!selectedObject->HasComponentByTypeName(typeName)) {
            addableComponentTypeNames.push_back(typeName);
         }
      }

      if (addableComponentTypeNames.empty()) {
         ImGui::Text("%s", Tr("追加できるコンポーネントがありません", "No addable components"));
      } else {
         editorSelectedAddComponentIndex_ = std::clamp(
            editorSelectedAddComponentIndex_, 0, static_cast<std::int32_t>(addableComponentTypeNames.size() - 1));
         const char* selectedTypeName = addableComponentTypeNames[editorSelectedAddComponentIndex_].c_str();
         const std::string selectedDisplayName = LocalizeObjectComponentTypeName(selectedTypeName);

         const std::string typeLabel = std::string(Tr("タイプ", "Type")) + "##ComponentType";

         if (ImGui::BeginCombo(typeLabel.c_str(), selectedDisplayName.c_str())) {
            for (size_t i = 0; i < addableComponentTypeNames.size(); ++i) {
               const bool selected = (static_cast<std::int32_t>(i) == editorSelectedAddComponentIndex_);
               const std::string displayLabel = LocalizeObjectComponentTypeName(addableComponentTypeNames[i].c_str()) +
                                                "##" + addableComponentTypeNames[i];

               if (ImGui::Selectable(displayLabel.c_str(), selected)) {
                  editorSelectedAddComponentIndex_ = static_cast<std::int32_t>(i);
               }

               if (selected) {
                  ImGui::SetItemDefaultFocus();
               }
            }

            ImGui::EndCombo();
         }

         const std::string addButtonLabel = std::string(Tr("追加", "Add Component")) + "##Button";

         if (ImGui::Button(addButtonLabel.c_str())) {
            if (editorContext) {
               recordInspector();
               FinishInspectorEdit(*editorContext);
               editorContext->AddComponentToSelectedObject(addableComponentTypeNames[editorSelectedAddComponentIndex_]);
            } else {
               selectedObject->AddComponentByTypeName(addableComponentTypeNames[editorSelectedAddComponentIndex_]);
            }
         }
      }
   }

   ImGui::PopID();

   ImGui::Spacing();
   recordInspector();

   ImGui::End();
}

void RendererEditorController::ShowSceneOverlay(
   float viewportX, float viewportY, float viewportWidth, float viewportHeight) {
   auto* editorContext = GetActiveEditorContext();

   if (!editorContext) return;

   // Drop、Gizmo、クリック選択の順に処理し、同じクリックで生成直後の選択が上書きされないようにする。
   HandlePanelShortcuts(*editorContext, false);

   if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
      const auto mouse = ImGui::GetMousePos();

      if (mouse.x >= viewportX && mouse.x <= viewportX + viewportWidth && mouse.y >= viewportY &&
          mouse.y <= viewportY + viewportHeight) {
         FinishInspectorEdit(*editorContext);
         editorSelectedAssetId_.clear();
      }
   }

   session_->AcceptViewportAssetDrop();

   if (editorContext->GetSelectedObject() || editorContext->GetSelectedParticleSystem()) {
      editorSelectedAssetId_.clear();
   }

   session_->DrawTransformGizmo(viewportX, viewportY, viewportWidth, viewportHeight);

   if (auto* currentScene = EngineContext::GetCurrentScene()) {
      if (auto* cameraEditor = session_->GetCameraEditor()) {
         cameraEditor->DrawSceneGizmos(
            EngineContext::GetActiveCamera(), viewportX, viewportY, viewportWidth, viewportHeight);
      }
   }

   session_->HandleViewportClickSelection(viewportX, viewportY, viewportWidth, viewportHeight);
}

void RendererEditorController::MarkActiveSceneDirty() {
   if (auto* editorContext = GetActiveEditorContext()) {
      editorContext->MarkDirty();
   }
}

EditorSceneContext* RendererEditorController::GetActiveEditorContext() const {
   return session_ ? session_->GetContext() : nullptr;
}

void RendererEditorController::DrawAssetEntry(EditorSceneContext& context, const EditorAssetEntry& entry) {
   ImGui::PushID(entry.assetId.c_str());
   const bool selected = entry.assetId == editorSelectedAssetId_;
   const char* type = EditorAssetRegistry::GetAssetTypeLabel(entry.type);
   const float itemHeight = editorAssetIconView_ ? editorThumbnailSize_ + ImGui::GetTextLineHeightWithSpacing() * 2.0f
                                                 : ImGui::GetFrameHeight();
   const float width = std::max(1.0f, ImGui::GetContentRegionAvail().x);
   const ImVec2 start = ImGui::GetCursorScreenPos();
   const std::string text = editorAssetIconView_ || entry.type == EditorAssetType::Folder
                               ? "##Asset"
                               : std::string("[") + type + "] " + entry.displayName;
   const bool clicked =
      ImGui::Selectable(text.c_str(), selected, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(width, itemHeight));
   // Selectableは画面外でもレイアウトを進めるが、サムネイルのGPU読込は表示項目だけに限定する。
   if (!ImGui::IsItemVisible()) {
      ImGui::PopID();
      return;
   }
   const bool hovered = ImGui::IsItemHovered();
   const bool doubleClicked = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);

   if (clicked) {
      SelectAsset(context, entry.assetId);
   }

   if (hovered) {
      ImGui::SetTooltip("%s\n%s", entry.assetId.c_str(), type);
   }

   if (selected && editorRevealAsset_) {
      ImGui::SetScrollHereY();
      editorRevealAsset_ = false;
   }

   EmitAssetDragPayload(entry);

   if (entry.type == EditorAssetType::Folder) {
      AcceptAssetMove(context, entry.assetId);
   }

   DrawAssetContextMenu(context, entry);

   if (editorAssetIconView_) {
      auto* draw = ImGui::GetWindowDrawList();
      Texture* texture =
         entry.type == EditorAssetType::Folder
            ? EngineContext::GetTexture(kFolderIconAssetId)
            : (entry.type == EditorAssetType::Texture ? EngineContext::GetTexture(entry.displayName) : nullptr);
      const ImVec2 iconMin(start.x + std::max(0.0f, (width - editorThumbnailSize_) * 0.5f), start.y + 2.0f);
      const ImVec2 iconMax(iconMin.x + editorThumbnailSize_, iconMin.y + editorThumbnailSize_);

      if (texture && !texture->GetMetadata().IsCubemap()) {
         draw->AddImage(ImTextureRef(texture->GetTextureSrvHandleGpu().ptr), iconMin, iconMax);
      } else {
         draw->AddRectFilled(iconMin, iconMax, ImGui::GetColorU32(ImGuiCol_FrameBg), 4.0f);
         draw->AddText(ImVec2(iconMin.x + 4, iconMin.y + 4), ImGui::GetColorU32(ImGuiCol_TextDisabled), type);
      }

      const auto name = TruncateTextWithEllipsis(entry.displayName, width);
      draw->AddText(ImVec2(start.x, iconMax.y + 2), ImGui::GetColorU32(ImGuiCol_Text), name.c_str());
   } else if (entry.type == EditorAssetType::Folder) {
      auto* draw = ImGui::GetWindowDrawList();
      const float iconSize = ImGui::GetFontSize();
      const float y = start.y + (itemHeight - iconSize) * 0.5f;
      Texture* icon = EngineContext::GetTexture(kFolderIconAssetId);
      const float textX = icon ? start.x + iconSize + ImGui::GetStyle().ItemInnerSpacing.x : start.x;

      if (icon) {
         draw->AddImage(ImTextureRef(icon->GetTextureSrvHandleGpu().ptr), ImVec2(start.x, y),
            ImVec2(start.x + iconSize, y + iconSize));
      }

      const auto name = TruncateTextWithEllipsis(entry.displayName, std::max(0.0f, start.x + width - textX));
      draw->AddText(ImVec2(textX, y), ImGui::GetColorU32(ImGuiCol_Text), name.c_str());
   }

   if (doubleClicked) {
      if (entry.type == EditorAssetType::Folder) {
         NavigateToFolder(entry.assetId);
      } else if (entry.type == EditorAssetType::Scene) {
         auto* catalog = EngineContext::GetSceneCatalog();
         bool found = false;
         if (catalog && catalog->Reload()) {
            for (const auto& name : catalog->GetNames()) {
               const auto expected = std::filesystem::path("resources") /
                                     std::filesystem::path(std::u8string(entry.assetId.begin(), entry.assetId.end()));
               if (catalog->Find(name)->filePath.lexically_normal() == expected.lexically_normal()) {
                  RequestSceneOpen(name);
                  found = true;
                  break;
               }
            }
         }
         if (!found) {
            editorAssetStatus_ = catalog && !catalog->GetLastError().empty()
                                    ? catalog->GetLastError()
                                    : "This scene is not registered in the catalog";
         }
      }
   }

   ImGui::PopID();
}

void RendererEditorController::NavigateToFolder(const std::string& folderId) {
   editorCurrentFolder_ = folderId;
   editorTreeRevealFolder_ = folderId;
}

void RendererEditorController::DrawAssetTree(EditorSceneContext& context) {
   if (ImGui::Selectable("Resources", editorCurrentFolder_.empty())) {
      NavigateToFolder({});
   }

   AcceptAssetMove(context, {});
   const auto& registry = context.GetAssetRegistry();
   const auto& assets = registry.GetAllAssets();

   // 明示的な移動時だけ祖先を一度開く。選択中でも、ユーザーが閉じた状態を上書きしない。
   std::string revealFolder;
   revealFolder.swap(editorTreeRevealFolder_);
   Texture* folderIcon = EngineContext::GetTexture(kFolderIconAssetId);
   const ImTextureRef icon(folderIcon ? folderIcon->GetTextureSrvHandleGpu().ptr : 0);
   std::function<void(const std::string&)> draw = [&](const std::string& parent) {
      for (const auto index : registry.GetChildren(parent)) {
         const auto& entry = assets[index];

         if (entry.type != EditorAssetType::Folder) {
            continue;
         }

         ImGui::PushID(entry.assetId.c_str());
         const bool open = ImGuiHelper::DrawFolderTreeNode(entry.displayName.c_str(),
            editorCurrentFolder_ == entry.assetId, revealFolder.starts_with(entry.assetId + "/"), icon);

         if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
            editorCurrentFolder_ = entry.assetId;
         }

         if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", entry.assetId.c_str());
         }

         EmitAssetDragPayload(entry);
         AcceptAssetMove(context, entry.assetId);
         DrawAssetContextMenu(context, entry);

         if (open) {
            draw(entry.assetId);
            ImGui::TreePop();
         }

         ImGui::PopID();
      }
   };
   draw({});
}

void RendererEditorController::EmitAssetDragPayload(const EditorAssetEntry& entry) const {
   if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
      ImGui::SetDragDropPayload("EDITOR_ASSET", entry.assetId.c_str(), entry.assetId.size() + 1);
      ImGui::Text("[%s] %s", EditorAssetRegistry::GetAssetTypeLabel(entry.type), entry.assetId.c_str());

      if (entry.type == EditorAssetType::Model || entry.type == EditorAssetType::Particle ||
          entry.type == EditorAssetType::UIScreen) {
         ImGui::TextUnformatted("Scene: 8 units in front of camera. Hierarchy: model becomes child at local origin.");
      }

      ImGui::EndDragDropSource();
   }
}

void RendererEditorController::SelectAsset(EditorSceneContext& context, const std::string& id) {
   FinishInspectorEdit(context);
   editorSelectedAssetId_ = id;
   context.SelectObject(nullptr);
   context.SelectParticleSystem(nullptr);
}

void RendererEditorController::FinishInspectorEdit(EditorSceneContext& context) {
   if (editorInspectorEntityId_.empty()) return;

   if (editorInspectorBefore_ != editorInspectorAfter_ && !editorInspectorAfter_.is_null()) {
      if (editorInspectorParticle_) {
         context.CommitParticleEdit(editorInspectorEntityId_, editorInspectorBefore_, editorInspectorAfter_);
      } else {
         context.CommitObjectEdit(editorInspectorEntityId_, editorInspectorBefore_, editorInspectorAfter_);
      }
   }

   editorInspectorEntityId_.clear();
   editorInspectorBefore_ = {};
   editorInspectorAfter_ = {};
}

void RendererEditorController::HandlePanelShortcuts(EditorSceneContext& context, bool projectPanel) {
   const auto& io = ImGui::GetIO();

   if (!EngineContext::IsPlayModeEdit() || io.WantTextInput || ImGui::IsAnyItemActive() ||
       !ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
      return;
   }

   if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
      FinishInspectorEdit(context);
      context.Save();
   }


   if (projectPanel) {
      if (editorSelectedAssetId_.empty()) return;

      if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false)) {
         editorAssetOperation_ = EditorAssetOperation::Duplicate;
         editorAssetOperationId_ = editorSelectedAssetId_;
      }

      if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
         editorAssetOperation_ = EditorAssetOperation::Delete;
         editorAssetOperationId_ = editorSelectedAssetId_;
      }

      if (ImGui::IsKeyPressed(ImGuiKey_F2, false)) {
         editorAssetOperation_ = EditorAssetOperation::Rename;
         editorAssetOperationId_ = editorSelectedAssetId_;
         const auto name = editorSelectedAssetId_.substr(editorSelectedAssetId_.find_last_of('/') + 1);

         if (name.size() < sizeof(editorAssetName_)) {
            std::snprintf(editorAssetName_, sizeof(editorAssetName_), "%s", name.c_str());
         }
      }
   } else if (editorSelectedAssetId_.empty()) {
      if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false)) {
         FinishInspectorEdit(context);
         context.DuplicateSelectedObject();
      }

      if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
         FinishInspectorEdit(context);
         context.DeleteSelection();
      }

      if (ImGui::IsKeyPressed(ImGuiKey_F2, false)) {
         editorFocusName_ = true;
         ImGui::SetWindowFocus(StableWindowLabel(Tr("インスペクター", "Inspector"), "Inspector").c_str());
      }
   }
}

EditorAssetCommandContext RendererEditorController::MakeAssetCommandContext(EditorSceneContext& context) const {
   return {context.GetAssetRegistry(), EngineContext::IsPlayModeEdit(), context.IsDirty() || context.HasEditHistory(),
      [&context]() { return context.SerializeToJson().dump(); }};
}

const std::string& RendererEditorController::GetAssetOperationRestriction(EditorAssetOperation operation) const {
   return editorAssetRestrictions_[static_cast<size_t>(operation)];
}

void RendererEditorController::CheckAssetOperations(EditorSceneContext& context, const std::string& id) {
   const auto commandContext = MakeAssetCommandContext(context);
   const auto scenePath = context.GetSceneFilePath().generic_u8string();
   const std::string key = id + "\n" + std::to_string(commandContext.registry.GetRevision()) + "\n" +
                           std::string(scenePath.begin(), scenePath.end()) + "\n" +
                           std::to_string(commandContext.editMode) + std::to_string(commandContext.hasSceneEdits);

   if (key == editorAssetCheckKey_) return;

   editorAssetCheckKey_ = key;

   // 保存済み参照の走査結果を共有し、入力欄の編集だけではファイルを再走査しない。
   for (const auto operation : {EditorAssetOperation::CreateFolder, EditorAssetOperation::Rename,
           EditorAssetOperation::Duplicate, EditorAssetOperation::Delete}) {
      auto command = CreateEditorAssetCommand({.operation = operation, .assetId = id});
      editorAssetRestrictions_[static_cast<size_t>(operation)] = command->CheckAvailability(commandContext);
   }

   editorAssetRestrictions_[static_cast<size_t>(EditorAssetOperation::Move)] =
      GetAssetOperationRestriction(EditorAssetOperation::Rename);
   editorAssetDeleteReferences_.clear();
   editorAssetDeleteReferencesLoaded_ = false;
}

void RendererEditorController::DrawAssetContextMenu(EditorSceneContext& context, const EditorAssetEntry& entry) {
   if (!ImGui::BeginPopupContextItem("AssetActions")) return;

   // ファイル参照の調査はポップアップを開いた時だけ。描画ごとの読込を避ける。
   if (ImGui::IsWindowAppearing()) {
      editorAssetCheckKey_.clear();
      editorAssetStatus_.clear();
   }

   CheckAssetOperations(context, entry.assetId);
   ImGui::TextWrapped("%s", entry.assetId.c_str());

   if (ImGui::MenuItem("Show in Explorer")) {
      const auto absolute = std::filesystem::absolute(entry.filePath);
      const auto argument = L"/select,\"" + absolute.wstring() + L"\"";

      if (reinterpret_cast<INT_PTR>(
             ShellExecuteW(nullptr, L"open", L"explorer.exe", argument.c_str(), nullptr, SW_SHOWNORMAL)) <= 32) {
         editorAssetStatus_ = "Explorer could not be opened";
      }
   }

   const bool editable = EngineContext::IsPlayModeEdit();
   ImGui::BeginDisabled(!editable);
   const bool builtIn = entry.assetId == "engine" || entry.assetId.starts_with("engine/");

   if (entry.type == EditorAssetType::Folder) {
      if (ImGui::MenuItem("Create Folder", nullptr, false, !builtIn)) {
         editorAssetOperation_ = EditorAssetOperation::CreateFolder;
         editorAssetOperationId_ = entry.assetId;
         std::snprintf(editorAssetName_, sizeof(editorAssetName_), "%s", "New Folder");
      }

      if (builtIn && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
         ImGui::SetTooltip("Engine resource folders use built-in names.");
      }
   }

   if (ImGui::MenuItem(
          "Duplicate", "Ctrl+D", false, GetAssetOperationRestriction(EditorAssetOperation::Duplicate).empty())) {
      editorAssetOperation_ = EditorAssetOperation::Duplicate;
      editorAssetOperationId_ = entry.assetId;
   }

   if (!GetAssetOperationRestriction(EditorAssetOperation::Duplicate).empty() &&
       ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ImGui::SetTooltip("%s", GetAssetOperationRestriction(EditorAssetOperation::Duplicate).c_str());
   }

   const auto filename = entry.filePath.filename().u8string();
   const std::string name(filename.begin(), filename.end());
   const bool canRename =
      GetAssetOperationRestriction(EditorAssetOperation::Rename).empty() && name.size() < sizeof(editorAssetName_);

   if (ImGui::MenuItem("Rename", "F2", false, canRename)) {
      editorAssetOperation_ = EditorAssetOperation::Rename;
      editorAssetOperationId_ = entry.assetId;
      std::snprintf(editorAssetName_, sizeof(editorAssetName_), "%s", name.c_str());
   }

   if (!canRename && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      const char* reason = name.size() >= sizeof(editorAssetName_)
                              ? "This filename exceeds the supported edit field length."
                              : GetAssetOperationRestriction(EditorAssetOperation::Rename).c_str();
      ImGui::SetTooltip("%s", reason);
   }

   if (ImGui::MenuItem("Delete", "Delete", false, GetAssetOperationRestriction(EditorAssetOperation::Delete).empty())) {
      editorAssetOperation_ = EditorAssetOperation::Delete;
      editorAssetOperationId_ = entry.assetId;
   }

   if (!GetAssetOperationRestriction(EditorAssetOperation::Delete).empty() &&
       ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ImGui::SetTooltip("%s", GetAssetOperationRestriction(EditorAssetOperation::Delete).c_str());
   }

   ImGui::EndDisabled();
   ImGui::EndPopup();
}

void RendererEditorController::AcceptAssetMove(EditorSceneContext& context, const std::string& folder) {
   if (!ImGui::BeginDragDropTarget()) return;

   if (const auto* payload = ImGui::AcceptDragDropPayload(
          "EDITOR_ASSET", ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect)) {
      const auto* entry = context.GetAssetRegistry().ResolveAssetPayload(payload->Data, payload->DataSize);
      std::string destination;
      std::string restriction = "Invalid destination";

      if (entry) {
         CheckAssetOperations(context, entry->assetId);
         const size_t separator = entry->assetId.find_last_of('/');
         const std::string filename =
            separator == std::string::npos ? entry->assetId : entry->assetId.substr(separator + 1);
         destination = folder.empty() ? filename : folder + "/" + filename;
         auto command = CreateEditorAssetCommand(
            {.operation = EditorAssetOperation::Move, .assetId = entry->assetId, .destinationId = destination});
         restriction = GetAssetOperationRestriction(EditorAssetOperation::Move);

         if (restriction.empty()) {
            restriction = command->ValidateArguments(MakeAssetCommandContext(context));
         }
      }

      if (restriction.empty() && payload->IsPreview()) {
         ImGui::GetWindowDrawList()->AddRect(
            ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), ImGui::GetColorU32(ImGuiCol_DragDropTarget), 0, 0, 2);
      }

      if (payload->IsDelivery()) {
         if (restriction.empty()) {
            editorAssetOperation_ = EditorAssetOperation::Move;
            editorAssetOperationId_ = entry->assetId;
            editorAssetMoveDestination_ = destination;
         } else {
            editorAssetStatus_ = restriction;
         }
      }
   }

   ImGui::EndDragDropTarget();
}

void RendererEditorController::DrawAssetDialogs(EditorSceneContext& context) {
   // Registryの再構築は描画が終わった後だけ行い、走査中のEntry参照を失効させない。
   if (editorAssetOperation_ != EditorAssetOperation::None) {
      ImGui::OpenPopup("Asset Operation");
   }

   const float fontScale = ImGui::GetFontSize() / 13.0f;
   ImGui::SetNextWindowSize(
      ImVec2(std::min(560.0f * fontScale, std::max(200.0f, ImGui::GetIO().DisplaySize.x - 32.0f)), 0.0f),
      ImGuiCond_Appearing);

   if (!ImGui::BeginPopupModal("Asset Operation", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

   if (ImGui::IsWindowAppearing()) {
      editorAssetCheckKey_.clear();
      editorAssetStatus_.clear();
   }

   CheckAssetOperations(context, editorAssetOperationId_);
   auto commandContext = MakeAssetCommandContext(context);
   auto command = CreateEditorAssetCommand(
      {editorAssetOperation_, editorAssetOperationId_, editorAssetName_, editorAssetMoveDestination_});

   if (!command) {
      ImGui::CloseCurrentPopup();
      ImGui::EndPopup();
      return;
   }

   ImGui::TextWrapped("%s: %s", command->GetName(), editorAssetOperationId_.c_str());

   if (editorAssetOperation_ == EditorAssetOperation::Rename ||
       editorAssetOperation_ == EditorAssetOperation::CreateFolder) {
      if (ImGui::InputText("Name", editorAssetName_, sizeof(editorAssetName_))) {
         command = CreateEditorAssetCommand(
            {editorAssetOperation_, editorAssetOperationId_, editorAssetName_, editorAssetMoveDestination_});
      }
   }

   if (editorAssetOperation_ == EditorAssetOperation::Move) {
      ImGui::TextWrapped("Destination: %s", editorAssetMoveDestination_.c_str());
   }

   if (editorAssetOperation_ == EditorAssetOperation::Delete) {
      if (!editorAssetDeleteReferencesLoaded_) {
         editorAssetDeleteReferences_ = command->GetReferences(commandContext);
         editorAssetDeleteReferencesLoaded_ = true;
      }

      ImGui::TextWrapped(
         "Delete from disk? This operation cannot be undone. References below will be missing after reload.");
      ImGui::BeginChild("DeleteReferences", ImVec2(0.0f, 120.0f * fontScale), true);

      for (const auto& reference : editorAssetDeleteReferences_) {
         ImGui::Bullet();
         ImGui::SameLine();
         ImGui::TextWrapped("%s", reference.c_str());
      }

      ImGui::EndChild();
      ImGui::TextWrapped("The active scene and loaded resources can retain cached data until reload.");
   }

   // 入力欄の編集結果だけを更新し、重い対象検証はキャッシュする。実行時はCommandが両方を再検証する。
   std::string restriction = GetAssetOperationRestriction(editorAssetOperation_);

   if (restriction.empty()) {
      restriction = command->ValidateArguments(commandContext);
   }

   const auto* asset = context.GetAssetRegistry().FindAsset(editorAssetOperationId_);

   if (editorAssetOperation_ == EditorAssetOperation::Rename && asset &&
       asset->filePath.filename().u8string().size() >= sizeof(editorAssetName_)) {
      restriction = "This filename exceeds the supported edit field length.";
   }

   if (!restriction.empty()) {
      ImGui::TextWrapped("%s", restriction.c_str());
   }

   ImGui::BeginDisabled(!restriction.empty());

   if (ImGui::Button(editorAssetOperation_ == EditorAssetOperation::Delete ? "Delete permanently" : "Apply")) {
      const auto result = command->Execute(commandContext);
      editorAssetStatus_ = result.succeeded ? std::string(command->GetName()) + " completed" : result.error;

      if (result.succeeded) {
         if (assetManager_ && assetManager_->GetTextureManager()) {
            assetManager_->GetTextureManager()->RefreshFailedLoads();
         }

         editorAssetQueryKey_.clear();
         editorAssetCheckKey_.clear();

         if (!result.assetId.empty()) {
            const size_t separator = result.assetId.find_last_of('/');
            NavigateToFolder(separator == std::string::npos ? "" : result.assetId.substr(0, separator));
            SelectAsset(context, result.assetId);
         } else if (editorSelectedAssetId_ == editorAssetOperationId_) {
            editorSelectedAssetId_.clear();
         }

         editorAssetOperation_ = EditorAssetOperation::None;
         ImGui::CloseCurrentPopup();
      }
   }

   ImGui::EndDisabled();
   ContinueRowIfFits(ImGui::CalcTextSize("Cancel").x + ImGui::GetStyle().FramePadding.x * 2);

   if (ImGui::Button("Cancel")) {
      editorAssetOperation_ = EditorAssetOperation::None;
      ImGui::CloseCurrentPopup();
   }

   if (!editorAssetStatus_.empty()) {
      ImGui::TextWrapped("%s", editorAssetStatus_.c_str());
   }

   ImGui::EndPopup();
}

void RendererEditorController::RequestSceneOpen(const std::string& name, bool reload) {
   if (!GetActiveEditorContext() || !EngineContext::IsPlayModeEdit()) return;
   const auto* scene = EngineContext::GetCurrentScene();
   editorPendingSceneName_ = name;
   editorPendingAction_ =
      reload || (scene && name == scene->GetDefinition().name) ? PendingAction::ReloadScene : PendingAction::OpenScene;
   editorUnsavedDialogRequested_ = true;
}

void RendererEditorController::RequestApplicationClose() {
   if (editorPendingAction_ == PendingAction::SaveAfterPlayStop) return;

   editorPendingAction_ = PendingAction::CloseApplication;
   editorUnsavedDialogRequested_ = true;
}

void RendererEditorController::ApplyPendingAction(EditorSceneContext& context) {
   if (editorPendingAction_ == PendingAction::CloseApplication) {
      PostQuitMessage(0);
   } else if (editorPendingAction_ == PendingAction::ReloadScene) {
      editorSceneReloadRequested_ = true;
      editorSceneReloadFilePath_ = context.GetSceneFilePath();
   } else {
      EngineContext::RequestSceneChange(editorPendingSceneName_);
   }
}

void RendererEditorController::DrawUnsavedSceneDialog(EditorSceneContext& context) {
   if (editorUnsavedDialogRequested_) {
      editorUnsavedDialogRequested_ = false;
      editorSaveError_.clear();

      if (EngineContext::IsPlayModeEdit()) {
         FinishInspectorEdit(context);
         session_->FinishViewportEdits();
      }

      const bool closing = editorPendingAction_ == PendingAction::CloseApplication;
      if (!session_->HasUnsavedScene() && (!closing || assetManager_->GetParameterAssetStore().GetDirtyIds().empty())) {
         ApplyPendingAction(context);
         return;
      }

      ImGui::OpenPopup("Unsaved Scene");
   }

   if (!ImGui::BeginPopupModal("Unsaved Scene", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

   const bool restoreRequested = editorPendingAction_ == PendingAction::SaveAfterPlayStop;

   if (restoreRequested) {
      editorPendingAction_ = PendingAction::CloseApplication;

      if (EngineContext::IsInPlayMode()) {
         editorSaveError_ = EngineContext::GetSceneManager()->GetLastResult().message;
      }
   }

   const bool closing = editorPendingAction_ == PendingAction::CloseApplication;
   ImGui::TextWrapped("%s", closing
                               ? Tr("終了前にシーンと共通設定の変更を保存しますか？",
                                    "Save scene and shared settings changes before exiting?")
                               : Tr("シーンを開く前に変更を保存しますか？", "Save changes before opening the scene?"));

   const bool save = ImGui::Button(Tr("保存", "Save")) || (restoreRequested && EngineContext::IsPlayModeEdit());

   if (save && SavePendingChanges(context)) {
      ApplyPendingAction(context);
      ImGui::CloseCurrentPopup();
   }

   ImGui::SameLine();

   if (ImGui::Button(Tr("破棄", "Discard"))) {
      ApplyPendingAction(context);
      ImGui::CloseCurrentPopup();
   }

   ImGui::SameLine();

   if (ImGui::Button(Tr("キャンセル", "Cancel"))) {
      ImGui::CloseCurrentPopup();
   }

   if (!editorSaveError_.empty()) {
      ImGui::TextWrapped("%s", editorSaveError_.c_str());
   }

   ImGui::EndPopup();
}

bool RendererEditorController::SavePendingChanges(EditorSceneContext& context) {
   if (session_->HasUnsavedScene()) {
      if (EngineContext::IsInPlayMode()) {
         // 再生中のワールドを保存しないよう、開始時の編集シーンが復元された次のフレームまで待つ。
         EngineContext::RequestPlayModeStop();
         editorPendingAction_ = PendingAction::SaveAfterPlayStop;
         return false;
      }

      if (!context.Save()) {
         editorSaveError_ = context.GetLastStatusMessage();
         return false;
      }
   }

   // シーン切替をまたいで保持される共通設定は、アプリ終了時にまとめて保存する。
   auto& parameters = assetManager_->GetParameterAssetStore();

   if (editorPendingAction_ == PendingAction::CloseApplication && !parameters.SaveAll()) {
      editorSaveError_ = parameters.GetLastError();
      return false;
   }

   return true;
}

} // namespace GameEngine

#endif
