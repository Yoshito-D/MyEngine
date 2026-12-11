#include "GameEngine/pch.h"
#include <algorithm>
#include "GameEngine/UI/UISystem.h"
#include "GameEngine/UI/UIComponents.h"
#include "GameEngine/UI/UIScreenAssetSerializer.h"
#include "GameEngine/UI/UIAnimationComponent.h"
#include <fstream>
#include <cstdint>
#include "GameEngine/Editor/EditorSceneContext.h"

#ifdef USE_IMGUI

#include "GameEngine/Object/Component/Base/TransformComponent.h"
#include "GameEngine/Object/Component/Rendering/RenderComponent.h"
#include "GameEngine/Object/Component/Rendering/LightComponent.h"
#include "GameEngine/Object/Component/UI/UITextComponent.h"
#include "GameEngine/Effects/Particles/ParticleSystem.h"
#include "GameEngine/Framework/EngineContext.h"
#include "GameEngine/Assets/ParameterAssetStore.h"
#include "GameEngine/Object/Model/Model.h"
#include "GameEngine/Object/Skybox/Skybox.h"
#include "GameEngine/Scene/Camera/Camera.h"
#include "GameEngine/Scene/Camera/Core/CinemachineBrain.h"
#include "GameEngine/Scene/Camera/Core/VirtualCamera.h"
#include "GameEngine/Scene/SceneWorld.h"
#include "GameEngine/Object/Sprite/Sprite.h"
#include "GameEngine/Object/Text/UIText.h"
#include "GameEngine/Editor/ImGui/ImGuiHelper.h"
#include "GameEngine/Editor/EditorReferenceWidgets.h"
#include "GameEngine/Editor/EditorSceneSession.h"
#include "GameEngine/Utility/Logger.h"
#include "GameEngine/Utility/JsonFile.h"
#include "ImGuizmo.h"
#include "imgui.h"
#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <objbase.h>
#include <string>
#include <string_view>

#include "GameEngine/Editor/EditorSceneGeometry.h"

namespace GameEngine {

using namespace EditorSceneGeometry;

namespace {
/// @brief 共有設定の確定値を、シーンの保存状態とは独立して復元する。
class EditParameterAssetCommand final : public IEditorCommand {
public:
   /// @brief 対象のIDと、検証・適用に成功した変更前後の設定を保持する。
   EditParameterAssetCommand(std::string id, nlohmann::json before, nlohmann::json after)
      : id_(std::move(id)), before_(std::move(before)), after_(std::move(after)) {}

   /// @brief 変更後の設定を復元する。
   bool Execute(EditorCommandTarget& target) override { return target.ApplyParameterAsset(id_, after_); }

   /// @brief 変更直前の設定を復元する。
   bool Undo(EditorCommandTarget& target) override { return target.ApplyParameterAsset(id_, before_); }

   /// @brief 変更対象が共有設定ファイルであるためfalseを返す。
   bool AffectsScene() const override { return false; }

