#include "GameEngine/pch.h"
#include "GameEngine/Utility/NamedValue.h"
#include "GameEngine/Scene/SceneWorld.h"
#include "GameEngine/Editor/ParameterAssetEditor.h"
#include <cstdint>
#include "GameEngine/Object/Component/Effects/ParticleEmitterComponent.h"
#include "GameEngine/Object/Component/Base/ComponentRegistry.h"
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

namespace {
using EmitterSpace = GameEngine::ParticleEmitterComponent::AttachmentConfig::Space;
constexpr GameEngine::NamedValue<EmitterSpace> kEmitterSpaces[] = {
   {"World", EmitterSpace::World}, {"Local", EmitterSpace::Local}};
const bool kRegistered = GameEngine::ComponentRegistry::GetInstance().RegisterFactory(
   GameEngine::ParticleEmitterComponent::kTypeName,
   [](GameEngine::Object& o) -> GameEngine::IObjectComponent* {
      return o.AddComponent<GameEngine::ParticleEmitterComponent>();
   },
   GameEngine::ParticleEmitterComponent::kDisplayName, GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
}

namespace GameEngine {

const char* ParticleEmitterComponent::GetTypeName() const {
   return kTypeName;
}

// ============================================================
// ライフサイクル
// ============================================================

void ParticleEmitterComponent::OnAttach() {
   for (auto& slot : slots_) {
      if (slot.particleSystem == nullptr && !slot.jsonPath.empty() && !LoadSlot(slot)) {
         Logger::Fail("[ParticleEmitterComponent] Cannot attach emitter: " + slot.jsonPath);
      }
   }
}

void ParticleEmitterComponent::OnDetach() {
   for (auto& slot : slots_) {
      if (slot.particleSystem) {
         slot.particleSystem->Stop();
         slot.particleSystem.reset();
      }
   }
}

void ParticleEmitterComponent::OnEnable() {
   for (auto& slot : slots_) {
      if (slot.particleSystem && slot.autoPlay) {
         slot.particleSystem->Play();
      }
   }
}

void ParticleEmitterComponent::OnDisable() {
   for (auto& slot : slots_) {
      if (slot.particleSystem) {
         slot.particleSystem->Pause();
      }
   }
}

void ParticleEmitterComponent::Update(float) {
   if (slots_.empty()) return;

   // Distance Culling 判定（共通）
   bool culled = false;

   if (maxCullDistance > 0.0f) {
      auto* camera = EngineContext::GetActiveCamera();

      if (camera) {
         // スロット 0 の行列でカリング判定
         const Matrix4x4 emitterMat = ComputeEmitterMatrix(slots_[0].attachConfig);
         const Vector3 emitterPos(emitterMat.m[3][0], emitterMat.m[3][1], emitterMat.m[3][2]);
         const Vector3 cameraPos = camera->GetTransform().translation;
         const Vector3 diff = emitterPos - cameraPos;
         const float distSq = diff.x * diff.x + diff.y * diff.y + diff.z * diff.z;
         culled = (distSq > maxCullDistance * maxCullDistance);
      }
   }

   bool anyFinished = false;

   // 削除予定インデックスを収集して後でまとめて削除
   std::vector<std::int32_t> slotsToRemove;

   for (std::int32_t i = 0; i < static_cast<std::int32_t>(slots_.size()); ++i) {
      EmitterSlot& slot = slots_[i];

      if (!slot.particleSystem) {
         continue;
      }

      if (culled) {
         continue;
      }

      {
         if (auto* modelComponent = GetOwner().GetComponent<MeshComponent>()) {
            slot.particleSystem->BindEmissionMesh(modelComponent->GetModelAsset(), modelComponent->GetSkinCluster());
         } else {
            slot.particleSystem->BindEmissionMesh(nullptr, nullptr);
         }
      }

      // ShapeModule Transform を毎フレーム更新
      ApplyEmitterToShapeModule(slot.particleSystem.get(), ComputeEmitterMatrix(slot.attachConfig));
      SyncSimulationSpace(slot.particleSystem.get(), slot.attachConfig.simulationSpace);

      // 終了検出
      if (slot.particleSystem->IsFinished()) {
         // スロット個別コールバック
         if (slot.onFinished) {
            slot.onFinished(i);
         }

         if (slot.playOnceAndDestroy) {
            slotsToRemove.push_back(i);
            continue;
         }

         anyFinished = true;
      }
   }

   // 後ろから削除する（インデックスずれを防ぐ）
   for (std::int32_t i = static_cast<std::int32_t>(slotsToRemove.size()) - 1; i >= 0; --i) {
      RemoveSlot(slotsToRemove[i]);
   }

   // 全スロット終了コールバック
   if (anyFinished && IsFinished()) {
      if (onFinished) {
         onFinished();
      }
   }

   DrawDebugAttachments();
}

void ParticleEmitterComponent::ApplyEmitterToShapeModule(ParticleSystem* ps, const Matrix4x4& emitterMatrix) {
   if (!ps) return;

   Transform shapeTransform;

   shapeTransform.translation = Vector3(emitterMatrix.m[3][0], emitterMatrix.m[3][1], emitterMatrix.m[3][2]);

   shapeTransform.scale = Vector3(Vector3(emitterMatrix.m[0][0], emitterMatrix.m[0][1], emitterMatrix.m[0][2]).Length(),
      Vector3(emitterMatrix.m[1][0], emitterMatrix.m[1][1], emitterMatrix.m[1][2]).Length(),
      Vector3(emitterMatrix.m[2][0], emitterMatrix.m[2][1], emitterMatrix.m[2][2]).Length());

   Matrix4x4 rotationMatrix = emitterMatrix;
   const float sx = shapeTransform.scale.x;
   const float sy = shapeTransform.scale.y;
   const float sz = shapeTransform.scale.z;

   if (sx > 0.000001f) {
      rotationMatrix.m[0][0] /= sx;
      rotationMatrix.m[0][1] /= sx;
      rotationMatrix.m[0][2] /= sx;
   }

   if (sy > 0.000001f) {
      rotationMatrix.m[1][0] /= sy;
      rotationMatrix.m[1][1] /= sy;
      rotationMatrix.m[1][2] /= sy;
   }

   if (sz > 0.000001f) {
      rotationMatrix.m[2][0] /= sz;
      rotationMatrix.m[2][1] /= sz;
      rotationMatrix.m[2][2] /= sz;
   }

   rotationMatrix.m[3][0] = 0.0f;
   rotationMatrix.m[3][1] = 0.0f;
   rotationMatrix.m[3][2] = 0.0f;
   rotationMatrix.m[3][3] = 1.0f;

   // MakeAffineMatrix は行に軸を格納する row-major 形式だが、
   // MatrixToQuaternion は列に軸がある column-major 形式を期待するため転置する
   std::swap(rotationMatrix.m[0][1], rotationMatrix.m[1][0]);
   std::swap(rotationMatrix.m[0][2], rotationMatrix.m[2][0]);
   std::swap(rotationMatrix.m[1][2], rotationMatrix.m[2][1]);
   shapeTransform.SetRotationQuaternion(MatrixToQuaternion(rotationMatrix));

   ps->ApplyEmitterPose(shapeTransform);
}

// ============================================================
// スロット管理
// ============================================================

std::int32_t ParticleEmitterComponent::AddSlot(const std::string& jsonPath, const AttachmentConfig& config) {
   EmitterSlot slot;
   slot.jsonPath = jsonPath;
   slot.attachConfig = ValidateConfiguration(SlotConfiguration{jsonPath, config}).attachConfig;
   // アタッチ済みならロードを完了してからスロットを登録する。
   if (HasOwner() && !LoadSlot(slot)) {
      Logger::Fail("[ParticleEmitterComponent] Cannot add emitter: " + jsonPath);
   }

   const auto slotIndex = static_cast<std::int32_t>(slots_.size());
   slots_.push_back(std::move(slot));
   return slotIndex;
}

void ParticleEmitterComponent::RemoveSlot(std::int32_t slotIndex) {
   if (slotIndex < 0 || slotIndex >= static_cast<std::int32_t>(slots_.size())) return;

   if (slots_[slotIndex].particleSystem) {
      slots_[slotIndex].particleSystem->Stop();
      slots_[slotIndex].particleSystem.reset();
   }

   slots_.erase(slots_.begin() + slotIndex);
}

void ParticleEmitterComponent::ClearSlots() {
   for (auto& slot : slots_) {
      if (slot.particleSystem) {
         slot.particleSystem->Stop();
         slot.particleSystem.reset();
      }
   }

   slots_.clear();
}

void ParticleEmitterComponent::UnregisterParticleSystemsForRender() {
   for (auto& slot : slots_) {
      if (slot.particleSystem) {
         slot.particleSystem->SetWorld(nullptr);
      }
   }
}

ParticleEmitterComponent::ParticleEmitterComponent() = default;

ParticleEmitterComponent::~ParticleEmitterComponent() {
   ClearSlots();
}

const ParticleEmitterComponent::SlotConfiguration* ParticleEmitterComponent::DescribeSlot(std::int32_t index) const {
   return GetSlot(index);
}

bool ParticleEmitterComponent::ConfigureSlot(std::int32_t index, const SlotConfiguration& configuration) {
   auto* slot = GetSlot(index);

   if (!slot) {
      return false;
   }

   static_cast<SlotConfiguration&>(*slot) = ValidateConfiguration(configuration);
   return !HasOwner() || LoadSlot(*slot);
}

void ParticleEmitterComponent::EnableEmission(std::int32_t index, bool enabled) {
   auto* slot = GetSlot(index);

   if (slot && slot->particleSystem) {
      auto emission = slot->particleSystem->DescribeEmissionModule();
      emission.SetEnabled(enabled);
      slot->particleSystem->ConfigureModule(emission);
   }
}

void ParticleEmitterComponent::SetSlotTexture(std::int32_t index, Texture* texture) {
   auto* slot = GetSlot(index);

   if (slot && slot->particleSystem) {
      slot->particleSystem->SetTexture(texture);
   }
}

bool ParticleEmitterComponent::HasLivingParticles(std::int32_t index) const {
   const auto* slot = GetSlot(index);
   return slot && slot->particleSystem && slot->particleSystem->GetActiveParticleCount() > 0;
}

ParticleEmitterComponent::EmitterSlot* ParticleEmitterComponent::GetSlot(std::int32_t slotIndex) {
   if (slotIndex < 0 || slotIndex >= static_cast<std::int32_t>(slots_.size())) {
      return nullptr;
   }

   return &slots_[slotIndex];
}

const ParticleEmitterComponent::EmitterSlot* ParticleEmitterComponent::GetSlot(std::int32_t slotIndex) const {
   if (slotIndex < 0 || slotIndex >= static_cast<std::int32_t>(slots_.size())) {
      return nullptr;
   }

   return &slots_[slotIndex];
}

// ============================================================
// 一括再生制御
// ============================================================

void ParticleEmitterComponent::Play() {
   for (std::int32_t i = 0; i < static_cast<std::int32_t>(slots_.size()); ++i) {
      Play(i);
   }
}

void ParticleEmitterComponent::Stop() {
   for (std::int32_t i = 0; i < static_cast<std::int32_t>(slots_.size()); ++i) {
      Stop(i);
   }
}

void ParticleEmitterComponent::Pause() {
   for (std::int32_t i = 0; i < static_cast<std::int32_t>(slots_.size()); ++i) {
      Pause(i);
   }
}

void ParticleEmitterComponent::Resume() {
   for (std::int32_t i = 0; i < static_cast<std::int32_t>(slots_.size()); ++i) {
      Resume(i);
   }
}

void ParticleEmitterComponent::Restart() {
   for (std::int32_t i = 0; i < static_cast<std::int32_t>(slots_.size()); ++i) {
      Restart(i);
   }
}

bool ParticleEmitterComponent::IsPlaying() const {
   for (const auto& slot : slots_) {
      if (slot.particleSystem && slot.particleSystem->IsPlaying()) {
         return true;
      }
   }

   return false;
}

bool ParticleEmitterComponent::IsFinished() const {
   if (slots_.empty()) {
      return false;
   }

   for (const auto& slot : slots_) {
      if (!slot.particleSystem) {
         continue;
      }

      if (!slot.particleSystem->IsFinished()) {
         return false;
      }
   }

   return true;
}

// ── 個別スロット再生制御 ──────────────────────────────────

void ParticleEmitterComponent::Play(std::int32_t idx) {
   auto* slot = GetSlot(idx);

   if (!slot || !slot->particleSystem) return;

   {
      auto configuration = slot->particleSystem->DescribeMainModule();
      configuration.SetLooping(slot->loop);
      slot->particleSystem->ConfigureModule(configuration);
   }
   SyncSimulationSpace(slot->particleSystem.get(), slot->attachConfig.simulationSpace);
   slot->particleSystem->Play();
}

void ParticleEmitterComponent::Stop(std::int32_t idx) {
   auto* slot = GetSlot(idx);

   if (slot && slot->particleSystem) {
      slot->particleSystem->Stop();
   }
}

void ParticleEmitterComponent::Pause(std::int32_t idx) {
   auto* slot = GetSlot(idx);

   if (slot && slot->particleSystem) {
      slot->particleSystem->Pause();
   }
}

void ParticleEmitterComponent::Resume(std::int32_t idx) {
   auto* slot = GetSlot(idx);

   if (slot && slot->particleSystem) {
      slot->particleSystem->Resume();
   }
}

void ParticleEmitterComponent::Restart(std::int32_t idx) {
   Stop(idx);
   Play(idx);
}

bool ParticleEmitterComponent::IsPlaying(std::int32_t idx) const {
   const auto* slot = GetSlot(idx);
   return slot && slot->particleSystem && slot->particleSystem->IsPlaying();
}

bool ParticleEmitterComponent::IsFinished(std::int32_t idx) const {
   const auto* slot = GetSlot(idx);
   return slot && slot->particleSystem && slot->particleSystem->IsFinished();
}

void ParticleEmitterComponent::SetSlotWorldTransform(
   std::int32_t idx, const Vector3& position, const Quaternion& rotation, const Vector3& scale) {
   auto* slot = GetSlot(idx);

   if (!slot) return;

   // オーナーやボーンから切り離し、指定されたワールド変換をそのまま使う。
   auto& config = slot->attachConfig;
   config.followPosition = false;
   config.followRotation = false;
   config.followScale = false;
   config.boneName.clear();
   config.positionOffset = position;
   config.rotationOffset = rotation.Normalize().ToEuler();
   config.scaleOffset = scale;
   config.simulationSpace = AttachmentConfig::Space::World;

   // Update の実行順に依存せず、このフレームの Play より先に反映する。
   if (slot->particleSystem) {
      SyncSimulationSpace(slot->particleSystem.get(), config.simulationSpace);
      ApplyEmitterToShapeModule(slot->particleSystem.get(), ComputeEmitterMatrix(config));
   }
}

void ParticleEmitterComponent::ApplySlotEmitterPose(std::int32_t slotIndex, const Transform& pose) {
   if (auto* slot = GetSlot(slotIndex); slot && slot->particleSystem) {
      slot->particleSystem->ApplyEmitterPose(pose);
   }
}

// ============================================================
// エミッター行列の計算
// ============================================================

bool ParticleEmitterComponent::TryComputeJointWorldMatrix(
   const std::string& jointName, Matrix4x4& jointWorldMatrix) const {
   if (jointName.empty()) {
      return false;
   }

   const auto* meshComponent = GetOwner().GetComponent<MeshComponent>();
   const ModelAsset* modelAsset = meshComponent ? meshComponent->GetModelAsset() : nullptr;
   const Skeleton* skeleton = modelAsset ? modelAsset->GetBindSkeleton() : nullptr;

   if (!skeleton) {
      return false;
   }

   const auto jointIt = skeleton->GetJointMap().find(jointName);

   if (jointIt == skeleton->GetJointMap().end()) {
      return false;
   }

   const int32_t jointIndex = jointIt->second;

   if (jointIndex < 0 || static_cast<size_t>(jointIndex) >= skeleton->GetJoints().size()) {
      return false;
   }

   Matrix4x4 jointSkeletonMatrix = skeleton->GetJoints()[static_cast<size_t>(jointIndex)].skeletonSpaceMatrix;

   if (const SkinCluster* skinCluster = meshComponent->GetSkinCluster()) {
      skinCluster->TryResolveJointMatrix(jointIndex, jointSkeletonMatrix);
   }

   if (const auto* transformComponent = GetOwner().GetComponent<TransformComponent>()) {
      Matrix4x4 modelWorld = MakeAffineMatrix(transformComponent->GetLocalPose());
      modelWorld = transformComponent->ComposeWorldMatrix(modelWorld);
      jointWorldMatrix = jointSkeletonMatrix * modelWorld;
   } else {
      jointWorldMatrix = jointSkeletonMatrix;
   }

   return true;
}

Matrix4x4 ParticleEmitterComponent::ComputeEmitterMatrix(const AttachmentConfig& cfg) const {
   Matrix4x4 base = MakeIdentity4x4();

   // ボーン追従
   if (!cfg.boneName.empty()) {
      TryComputeJointWorldMatrix(cfg.boneName, base);
   } else {
      auto* tc = GetOwner().GetComponent<TransformComponent>();

      if (tc) {
         base = MakeAffineMatrix(tc->GetLocalPose());
         base = tc->ComposeWorldMatrix(base);
      }
   }

   // followScale / followRotation / followPosition の選択適用
   if (!cfg.followScale) {
      const float sx = Vector3(base.m[0][0], base.m[0][1], base.m[0][2]).Length();
      const float sy = Vector3(base.m[1][0], base.m[1][1], base.m[1][2]).Length();
      const float sz = Vector3(base.m[2][0], base.m[2][1], base.m[2][2]).Length();

      if (sx > 0.0001f) {
         base.m[0][0] /= sx;
         base.m[0][1] /= sx;
         base.m[0][2] /= sx;
      }

      if (sy > 0.0001f) {
         base.m[1][0] /= sy;
         base.m[1][1] /= sy;
         base.m[1][2] /= sy;
      }

      if (sz > 0.0001f) {
         base.m[2][0] /= sz;
         base.m[2][1] /= sz;
         base.m[2][2] /= sz;
      }
   }

   if (!cfg.followRotation) {
      const float sx = Vector3(base.m[0][0], base.m[0][1], base.m[0][2]).Length();
      const float sy = Vector3(base.m[1][0], base.m[1][1], base.m[1][2]).Length();
      const float sz = Vector3(base.m[2][0], base.m[2][1], base.m[2][2]).Length();

      // スケールを維持したまま回転成分をクリア（単位軸に向きを戻す）
      base.m[0][0] = sx;
      base.m[0][1] = 0.0f;
      base.m[0][2] = 0.0f;
      base.m[1][0] = 0.0f;
      base.m[1][1] = sy;
      base.m[1][2] = 0.0f;
      base.m[2][0] = 0.0f;
      base.m[2][1] = 0.0f;
      base.m[2][2] = sz;
   }

   if (!cfg.followPosition) {
      base.m[3][0] = 0.0f;
      base.m[3][1] = 0.0f;
      base.m[3][2] = 0.0f;
   }

   // オフセット適用
   const bool hasOffset =
      (cfg.positionOffset.x != 0.0f || cfg.positionOffset.y != 0.0f || cfg.positionOffset.z != 0.0f) ||
      (cfg.rotationOffset.x != 0.0f || cfg.rotationOffset.y != 0.0f || cfg.rotationOffset.z != 0.0f) ||
      (cfg.scaleOffset.x != 1.0f || cfg.scaleOffset.y != 1.0f || cfg.scaleOffset.z != 1.0f);

   if (hasOffset) {
      Transform offsetTransform;
      offsetTransform.scale = cfg.scaleOffset;
      offsetTransform.SetRotationQuaternion(Vector3ToQuaternion(cfg.rotationOffset));
      offsetTransform.translation = cfg.positionOffset;
      base = MakeAffineMatrix(offsetTransform) * base;
   }

   return base;
}

void ParticleEmitterComponent::DrawDebugAttachments() const {
   if (!debugDrawAttachments) return;

   constexpr float kJointRadius = 0.06f;
   constexpr float kEmitterRadius = 0.035f;
   constexpr float kAxisLength = 0.25f;
   const Vector4 slotColors[] = {
      Vector4(1.0f, 0.2f, 1.0f, 1.0f),
      Vector4(1.0f, 0.65f, 0.1f, 1.0f),
      Vector4(0.2f, 1.0f, 0.45f, 1.0f),
      Vector4(0.2f, 0.65f, 1.0f, 1.0f),
   };

   for (size_t slotIndex = 0; slotIndex < slots_.size(); ++slotIndex) {
      const AttachmentConfig& config = slots_[slotIndex].attachConfig;

      if (config.boneName.empty()) {
         continue;
      }

      Matrix4x4 jointWorldMatrix;

      if (!TryComputeJointWorldMatrix(config.boneName, jointWorldMatrix)) {
         continue;
      }

      const Vector3 jointPosition(jointWorldMatrix.m[3][0], jointWorldMatrix.m[3][1], jointWorldMatrix.m[3][2]);
      const Matrix4x4 emitterMatrix = ComputeEmitterMatrix(config);
      const Vector3 emitterPosition(emitterMatrix.m[3][0], emitterMatrix.m[3][1], emitterMatrix.m[3][2]);
      const Vector4& slotColor = slotColors[slotIndex % 4];

      EngineContext::DrawSphere(jointPosition, kJointRadius, slotColor, false);
      EngineContext::DrawSphere(emitterPosition, kEmitterRadius, slotColor, false);
      EngineContext::DrawLine(jointPosition, emitterPosition, slotColor, false);

      // RGB軸でジョイントの向きも示し、位置オフセットの調整方向を判断しやすくする。
      const Vector3 xAxis =
         Vector3(jointWorldMatrix.m[0][0], jointWorldMatrix.m[0][1], jointWorldMatrix.m[0][2]).Normalize();
      const Vector3 yAxis =
         Vector3(jointWorldMatrix.m[1][0], jointWorldMatrix.m[1][1], jointWorldMatrix.m[1][2]).Normalize();
      const Vector3 zAxis =
         Vector3(jointWorldMatrix.m[2][0], jointWorldMatrix.m[2][1], jointWorldMatrix.m[2][2]).Normalize();
      EngineContext::DrawLine(
         jointPosition, jointPosition + xAxis * kAxisLength, Vector4(1.0f, 0.15f, 0.15f, 1.0f), false);
      EngineContext::DrawLine(
         jointPosition, jointPosition + yAxis * kAxisLength, Vector4(0.15f, 1.0f, 0.15f, 1.0f), false);
      EngineContext::DrawLine(
         jointPosition, jointPosition + zAxis * kAxisLength, Vector4(0.15f, 0.4f, 1.0f, 1.0f), false);
   }
}

// ============================================================
// 内部ヘルパー
// ============================================================

ParticleEmitterComponent::SlotConfiguration ParticleEmitterComponent::ValidateConfiguration(
   SlotConfiguration configuration) {
   const auto isFinite = [](const Vector3& value) {
      return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
   };
   const auto& attachment = configuration.attachConfig;

   if (!isFinite(attachment.positionOffset) || !isFinite(attachment.rotationOffset) ||
       !isFinite(attachment.scaleOffset)) {
      Logger::Fail("[ParticleEmitterComponent] Attachment offsets must be finite");
   }

   return configuration;
}

bool ParticleEmitterComponent::LoadSlot(EmitterSlot& slot) {
   static_cast<SlotConfiguration&>(slot) = ValidateConfiguration(slot);
   std::unique_ptr<ParticleSystem> ps = std::move(slot.particleSystem);

   if (!ps) {
      auto* world = HasOwner() ? GetOwner().GetWorld() : nullptr;
      auto* device = world ? &world->GetGraphicsDevice() : EngineContext::GetGraphicsDevice();
      auto* assets = world ? &world->GetAssets() : EngineContext::GetAssets();

      if (!device || !assets) {
         Logger::Error("Cannot load particle slot without graphics and asset services: " + slot.jsonPath);
         return false;
      }

      ps = std::make_unique<ParticleSystem>(*device, *assets);
   } else {
      ps->Stop();
   }

   ps->SetWorld(HasOwner() ? GetOwner().GetWorld() : nullptr);
   ps->Create();

   if (!slot.jsonPath.empty()) {
      if (!ps->LoadFromJson(slot.jsonPath)) {
         Logger::Error("[ParticleEmitterComponent] Failed to load: " + slot.jsonPath);
         ps->Stop();
         slot.particleSystem = std::move(ps);
         return false;
      }
   }

   {
      auto configuration = ps->DescribeMainModule();
      configuration.SetLooping(slot.loop);
      ps->ConfigureModule(configuration);
   }

   SyncSimulationSpace(ps.get(), slot.attachConfig.simulationSpace);
   ApplyEmitterToShapeModule(ps.get(), ComputeEmitterMatrix(slot.attachConfig));

   if (slot.autoPlay) {
      ps->Play();
   } else {
      ps->Stop();
   }

   slot.particleSystem = std::move(ps);
   return true;
}

void ParticleEmitterComponent::SyncSimulationSpace(ParticleSystem* ps, AttachmentConfig::Space space) {
   if (!ps) return;

   auto configuration = ps->DescribeMainModule();
   const auto simulationSpace =
      space == AttachmentConfig::Space::Local ? MainModule::SimulationSpace::Local : MainModule::SimulationSpace::World;

   if (configuration.GetSimulationSpace() == simulationSpace) return;

   configuration.SetSimulationSpace(simulationSpace);
   ps->ConfigureModule(configuration);
}

// ============================================================
// シリアライズ
// ============================================================

static nlohmann::json SerializeAttachmentConfig(const ParticleEmitterComponent::AttachmentConfig& cfg) {
   using Space = ParticleEmitterComponent::AttachmentConfig::Space;
   return nlohmann::json{
      {"followPosition", cfg.followPosition},
      {"followRotation", cfg.followRotation},
      {"followScale", cfg.followScale},
      {"positionOffset", {cfg.positionOffset.x, cfg.positionOffset.y, cfg.positionOffset.z}},
      {"rotationOffset", {cfg.rotationOffset.x, cfg.rotationOffset.y, cfg.rotationOffset.z}},
      {"scaleOffset", {cfg.scaleOffset.x, cfg.scaleOffset.y, cfg.scaleOffset.z}},
      {"simulationSpace", NameForValue(cfg.simulationSpace, kEmitterSpaces, "World")},
      {"boneName", cfg.boneName},
   };
}

static void DeserializeAttachmentConfig(const nlohmann::json& j, ParticleEmitterComponent::AttachmentConfig& cfg) {
   using Space = ParticleEmitterComponent::AttachmentConfig::Space;

   auto readVec3 = [&](const char* key, Vector3& out) {
      if (j.contains(key) && j.at(key).is_array() && j.at(key).size() == 3) {
         out.x = j.at(key)[0].get<float>();
         out.y = j.at(key)[1].get<float>();
         out.z = j.at(key)[2].get<float>();
      }
   };

   if (j.contains("followPosition") && j.at("followPosition").is_boolean()) {
      cfg.followPosition = j.at("followPosition").get<bool>();
   }

   if (j.contains("followRotation") && j.at("followRotation").is_boolean()) {
      cfg.followRotation = j.at("followRotation").get<bool>();
   }

   if (j.contains("followScale") && j.at("followScale").is_boolean()) {
      cfg.followScale = j.at("followScale").get<bool>();
   }

   readVec3("positionOffset", cfg.positionOffset);
   readVec3("rotationOffset", cfg.rotationOffset);
   readVec3("scaleOffset", cfg.scaleOffset);

   if (j.contains("simulationSpace") && j.at("simulationSpace").is_string()) {
      cfg.simulationSpace =
         FindNamedValue(j.at("simulationSpace").get<std::string>(), kEmitterSpaces).value_or(Space::World);
   }

   if (j.contains("boneName") && j.at("boneName").is_string()) {
      cfg.boneName = j.at("boneName").get<std::string>();
   }
}

nlohmann::json ParticleEmitterComponent::Serialize() const {
   nlohmann::json j;
   j["maxCullDistance"] = maxCullDistance;
   j["debugDrawAttachments"] = debugDrawAttachments;

   nlohmann::json slotsJson = nlohmann::json::array();

   for (const auto& slot : slots_) {
      nlohmann::json s;
      s["jsonPath"] = slot.jsonPath;
      s["autoPlay"] = slot.autoPlay;
      s["loop"] = slot.loop;
      s["playOnceAndDestroy"] = slot.playOnceAndDestroy;
      s["attachConfig"] = SerializeAttachmentConfig(slot.attachConfig);
      slotsJson.push_back(std::move(s));
   }

   j["slots"] = std::move(slotsJson);

   return j;
}

nlohmann::json ParticleEmitterComponent::GetSharedParameters() const {
   return ExtractSharedParameters({});
}

void ParticleEmitterComponent::Deserialize(const nlohmann::json& data) {
   ReadParameters(data, true);
}

void ParticleEmitterComponent::ApplySharedParameters(const nlohmann::json& data) {
   ReadParameters(data, false);
}

void ParticleEmitterComponent::ReadParameters(const nlohmann::json& data, [[maybe_unused]] bool initializeRuntime) {
   if (data.contains("maxCullDistance") && data.at("maxCullDistance").is_number()) {
      maxCullDistance = data.at("maxCullDistance").get<float>();
   }

   if (data.contains("debugDrawAttachments") && data.at("debugDrawAttachments").is_boolean()) {
      debugDrawAttachments = data.at("debugDrawAttachments").get<bool>();
   }

   if (initializeRuntime) {
      ClearSlots();
   }
   size_t slotIndex = 0;

   if (data.contains("slots") && data.at("slots").is_array()) {
      for (const auto& s : data.at("slots")) {
         EmitterSlot slot;

         if (s.contains("jsonPath") && s.at("jsonPath").is_string()) {
            slot.jsonPath = s.at("jsonPath").get<std::string>();
         }

         if (s.contains("autoPlay") && s.at("autoPlay").is_boolean()) {
            slot.autoPlay = s.at("autoPlay").get<bool>();
         }

         if (s.contains("loop") && s.at("loop").is_boolean()) {
            slot.loop = s.at("loop").get<bool>();
         }

         if (s.contains("playOnceAndDestroy") && s.at("playOnceAndDestroy").is_boolean()) {
            slot.playOnceAndDestroy = s.at("playOnceAndDestroy").get<bool>();
         }

         if (s.contains("attachConfig") && s.at("attachConfig").is_object()) {
            DeserializeAttachmentConfig(s.at("attachConfig"), slot.attachConfig);
         }

         bool reload = true;
         if (slotIndex < slots_.size()) {
            auto& existing = slots_[slotIndex];
            reload = existing.jsonPath != slot.jsonPath || !existing.particleSystem;
            static_cast<SlotConfiguration&>(existing) = ValidateConfiguration(slot);
         } else {
            slots_.push_back(std::move(slot));
         }
         auto& destination = slots_[slotIndex++];
         if (HasOwner()) {
            if (reload) {
               if (!LoadSlot(destination)) {
                  throw std::runtime_error("Could not restore emitter asset: " + destination.jsonPath);
               }
            } else {
               auto main = destination.particleSystem->DescribeMainModule();
               main.SetLooping(destination.loop);
               destination.particleSystem->ConfigureModule(main);
               SyncSimulationSpace(destination.particleSystem.get(), destination.attachConfig.simulationSpace);
               ApplyEmitterToShapeModule(
                  destination.particleSystem.get(), ComputeEmitterMatrix(destination.attachConfig));
            }
         }
      }
      while (slots_.size() > slotIndex) {
         RemoveSlot(static_cast<std::int32_t>(slots_.size() - 1));
      }
   }
}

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
            const std::string previousPath = slot.jsonPath;
            auto previousSystem = std::move(slot.particleSystem);
            slot.jsonPath = nextPath;