   /// @brief Undo/Redoのメニューに表示する操作名を返す。
   const char* GetName() const override { return "Edit Shared Settings"; }

private:
   std::string id_;
   nlohmann::json before_;
   nlohmann::json after_;
};

void FinishCameraEdits(EditorSceneContext& context) {
   auto* session = EngineContext::GetEditorSceneSession();

   if (session && session->GetContext() == &context) {
      if (auto* editor = session->GetCameraEditor()) {
         editor->FinishEdits();
      }
   }
}
} // namespace

void EditorSceneContext::Initialize(const SceneDefinition& definition) {
   definition_ = definition;
   isDirty_ = false;
   SetStatus("Editor scene initialized");
   selectedObject_ = nullptr;
   selectedParticleSystem_ = nullptr;
   FinishParameterEdit();
   commandStack_.Clear();

   // 前シーンの非所有ポインターや安定キーを持ち越すと別シーンのEntityへ誤適用されるため一括で破棄する。
   hierarchyOrder_.clear();
   assetRegistry_.Scan();
}

void EditorSceneContext::Suspend() {
   FinishParameterEdit();

   // 次のワールドで実体のアドレスが再利用されても、切替前のドラッグを誤って適用しない。
   EditorUI::CancelObjectDrag();
   suspendedObjectId_ = Store().GetId(selectedObject_);
   suspendedParticleId_ = Store().GetId(selectedParticleSystem_);
   selectedObject_ = nullptr;
   selectedParticleSystem_ = nullptr;
}

void EditorSceneContext::Rebind(
   SceneWorld& world, const SceneDefinition& definition, const nlohmann::json& data, bool preserve) {
   world_ = &world;
   if (!preserve) {
      Initialize(definition);
   } else {
      definition_ = definition;
   }
   ApplyHierarchyOrder(data.value("hierarchyOrder", nlohmann::json::array()));
   if (preserve) {
      selectedObject_ = world_->FindObjectById(suspendedObjectId_);
      selectedParticleSystem_ = world_->FindParticleSystemById(suspendedParticleId_);
   }
   referencesDirty_ = false;
   ++editRevision_;
}

void EditorSceneContext::Clear() {
   if (auto* audio = EngineContext::GetAudio()) {
      audio->StopPreviews();
   }

   selectedObject_ = nullptr;
   selectedParticleSystem_ = nullptr;
   FinishParameterEdit();
   commandStack_.Clear();
   hierarchyOrder_.clear();
   ClearDirty();
}

bool EditorSceneContext::Save() {
   FinishCameraEdits(*this);
   const std::filesystem::path filePath = GetSceneFilePath();
   try {
      if (!SaveJsonFileAtomically(filePath, SerializeToJson(), kJsonIndentSize)) {
         SetStatus("Save failed: could not write " + filePath.generic_string(), Logger::LogLevel::Error);
         return false;
      }
   } catch (const std::exception& error) {
      SetStatus("Save failed: " + std::string(error.what()), Logger::LogLevel::Error);
      return false;
   }

   // ディスクへの反映が完了してから未保存表示を解除する。
   ClearDirty();
   SetStatus("Saved scene: " + filePath.generic_string());
   return true;
}

nlohmann::json EditorSceneContext::SerializeToJson() {
   auto sceneData = world_->SerializeToJson();
   sceneData["sceneName"] = definition_.name;
   sceneData["hierarchyOrder"] = nlohmann::json::array();

   for (const Object* object : CollectEditableObjects()) {
      sceneData["hierarchyOrder"].push_back(object->GetEntityId());
   }

   return sceneData;
}

void EditorSceneContext::ApplyHierarchyOrder(const nlohmann::json& hierarchyOrderData) {
   hierarchyOrder_.clear();
   world_->GetUI().SetHierarchyOrder({});

   if (!hierarchyOrderData.is_array()) return;

   std::unordered_set<std::string> registeredIds;

   for (const Object* object : CollectEditableObjects()) {
      if (object && !object->GetEntityId().empty()) {
         registeredIds.insert(object->GetEntityId());
      }
   }

   // 削除済みIDと重複IDを除外し、壊れた保存データが現在のヒエラルキーへ混入しないようにする。
   for (const auto& objectId : hierarchyOrderData) {
      if (!objectId.is_string()) {
         continue;
      }

      const std::string id = objectId.get<std::string>();

      if (registeredIds.contains(id) &&
          std::find(hierarchyOrder_.begin(), hierarchyOrder_.end(), id) == hierarchyOrder_.end()) {
         hierarchyOrder_.push_back(id);
      }
   }
   world_->GetUI().SetHierarchyOrder(hierarchyOrder_);
}

std::filesystem::path EditorSceneContext::GetSceneFilePath() const {
   return definition_.filePath;
}

void EditorSceneContext::MarkDirty() {
   isDirty_ = true;
   referencesDirty_ = true;
}

void EditorSceneContext::RefreshReferences(bool initializeRuntime) {
   if (!referencesDirty_ && !initializeRuntime) return;

   world_->ResolveReferences(CollectEditableObjects(), initializeRuntime);
   referencesDirty_ = false;
}

void EditorSceneContext::ClearDirty() {
   isDirty_ = false;
}

std::vector<Object*> EditorSceneContext::CollectEditableObjects() {
   const auto view = static_cast<const EditorSceneContext&>(*this).CollectEditableObjects();
   std::vector<Object*> editable;
   editable.reserve(view.size());

   for (const auto* object : view) {
      editable.push_back(const_cast<Object*>(object));
   }

   return editable;
}

std::vector<const Object*> EditorSceneContext::CollectEditableObjects() const {
   std::vector<const Object*> objects;
   const auto registeredObjects = Store().GetObjects();
   objects.reserve(registeredObjects.size());

   for (const Object* object : registeredObjects) {
      if (object != nullptr) {
         objects.push_back(object);
      }
   }

   if (!hierarchyOrder_.empty()) {
      std::unordered_map<std::string, size_t> hierarchyRanks;
      hierarchyRanks.reserve(hierarchyOrder_.size());

      for (size_t index = 0; index < hierarchyOrder_.size(); ++index) {
         hierarchyRanks.try_emplace(hierarchyOrder_[index], index);
      }

      // 未登録の新規オブジェクトは生成順のまま末尾へ残し、既存順だけを安定して復元する。
      std::stable_sort(objects.begin(), objects.end(), [&hierarchyRanks](const Object* lhs, const Object* rhs) {
         const auto lhsRank = lhs ? hierarchyRanks.find(lhs->GetEntityId()) : hierarchyRanks.end();
         const auto rhsRank = rhs ? hierarchyRanks.find(rhs->GetEntityId()) : hierarchyRanks.end();
         const bool lhsOrdered = lhsRank != hierarchyRanks.end();
         const bool rhsOrdered = rhsRank != hierarchyRanks.end();

         if (lhsOrdered != rhsOrdered) {
            return lhsOrdered;
         }

         return lhsOrdered && lhsRank->second < rhsRank->second;
      });
   }

   return objects;
}

std::vector<ParticleSystem*> EditorSceneContext::CollectEditableParticleSystems() {
   const auto view = static_cast<const EditorSceneContext&>(*this).CollectEditableParticleSystems();
   std::vector<ParticleSystem*> editable;
   editable.reserve(view.size());

   for (const auto* object : view) {
      editable.push_back(const_cast<ParticleSystem*>(object));
   }

   return editable;
}

std::vector<const ParticleSystem*> EditorSceneContext::CollectEditableParticleSystems() const {
   return Store().GetParticleSystems();
}

void EditorSceneContext::SelectObject(Object* object) {
   if (selectedObject_ != object) {
      if (auto* audio = EngineContext::GetAudio()) {
         audio->StopPreviews();
      }
   }

   if (object && !IsObjectAlive(object)) {
      selectedObject_ = nullptr;
      return;
   }

   selectedObject_ = object;

   // ObjectとParticleSystemは別インスペクター経路なので、選択は常に排他的に保つ。
   if (selectedObject_) {
      selectedParticleSystem_ = nullptr;
   }
}

void EditorSceneContext::SelectParticleSystem(ParticleSystem* particleSystem) {
   if (selectedParticleSystem_ != particleSystem) {
      if (auto* audio = EngineContext::GetAudio()) {
         audio->StopPreviews();
      }
   }

   if (particleSystem && !IsParticleSystemAlive(particleSystem)) {
      selectedParticleSystem_ = nullptr;
      return;
   }

   selectedParticleSystem_ = particleSystem;

   if (selectedParticleSystem_) {
      selectedObject_ = nullptr;
   }
}

bool EditorSceneContext::ReorderObject(Object* movedObject, Object* targetObject, HierarchyDropPosition dropPosition) {
   if (!IsObjectAlive(movedObject) || (targetObject && !IsObjectAlive(targetObject)) || movedObject == targetObject) {
      return false;
   }

   const std::string beforeParentId = movedObject->GetParentEntityId();
   std::vector<std::string> beforeOrder;

   for (const auto* object : CollectEditableObjects()) {
      if (object) {
         beforeOrder.push_back(object->GetEntityId());
      }
   }

   const std::string targetParentId =
      !targetObject ? std::string{}
                    : (dropPosition == HierarchyDropPosition::Into ? targetObject->GetEntityId()
                                                                   : targetObject->GetParentEntityId());
   const std::string movedId = movedObject->GetEntityId();
   std::vector<std::string> orderedIds;

   for (const Object* object : CollectEditableObjects()) {
      if (object && !object->GetEntityId().empty() && object->GetEntityId() != movedId) {
         orderedIds.push_back(object->GetEntityId());
      }
   }

   auto insertionPoint = orderedIds.end();

   if (targetObject) {
      const auto targetIt = std::find(orderedIds.begin(), orderedIds.end(), targetObject->GetEntityId());

      if (targetIt == orderedIds.end()) {
         return false;
      }

      insertionPoint = targetIt;

      if (dropPosition != HierarchyDropPosition::Before) {
         ++insertionPoint;
      }

      if (dropPosition == HierarchyDropPosition::Into) {
         // 登録順が深さ優先とは限らないため、配列全体から最後の直下の子を探す。
         // その後ろへ置けば、ヒエラルキー描画時には常に末尾の子として表示される。
         for (auto candidateIt = targetIt + 1; candidateIt != orderedIds.end(); ++candidateIt) {
            const Object* candidate = Store().FindById(*candidateIt);

            if (candidate && candidate->GetParentEntityId() == targetObject->GetEntityId()) {
               insertionPoint = candidateIt + 1;
            }
         }
      }
   }

   orderedIds.insert(insertionPoint, movedId);
   return CommitEdit(std::make_unique<ReorderObjectCommand>(
      movedId, beforeParentId, targetParentId, std::move(beforeOrder), std::move(orderedIds)));
}

bool EditorSceneContext::CanDeleteSelectedObject() const {
   return CanDeleteObject(selectedObject_);
}

bool EditorSceneContext::CanDeleteObject(const Object* object) const {
   return object && IsObjectAlive(object);
}

bool EditorSceneContext::CanDeleteParticleSystem(const ParticleSystem* particleSystem) const {
   return particleSystem && IsParticleSystemAlive(particleSystem) && Store().Contains(particleSystem);
}

void EditorSceneContext::CreateEmptyObject() {
   CommitEdit(std::make_unique<CreateObjectCommand>(
      CreateObjectCommand::Kind::Empty, BuildPlacementTransformInFrontOfCamera()));
}

void EditorSceneContext::CreateSpriteFromTexture(const std::string& textureAssetId) {
   const auto* entry = assetRegistry_.FindAsset(textureAssetId, EditorAssetType::Texture);
   if (!entry) return;

   CommitEdit(std::make_unique<CreateObjectCommand>(
      CreateObjectCommand::Kind::Sprite, BuildScreenSpacePlacementTransform(), entry->displayName));
}

void EditorSceneContext::CreateUIText() {
   CommitEdit(
      std::make_unique<CreateObjectCommand>(CreateObjectCommand::Kind::UIText, BuildScreenSpacePlacementTransform()));
}

void EditorSceneContext::CreateSkybox() {
   // Skyboxは不透明な全画面背景なので、現在のシーンにあればそれを編集対象にする。
   const auto skyboxes = Store().GetSkyboxes();

   if (!skyboxes.empty()) {
      SelectObject(skyboxes.back());
      SetStatus("Selected existing skybox");
      return;
   }

   CommitEdit(std::make_unique<CreateObjectCommand>(CreateObjectCommand::Kind::Skybox));
}

void EditorSceneContext::CreateDirectionalLight() {
   CommitEdit(std::make_unique<CreateObjectCommand>(
      CreateObjectCommand::Kind::DirectionalLight, BuildPlacementTransformInFrontOfCamera()));
}

void EditorSceneContext::CreatePointLight() {
   CommitEdit(std::make_unique<CreateObjectCommand>(
      CreateObjectCommand::Kind::PointLight, BuildPlacementTransformInFrontOfCamera()));
}

void EditorSceneContext::CreateSpotLight() {
   CommitEdit(std::make_unique<CreateObjectCommand>(
      CreateObjectCommand::Kind::SpotLight, BuildPlacementTransformInFrontOfCamera()));
}

void EditorSceneContext::CreateAreaLight() {
   CommitEdit(std::make_unique<CreateObjectCommand>(
      CreateObjectCommand::Kind::AreaLight, BuildPlacementTransformInFrontOfCamera()));
}

namespace {
class UIScreenEditCommand final : public IEditorCommand {
public:
   /// @brief 配置・複製・削除の操作と初回ID再割当て方針を記録する。
   UIScreenEditCommand(nlohmann::json asset, bool remove, bool fresh)
      : asset_(std::move(asset)), remove_(remove), fresh_(fresh) {}

   /// @brief 初回だけ新IDを割り当て、Redoでは確定済みIDを復元する。
   bool Execute(EditorCommandTarget& target) override {
      auto result = target.ApplyUIScreen(asset_, remove_, fresh_);
      if (result.empty()) {
         return false;
      }
      asset_ = std::move(result);
      fresh_ = false;
      return true;
   }

   /// @brief 子孫を含めて画面の追加・削除を取り消し、成功した場合にtrueを返す。
   bool Undo(EditorCommandTarget& target) override { return !target.ApplyUIScreen(asset_, !remove_, false).empty(); }

   /// @brief 履歴に表示する操作名を返す。
   const char* GetName() const override { return remove_ ? "Delete UI Screen" : "Place UI Screen"; }

private:
   nlohmann::json asset_;
   bool remove_;
   bool fresh_;
};
}

bool EditorSceneContext::PlaceAsset(const std::string& assetId, Object* parent) {
   const auto* entry = assetRegistry_.FindAsset(assetId);

   if (entry && entry->type == EditorAssetType::UIScreen) {
      try {
         std::string error;
         const auto asset = UIScreenAssetSerializer::Load(assetId, error);
         if (asset.empty()) {
            SetStatus(error, Logger::LogLevel::Warning);
            return false;
         }
         return CommitEdit(std::make_unique<UIScreenEditCommand>(asset, false, true));
      } catch (const std::exception& error) {
         SetStatus(error.what(), Logger::LogLevel::Warning);
         return false;
      }
   }
   if (!entry || (entry->type != EditorAssetType::Model && entry->type != EditorAssetType::Particle)) {
      SetStatus("Placement failed: only registered models and particles can be placed", Logger::LogLevel::Warning);
      return false;
   }

   if (parent && !IsObjectAlive(parent)) {
      SetStatus("Placement failed: parent no longer exists", Logger::LogLevel::Warning);
      return false;
   }

   if (parent && entry->type == EditorAssetType::Particle) {
      SetStatus("Placement failed: particle systems have no Entity parent; drop on Hierarchy background",
         Logger::LogLevel::Warning);
      return false;
   }

   const auto kind =
      entry->type == EditorAssetType::Model ? CreateObjectCommand::Kind::Model : CreateObjectCommand::Kind::Particle;
   const Transform placement = parent ? Transform{} : BuildPlacementTransformInFrontOfCamera();
   const bool created = CommitEdit(std::make_unique<CreateObjectCommand>(
      kind, placement, entry->assetId, parent ? parent->GetEntityId() : std::string{}));

   if (!created) {
      SetStatus("Placement failed: could not load " + assetId, Logger::LogLevel::Error);
   }

   return created;
}

void EditorSceneContext::CreateUIElement(CreateObjectCommand::Kind kind) {
   std::string parent;
   if (kind != CreateObjectCommand::Kind::UICanvas) {
      if (!selectedObject_ || !world_->GetUI().IsManaged(*selectedObject_)) {
         SetStatus("Select a UI Canvas or one of its children", Logger::LogLevel::Warning);
         return;
      }
      parent = selectedObject_->GetEntityId();
   }
   CommitEdit(std::make_unique<CreateObjectCommand>(kind, Transform{}, std::string{}, parent));
}

bool EditorSceneContext::SaveSelectedUIScreen(const std::string& assetId) {
   if (!selectedObject_) {
      return false;
   }
   std::string error;
   const bool saved =
      UIScreenAssetSerializer::Save(*world_, selectedObject_->GetEntityId(), assetId, error, hierarchyOrder_);
   SetStatus(saved ? "Saved UI screen: " + assetId : error, saved ? Logger::LogLevel::Info : Logger::LogLevel::Warning);
   if (saved) {
      assetRegistry_.Scan();
   }
   return saved;
}

nlohmann::json EditorSceneContext::CommandOperations::ApplyUIScreen(
   const nlohmann::json& asset, bool remove, bool freshIds) {
   auto& store = owner_.Store();
   std::string error;
   if (remove) {
      const auto id = asset.value("rootId", "");
      auto snapshot = store.CaptureSubtree(id, error, owner_.hierarchyOrder_);
      if (snapshot.empty()) {
         owner_.SetStatus(error, Logger::LogLevel::Warning);
         return {};
      }
      snapshot["editorHierarchyOrder"] = owner_.hierarchyOrder_;
      if (!store.DeleteSubtree(id)) {
         return {};
      }

      owner_.SelectObject(nullptr);
      return snapshot;
   }
   const auto id = store.RestoreSubtree(asset, freshIds, error);
   if (id.empty()) {
      owner_.SetStatus(error, Logger::LogLevel::Warning);
      return {};
   }
   owner_.SelectObject(owner_.world_->FindObjectById(id));
   auto snapshot = store.CaptureSubtree(id, error);
   if (!freshIds && asset.contains("editorHierarchyOrder")) {
      owner_.hierarchyOrder_ = asset.at("editorHierarchyOrder").get<std::vector<std::string>>();
   } else {
      for (const auto& object : snapshot["objects"]) {
         const auto objectId = object.at("id").get<std::string>();
         if (std::find(owner_.hierarchyOrder_.begin(), owner_.hierarchyOrder_.end(), objectId) ==
             owner_.hierarchyOrder_.end()) {
            owner_.hierarchyOrder_.push_back(objectId);
         }
      }
   }
   snapshot["editorHierarchyOrder"] = owner_.hierarchyOrder_;
   return snapshot;
}

void EditorSceneContext::DuplicateSelectedObject() {
   if (selectedObject_ && selectedObject_->GetComponent<UIScreenComponent>()) {
      std::string error;
      const auto asset = Store().CaptureSubtree(selectedObject_->GetEntityId(), error, hierarchyOrder_);
      if (!asset.empty()) {
         CommitEdit(std::make_unique<UIScreenEditCommand>(asset, false, true));
      }
      return;
   }
   if (IsParticleSystemAlive(selectedParticleSystem_)) {
      // 複製もUndo可能にするため、具象型を直接コピーせず復元可能なスナップショットへ統一する。
      auto snapshot = GetParticleSnapshot(selectedParticleSystem_);

      if (!snapshot.is_object() || snapshot.empty()) {
         SetStatus("Duplicate failed: selected particle cannot be duplicated", Logger::LogLevel::Warning);
         return;
      }

      if (snapshot.contains("name") && snapshot.at("name").is_string()) {
         snapshot["name"] = BuildDuplicateName(snapshot.at("name").get<std::string>());
      }

      ApplyDuplicateOffset(snapshot);
      snapshot.erase("id");
      CommitEdit(std::make_unique<RestoreObjectSnapshotCommand>(std::move(snapshot), "Duplicate Particle System"));
      return;
   }

   if (!IsObjectAlive(selectedObject_)) return;

   // 複数Skyboxは描画順だけで勝者が変わるため、保存後に見た目が反転する構成をエディターから作らせない。
   if (dynamic_cast<Skybox*>(selectedObject_)) {
      SetStatus("Duplicate failed: a scene can contain only one skybox", Logger::LogLevel::Warning);
      return;
   }

   auto snapshot = GetObjectSnapshot(selectedObject_);

   if (!snapshot.is_object() || snapshot.empty()) {
      SetStatus("Duplicate failed: selected object cannot be duplicated", Logger::LogLevel::Warning);
      return;
   }

   ApplyDuplicateOffset(snapshot);
   snapshot.erase("id");
   CommitEdit(std::make_unique<RestoreObjectSnapshotCommand>(std::move(snapshot), "Duplicate Object"));
}

void EditorSceneContext::DeleteObject(Object* object) {
   if (!CanDeleteObject(object)) return;

   if (object->GetComponent<UIScreenComponent>()) {
      std::string error;
      auto asset = Store().CaptureSubtree(object->GetEntityId(), error, hierarchyOrder_);
      if (!asset.empty()) {
         CommitEdit(std::make_unique<UIScreenEditCommand>(asset, true, false));
      }
      return;
   }
   CommitEdit(std::make_unique<DeleteObjectCommand>(object->GetEntityId()));
}

void EditorSceneContext::DeleteParticleSystem(ParticleSystem* particleSystem) {
   if (!CanDeleteParticleSystem(particleSystem)) return;

   CommitEdit(std::make_unique<DeleteParticleSystemCommand>(GetParticleSystemIdForCommand(particleSystem)));
}

void EditorSceneContext::DeleteSelectedObject() {
   DeleteObject(selectedObject_);
}

void EditorSceneContext::DeleteSelection() {
   if (selectedParticleSystem_) {
      DeleteParticleSystem(selectedParticleSystem_);
      return;
   }

   DeleteSelectedObject();
}

void EditorSceneContext::AddComponentToSelectedObject(const std::string& typeName) {
   if (!IsObjectAlive(selectedObject_)) return;

   const std::string objectId = GetObjectIdForCommand(selectedObject_);
   CommitEdit(std::make_unique<ModifyComponentCommand>(objectId, typeName, true));
}

void EditorSceneContext::RemoveComponentFromSelectedObject(const std::string& typeName) {
   if (!IsObjectAlive(selectedObject_) || typeName.empty()) return;

   const std::string objectId = GetObjectIdForCommand(selectedObject_);
   CommitEdit(std::make_unique<ModifyComponentCommand>(objectId, typeName, false));
}

void EditorSceneContext::Undo() {
   FinishCameraEdits(*this);
   FinishParameterEdit();
   CommandOperations operations(*this);
   const bool affectsScene = commandStack_.UndoAffectsScene();
   if (commandStack_.Undo(operations) && affectsScene) {
      FinishCommand(true);
   }
}

void EditorSceneContext::Redo() {
   FinishCameraEdits(*this);
   FinishParameterEdit();
   CommandOperations operations(*this);
   const bool affectsScene = commandStack_.RedoAffectsScene();
   if (commandStack_.Redo(operations) && affectsScene) {
      FinishCommand(true);
   }
}

bool EditorSceneContext::IsObjectAlive(const Object* object) const {
   return Store().Contains(object);
}

bool EditorSceneContext::IsParticleSystemAlive(const ParticleSystem* particleSystem) const {
   if (!particleSystem) {
      return false;
   }

   const auto particleSystems = CollectEditableParticleSystems();
   return std::find(particleSystems.begin(), particleSystems.end(), particleSystem) != particleSystems.end();
}

Transform EditorSceneContext::BuildPlacementTransformInFrontOfCamera() const {
   Transform transform{};
   Camera* camera = EngineContext::GetActiveCamera();

   if (!camera) {
      return transform;
   }

   constexpr float kPlacementDistance = 8.0f;
   const Vector3 cameraPosition = ExtractCameraPositionFromView(camera);
   const Vector3 viewForward = ExtractCameraForwardFromView(camera);
   const Vector3 transformForward = NormalizeOrFallback(camera->GetForward(), viewForward);

   // Camera実装間で前方軸の符号規約が異なっても画面内へ置けるよう、両向きを投影して検証する。
   const Vector3 candidateDirections[] = {
      viewForward,
      viewForward * -1.0f,
      transformForward,
      transformForward * -1.0f,
   };

   for (const Vector3& direction : candidateDirections) {
      const Vector3 normalized = NormalizeOrFallback(direction, viewForward);
      const Vector3 candidate = cameraPosition + normalized * kPlacementDistance;

      if (IsProjectedInsideCamera(camera, candidate)) {
         transform.translation = candidate;
         return transform;
      }
   }

   transform.translation = cameraPosition + viewForward * kPlacementDistance;
   return transform;
}

std::string EditorSceneContext::GetObjectIdForCommand(const Object* object) const {
   return object ? object->GetEntityId() : std::string{};
}

std::string EditorSceneContext::GetParticleSystemIdForCommand(const ParticleSystem* particleSystem) {
   return Store().GetId(particleSystem);
}

ParticleSystem* EditorSceneContext::FindParticleForCommand(const std::string& id) const {
   return const_cast<ParticleSystem*>(Store().FindParticleById(id));
}

void EditorSceneContext::SetStatus(std::string message, Logger::LogLevel level) {
   lastStatusMessage_ = std::move(message);

   if (!lastStatusMessage_.empty()) {
      Logger::GetInstance().Log("[Editor] " + lastStatusMessage_, level, Logger::LogChannel::Editor);
   }
}

void EditorSceneContext::ApplyDuplicateOffset(nlohmann::json& snapshot) const {
   if (!snapshot.is_object()) return;

   // Object系とParticleSystem系はTransformの保存場所が異なるため、それぞれのスキーマを個別にずらす。
   if (snapshot.contains("components") && snapshot.at("components").is_array()) {
      for (auto& componentData : snapshot.at("components")) {
         if (!componentData.is_object() || componentData.value("typeName", "") != "TransformComponent") {
            continue;
         }

         auto& data = componentData["data"];

         if (!data.is_object() || !data.contains("translation") || !data.at("translation").is_array() ||
             data.at("translation").size() != 3) {
            continue;
         }

         data["translation"][0] = data["translation"][0].get<float>() + kDuplicatePositionOffset;
      }

      for (auto& componentData : snapshot.at("components")) {
         if (!componentData.is_object() || componentData.value("typeName", "") != "ObjectNameComponent") {
            continue;
         }

         auto& data = componentData["data"];

         if (data.is_object() && data.contains("name") && data.at("name").is_string()) {
            data["name"] = BuildDuplicateName(data.at("name").get<std::string>());
         }
      }
   }

   if (snapshot.value("objectType", "") == "ParticleSystem" && snapshot.contains("data") &&
       snapshot.at("data").contains("shapeModule") && snapshot.at("data").at("shapeModule").contains("position")) {
      auto& position = snapshot["data"]["shapeModule"]["position"];

      if (position.is_array() && position.size() == 3) {
         position[0] = position[0].get<float>() + kDuplicatePositionOffset;
      }
   }
}

nlohmann::json EditorSceneContext::GetObjectSnapshot(const Object* object) {
   return IsObjectAlive(object) ? Store().SerializeObjectState(object) : nlohmann::json::object();
}

nlohmann::json EditorSceneContext::GetParticleSnapshot(const ParticleSystem* particleSystem) {
   return IsParticleSystemAlive(particleSystem) ? Store().SerializeObject(Store().GetId(particleSystem))
                                                : nlohmann::json::object();
}

nlohmann::json EditorSceneContext::GetCameraSnapshot(const std::string& id) const {
   const auto* camera = !id.empty() ? world_->FindVirtualCamera(id) : nullptr;
   return camera ? camera->Serialize() : nlohmann::json::object();
}

VirtualCamera* EditorSceneContext::CreateCamera(const CameraState& state) {
   GUID guid{};
   // 波括弧とハイフンを含むGUID文字列と終端の長さ。
   constexpr size_t kGuidTextLength = std::size(L"{00000000-0000-0000-0000-000000000000}");
   wchar_t text[kGuidTextLength]{};

   if (FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid, text, static_cast<int>(std::size(text)))) {
      SetStatus("Create virtual camera failed: could not generate an ID", Logger::LogLevel::Error);
      return nullptr;
   }