            // 読込失敗時は旧参照と実体を両方維持し、見た目だけ変更済みの状態を残さない。
            if (nextPath.empty()) {
               if (previousSystem) {
                  previousSystem->Stop();
               }
            } else if (!LoadSlot(slot)) {
               slot.jsonPath = previousPath;
               slot.particleSystem = std::move(previousSystem);
            }
         }

         if (ImGui::Button(tr("再読み込み", "Reload"))) {
            if (slot.particleSystem && !slot.jsonPath.empty()) {
               slot.particleSystem->LoadFromJson(slot.jsonPath);
               {
                  auto configuration = slot.particleSystem->DescribeMainModule();
                  configuration.SetLooping(slot.loop);
                  slot.particleSystem->ConfigureModule(configuration);
               }
               SyncSimulationSpace(slot.particleSystem.get(), slot.attachConfig.simulationSpace);
            }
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

         ImGui::Checkbox(tr("自動再生", "Auto Play"), &slot.autoPlay);
         ImGui::SameLine();
         ImGui::Checkbox(tr("ループ", "Loop"), &slot.loop);
         ImGui::SameLine();
         ImGui::Checkbox(tr("1回再生して破棄", "Once & Destroy"), &slot.playOnceAndDestroy);

         // 追従設定
         ImGui::SeparatorText(tr("追従設定", "Attachment"));
         ImGui::Checkbox(tr("位置", "Pos"), &slot.attachConfig.followPosition);
         ImGui::SameLine();
         ImGui::Checkbox(tr("回転", "Rot"), &slot.attachConfig.followRotation);
         ImGui::SameLine();
         ImGui::Checkbox(tr("スケール", "Scale"), &slot.attachConfig.followScale);
         ImGui::DragFloat3(tr("位置オフセット", "Pos Offset"), &slot.attachConfig.positionOffset.x, 0.05f);
         Vector3 rotationOffsetDegrees = ImGuiHelper::RadiansToDegrees(slot.attachConfig.rotationOffset);

         if (ImGui::DragFloat3(tr("回転オフセット (deg)", "Rot Offset (deg)"), &rotationOffsetDegrees.x, 0.1f)) {
            slot.attachConfig.rotationOffset = ImGuiHelper::DegreesToRadians(rotationOffsetDegrees);
         }

         ImGui::DragFloat3(
            tr("スケールオフセット", "Scale Offset"), &slot.attachConfig.scaleOffset.x, 0.01f, 0.001f, 100.0f);

         const char* spaceItems[] = {tr("ワールド", "World"), tr("ローカル", "Local")};
         std::int32_t spaceIdx = (slot.attachConfig.simulationSpace == AttachmentConfig::Space::Local) ? 1 : 0;

         if (ImGui::Combo(tr("シミュレーション空間", "Sim Space"), &spaceIdx, spaceItems, 2)) {
            slot.attachConfig.simulationSpace =
               (spaceIdx == 1) ? AttachmentConfig::Space::Local : AttachmentConfig::Space::World;
            SyncSimulationSpace(slot.particleSystem.get(), slot.attachConfig.simulationSpace);
         }

         bool hasSelectedJoint = slot.attachConfig.boneName.empty() ||
                                 (ownerSkeleton && ownerSkeleton->GetJointMap().contains(slot.attachConfig.boneName));
         std::string jointPreview = slot.attachConfig.boneName.empty() ? tr("<ルートTransform>", "<Root Transform>")
                                                                       : slot.attachConfig.boneName;

         if (!hasSelectedJoint) {
            jointPreview += tr(" (見つかりません)", " (Not Found)");
         }

         if (ImGui::BeginCombo(tr("アタッチ先ジョイント", "Attachment Joint"), jointPreview.c_str())) {
            const bool usesRootTransform = slot.attachConfig.boneName.empty();

            if (ImGui::Selectable(tr("<ルートTransform>", "<Root Transform>"), usesRootTransform)) {
               slot.attachConfig.boneName.clear();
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
                  const bool isSelected = slot.attachConfig.boneName == joint.name;

                  if (ImGui::Selectable(jointLabel.c_str(), isSelected)) {
                     slot.attachConfig.boneName = joint.name;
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