   // GUIDはASCIIのみ。RedoでもこのIDを使い、初期構図とともに一操作で履歴に記録する。
   std::string id;

   for (const wchar_t* character = text; *character; ++character) {
      id.push_back(static_cast<char>(*character));
   }

   VirtualCamera camera;
   camera.Initialize(state);
   camera.SetId(id);
   camera.SetName("Virtual Camera");

   if (!CommitEdit(std::make_unique<VirtualCameraMembershipCommand>(camera.Serialize(), true))) {
      return nullptr;
   }

   return world_->FindVirtualCamera(id);
}

bool EditorSceneContext::DeleteCamera(const std::string& id) {
   auto snapshot = GetCameraSnapshot(id);

   if (snapshot.empty()) {
      SetStatus("Delete virtual camera failed: " + id, Logger::LogLevel::Error);
      return false;
   }

   return CommitEdit(std::make_unique<VirtualCameraMembershipCommand>(std::move(snapshot), false));
}

bool EditorSceneContext::CommitCameraEdit(
   const std::string& id, const nlohmann::json& before, const nlohmann::json& after) {
   if (id.empty() || !before.is_object() || !after.is_object() || before == after || !before.contains("id") ||
       !before.at("id").is_string() || !after.contains("id") || !after.at("id").is_string() ||
       before.at("id").get<std::string>() != id || after.at("id").get<std::string>() != id ||
       !world_->FindVirtualCamera(id)) {
      return false;
   }

   return CommitEdit(std::make_unique<EditVirtualCameraStateCommand>(id, before, after));
}

bool EditorSceneContext::CommitObjectEdit(
   const std::string& id, const nlohmann::json& before, const nlohmann::json& after, std::string name) {
   if (id.empty() || !before.is_object() || !after.is_object() || before == after) {
      return false;
   }

   return CommitEdit(std::make_unique<EditObjectStateCommand>(id, before, after, false, std::move(name)));
}

bool EditorSceneContext::CommitParticleEdit(
   const std::string& id, const nlohmann::json& before, const nlohmann::json& after, std::string name) {
   if (id.empty() || !before.is_object() || !after.is_object() || before == after) {
      return false;
   }

   return CommitEdit(std::make_unique<EditObjectStateCommand>(id, before, after, true, std::move(name)));
}

bool EditorSceneContext::RenameSelectedObject(const std::string& name) {
   if (name.empty()) {
      return false;
   }

   if (selectedObject_ && IsObjectAlive(selectedObject_)) {
      const auto before = GetObjectSnapshot(selectedObject_);
      selectedObject_->SetObjectName(name);
      return CommitObjectEdit(
         selectedObject_->GetEntityId(), before, GetObjectSnapshot(selectedObject_), "Rename Object");
   }

   if (selectedParticleSystem_ && IsParticleSystemAlive(selectedParticleSystem_)) {
      const auto before = GetParticleSnapshot(selectedParticleSystem_);
      selectedParticleSystem_->SetName(name);
      return CommitParticleEdit(
         before.value("id", ""), before, GetParticleSnapshot(selectedParticleSystem_), "Rename Particle System");
   }

   return false;
}

Object* EditorSceneContext::CommandOperations::ResolveObject(const std::string& id) const {
   // 履歴のIDは、この編集コンテキストが所属するワールド内だけで解決する。
   return owner_.Store().FindById(id);
}

bool EditorSceneContext::CommandOperations::Contains(const std::string& id, bool particle) const {
   if (!particle) {
      return ResolveObject(id) != nullptr;
   }

   const auto* found = owner_.FindParticleForCommand(id);
   return found && owner_.IsParticleSystemAlive(found);
}

nlohmann::json EditorSceneContext::CommandOperations::Capture(const std::string& id, bool particle) {
   if (particle) {
      auto* found = owner_.FindParticleForCommand(id);
      return found ? owner_.GetParticleSnapshot(found) : nlohmann::json{};
   }

   auto* found = ResolveObject(id);
   return found ? owner_.GetObjectSnapshot(found) : nlohmann::json{};
}

nlohmann::json EditorSceneContext::CommandOperations::Create(CreateObjectCommand::Kind kind, const Transform& pose,
   const std::string& assetId, const std::string& parentId, const nlohmann::json& snapshot) {
   if (!pose.IsFinite()) {
      return {};
   }

   using Kind = CreateObjectCommand::Kind;
   auto& store = owner_.Store();

   if (kind == Kind::Particle) {
      auto* particle =
         snapshot.is_object() ? store.RestoreParticleSystem(snapshot) : store.CreateParticleSystem(assetId, {}, &pose);

      if (!particle) {
         return {};
      }

      owner_.SelectParticleSystem(particle);
      return owner_.GetParticleSnapshot(particle);
   }

   Object* object = nullptr;

   if (snapshot.is_object()) {
      object = store.RestoreObject(snapshot);
   } else {
      switch (kind) {
         case Kind::Model:
            object = store.CreateModel(assetId, &pose);
            break;
         case Kind::Sprite:
            object = store.CreateSprite(assetId, &pose);
            break;
         case Kind::UILabel:
         case Kind::UIText:
            object = store.CreateUIText(&pose);
            break;
         case Kind::Skybox:
            object = store.CreateSkybox();
            break;
         default:
            object = store.CreateGenericObject(&pose);
            break;
      }

      if (object && kind >= Kind::UICanvas && kind <= Kind::UILabel) {
         object->AddComponent<TransformComponent>();
         auto* rect = object->AddComponent<UIRectTransformComponent>();
         auto settings = rect->DescribeSettings();
         settings.elementKey = object->GetEntityId();
         rect->Configure(settings);
         if (kind == Kind::UICanvas) {
            object->AddComponent<UICanvasComponent>();
            object->AddComponent<UIScreenComponent>();
            object->AddComponent<UIGroupComponent>();
            object->AddComponent<UIAnimationComponent>();
            object->SetObjectName("UI Screen");
         } else if (kind == Kind::UIButton) {
            object->AddComponent<UIButtonComponent>();
            object->SetObjectName("Button");
         } else if (kind == Kind::UISlider) {
            object->AddComponent<UISliderComponent>();
            object->SetObjectName("Slider");
         } else if (kind == Kind::UIToggle) {
            object->AddComponent<UIToggleComponent>();
            object->SetObjectName("Toggle");
         }
         if (kind == Kind::UIButton || kind == Kind::UISlider || kind == Kind::UIToggle) {
            object->AddComponent<UIAnimationComponent>()->ApplyButtonPreset();
         }
      }
      if (object && !parentId.empty()) {
         // 親が削除済みなら別のEntityを親にせず、生成自体を取り消す。
         if (!ResolveObject(parentId) || !object->SetParentEntityId(parentId)) {
            store.DeleteObject(store.GetId(object));
            return {};
         }
      }

      if (object && kind >= Kind::DirectionalLight) {
         auto* light = object->AddComponent<LightComponent>();

         if (!light) {
            store.DeleteObject(store.GetId(object));
            return {};
         }

         struct LightKind {
            Kind kind;
            LightComponent::Type type;
            const char* name;
         };

         constexpr LightKind kLights[] = {
            {Kind::DirectionalLight, LightComponent::Type::Directional, "Directional Light"},
            {Kind::PointLight, LightComponent::Type::Point, "Point Light"},
            {Kind::SpotLight, LightComponent::Type::Spot, "Spot Light"},
            {Kind::AreaLight, LightComponent::Type::Area, "Area Light"},
         };
         const auto entry = std::ranges::find(kLights, kind, &LightKind::kind);
         const auto& definition = entry != std::end(kLights) ? *entry : kLights[std::size(kLights) - 1];
         light->SetLightType(definition.type);
         object->SetObjectName(definition.name);
      }
   }

   if (!object) {
      return {};
   }

   owner_.SelectObject(object);
   return owner_.GetObjectSnapshot(object);
}

bool EditorSceneContext::CommandOperations::Remove(const std::string& id, bool particle, RemovedEditorEntity& removed) {
   if (!Contains(id, particle)) {
      return false;
   }

   removed = {};
   removed.snapshot = Capture(id, particle);

   if (particle) {
      auto* found = owner_.FindParticleForCommand(id);
      removed.wasPlaying = found->IsPlaying();
      owner_.SelectParticleSystem(nullptr);
      return owner_.Store().DeleteParticleSystem(id);
   }

   for (auto* child : owner_.CollectEditableObjects()) {
      if (child->GetParentEntityId() == id) {
         removed.childIds.push_back(child->GetEntityId());
      }
   }

   owner_.SelectObject(nullptr);
   return owner_.Store().DeleteObject(id);
}

bool EditorSceneContext::CommandOperations::Restore(const RemovedEditorEntity& removed, bool particle) {
   if (!removed.snapshot.is_object()) {
      return false;
   }

   if (particle) {
      auto* found = owner_.Store().RestoreParticleSystem(removed.snapshot);

      if (!found) {
         return false;
      }

      if (removed.wasPlaying) {
         found->Play();
      } else {
         found->Stop();
      }

      owner_.SelectParticleSystem(found);
      return true;
   }

   auto* object = owner_.Store().RestoreObject(removed.snapshot);

   if (!object) {
      return false;
   }

   for (const auto& childId : removed.childIds) {
      if (auto* child = ResolveObject(childId)) {
         child->SetParentEntityId(object->GetEntityId());
      }
   }

   owner_.SelectObject(object);
   return true;
}

bool EditorSceneContext::CommandOperations::ApplySnapshot(
   const std::string& id, const nlohmann::json& snapshot, bool particle) {
   if (particle) {
      auto* found = owner_.FindParticleForCommand(id);
      return found && owner_.Store().ApplyParticleSystemState(found, snapshot);
   }

   auto* found = ResolveObject(id);
   return found && owner_.Store().ApplyObjectState(found, snapshot);
}

bool EditorSceneContext::CommandOperations::SetCameraPresent(
   const nlohmann::json& snapshot, bool present, std::optional<VirtualCameraPosition>& position) {
   const auto cameraId = snapshot.find("id");

   if (cameraId == snapshot.end() || !cameraId->is_string() || cameraId->get_ref<const std::string&>().empty()) {
      owner_.SetStatus("Virtual camera snapshot has no valid ID", Logger::LogLevel::Error);
      return false;
   }

   const auto& id = cameraId->get_ref<const std::string&>();

   try {
      if (present) {
         if (!owner_.world_->RestoreVirtualCamera(snapshot, position)) {
            owner_.SetStatus("Could not restore virtual camera: " + id, Logger::LogLevel::Error);
            return false;
         }
      } else {
         const auto removed = owner_.world_->RemoveVirtualCamera(id);

         if (!removed) {
            owner_.SetStatus("Could not remove virtual camera: " + id, Logger::LogLevel::Error);
            return false;
         }

         position = removed;
      }
   } catch (const std::exception& error) {
      owner_.SetStatus("Virtual camera " + id + ": " + error.what(), Logger::LogLevel::Error);
      return false;
   }

   // カメラやその部品をキャッシュするコンポーネントが、削除前のアドレスを使わないようにする。
   owner_.referencesDirty_ = true;
   owner_.RefreshReferences();
   return true;
}

bool EditorSceneContext::CommandOperations::ContainsCamera(const std::string& id) const {
   return !id.empty() && owner_.world_->FindVirtualCamera(id) != nullptr;
}

bool EditorSceneContext::CommandOperations::ApplyCameraSnapshot(const std::string& id, const nlohmann::json& snapshot) {
   auto* camera = !id.empty() ? owner_.world_->FindVirtualCamera(id) : nullptr;

   if (!camera || !snapshot.is_object() || !snapshot.contains("id") || !snapshot.at("id").is_string() ||
       snapshot.at("id").get<std::string>() != id || !snapshot.contains("state") || !snapshot.at("state").is_object() ||
       !snapshot.contains("components") || !snapshot.at("components").is_array() ||
       !ParameterAssetStore::Validate(snapshot, snapshot)) {
      return false;
   }

   std::unordered_set<std::string> componentNames;

   for (const auto& component : snapshot.at("components")) {
      if (!component.is_object() || !component.contains("componentName") ||
          !component.at("componentName").is_string()) {
         return false;
      }

      const auto& name = component.at("componentName").get_ref<const std::string&>();

      if (name.empty() || !componentNames.insert(name).second) {
         return false;
      }
   }

   const auto before = camera->Serialize();

   try {
      // Deserializeは同名部品の実体を維持し、追加・削除された部品だけを差し替える。
      if (camera->Deserialize(snapshot)) {
         const auto& state = camera->GetState();

         if (state.transform.IsFinite() && state.fov > 0.0f && state.fov < MathConstants::kPi &&
             state.nearClip > 0.0f && state.farClip > state.nearClip) {
            // 削除・再生成されたカメラ部品を指すゲーム側の参照を、次の利用より前に更新する。
            owner_.referencesDirty_ = true;
            owner_.RefreshReferences();
            return true;
         }
      }
   } catch (const std::exception& error) {
      Logger::Warning("Camera snapshot restore failed: " + id + ": " + error.what(), Logger::LogChannel::Editor);
   }

   // 途中まで復元された設定や部品を残さず、失敗前の完全な状態へ戻して再接続する。
   try {
      if (!camera->Deserialize(before)) {
         Logger::Error("Could not recover camera after failed snapshot restore: " + id, Logger::LogChannel::Editor);
      }
   } catch (const std::exception& error) {
      Logger::Error("Camera recovery failed: " + id + ": " + error.what(), Logger::LogChannel::Editor);
   }

   owner_.referencesDirty_ = true;
   owner_.RefreshReferences();
   return false;
}

bool EditorSceneContext::CommandOperations::ApplyPose(const std::string& id, const Transform& pose, bool particle) {
   if (!pose.IsFinite()) {
      return false;
   }

   if (particle) {
      auto* found = owner_.FindParticleForCommand(id);

      // ParticleSystemの配置はObject Transformではなく放出ShapeのTransformが正本になっている。
      return found && found->ApplyEmitterPose(pose);
   }

   auto* found = ResolveObject(id);
   auto* transform = found ? found->GetComponent<TransformComponent>() : nullptr;
   return transform && transform->ApplyLocalPose(pose);
}

bool EditorSceneContext::CommandOperations::Reorder(
   const std::string& id, const std::string& parent, const std::vector<std::string>& order) {
   auto* object = ResolveObject(id);

   if (!object || (!parent.empty() && !ResolveObject(parent)) || !object->SetParentEntityId(parent)) {
      return false;
   }

   owner_.ApplyHierarchyOrder(order);
   return true;
}

nlohmann::json EditorSceneContext::CommandOperations::RestoreSnapshot(const nlohmann::json& snapshot) {
   // ParticleSystemはObject階層外で別ストアに登録されるため、種別を見て復元経路を分ける。
   if (snapshot.value("objectType", "Model") == "ParticleSystem") {
      auto* found = owner_.Store().RestoreParticleSystem(snapshot);

      if (!found) {
         return {};
      }

      owner_.SelectObject(nullptr);
      owner_.SelectParticleSystem(found);
      return owner_.GetParticleSnapshot(found);
   }

   auto* found = owner_.Store().RestoreObject(snapshot);

   if (!found) {
      return {};
   }

   owner_.SelectParticleSystem(nullptr);
   owner_.SelectObject(found);
   return owner_.GetObjectSnapshot(found);
}

bool EditorSceneContext::CommandOperations::ModifyComponent(
   const std::string& id, const std::string& typeName, bool add) {
   auto* object = ResolveObject(id);

   if (!object || typeName.empty() || object->HasComponentByTypeName(typeName) == add) {
      return false;
   }

   return add ? object->AddComponentByTypeName(typeName) != nullptr : object->RemoveComponentByTypeName(typeName);
}

void EditorSceneContext::FinishCommand(bool changed) {
   if (!changed) return;

   MarkDirty();
   ++editRevision_;
}

bool EditorSceneContext::CommandOperations::ApplyParameterAsset(const std::string& id, const nlohmann::json& data) {
   return EngineContext::GetParameterAssetStore().Update(id, data);
}

void EditorSceneContext::RecordParameterEdit(
   const std::string& id, const nlohmann::json& before, const nlohmann::json& after, bool active) {
   if (before != after) {
      if (parameterEditId_ != id) {
         FinishCameraEdits(*this);
         FinishParameterEdit();
         parameterEditId_ = id;
         parameterEditBefore_ = before;
      }

      parameterEditAfter_ = after;
   }

   if (!active && parameterEditId_ == id) {
      FinishParameterEdit();
   }
}

void EditorSceneContext::FinishParameterEdit() {
   if (parameterEditId_.empty()) return;

   if (parameterEditBefore_ != parameterEditAfter_) {
      commandStack_.RecordApplied(std::make_unique<EditParameterAssetCommand>(
         parameterEditId_, std::move(parameterEditBefore_), std::move(parameterEditAfter_)));
   }

   parameterEditId_.clear();
   parameterEditBefore_ = {};
   parameterEditAfter_ = {};
}

bool EditorSceneContext::CommitEdit(std::unique_ptr<IEditorCommand> command) {
   // 別の対象への変更を記録する前に、プレビュー中だった操作を履歴に確定する。
   FinishCameraEdits(*this);
   FinishParameterEdit();
   CommandOperations operations(*this);
   const bool changed = commandStack_.Execute(std::move(command), operations);
   FinishCommand(changed);
   return changed;
}

bool EditorSceneContext::CommitObjectTransform(Object* object, const Transform& before, const Transform& after) {
   if (!IsObjectAlive(object)) {
      return false;
   }

   return CommitEdit(std::make_unique<TransformObjectCommand>(GetObjectIdForCommand(object), before, after));
}

bool EditorSceneContext::CommitParticleTransform(
   ParticleSystem* particleSystem, const Transform& before, const Transform& after) {
   if (!IsParticleSystemAlive(particleSystem)) {
      return false;
   }

   return CommitEdit(
      std::make_unique<TransformParticleSystemCommand>(GetParticleSystemIdForCommand(particleSystem), before, after));
}

void EditorSceneContext::FinishEditingFrame() {
   if (!ImGui::IsAnyItemActive()) {
      FinishParameterEdit();
   }

   if (selectedObject_ && !IsObjectAlive(selectedObject_)) {
      SelectObject(nullptr);
   }

   if (selectedParticleSystem_ && !IsParticleSystemAlive(selectedParticleSystem_)) {
      SelectParticleSystem(nullptr);
   }
}

void EditorSceneContext::RefreshAssets() {
   assetRegistry_.Scan();
}

} // namespace GameEngine

#endif

#ifdef USE_IMGUI
namespace GameEngine {

ParticleSystem* EditorSceneContext::GetSelectedParticleSystem() {
   return IsParticleSystemAlive(selectedParticleSystem_) ? selectedParticleSystem_ : nullptr;
}

const ParticleSystem* EditorSceneContext::GetSelectedParticleSystem() const {
   return IsParticleSystemAlive(selectedParticleSystem_) ? selectedParticleSystem_ : nullptr;
}

} // namespace GameEngine
#endif
