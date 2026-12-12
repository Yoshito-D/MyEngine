#include "GameEngine/pch.h"
#include "GameEngine/Utility/NamedValue.h"
#include "GameEngine/Scene/SceneWorld.h"

#include <cstdint>
#include "GameEngine/Object/Component/Effects/ParticleEmitterComponent.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Object/Component/Base/TransformComponent.h"
#include "GameEngine/Object/Component/Rendering/MeshComponent.h"
#include "GameEngine/Effects/Particles/ParticleSystem.h"
#include "GameEngine/Effects/Particles/Modules/EmissionModule.h"
#include "GameEngine/Math/MathUtils.h"
#include "GameEngine/Framework/EngineContext.h"

namespace {
using EmitterSpace = GameEngine::ParticleEmitterComponent::AttachmentConfig::Space;
constexpr GameEngine::NamedValue<EmitterSpace> kEmitterSpaces[] = {
   {"World", EmitterSpace::World}, {"Local", EmitterSpace::Local}};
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
         slot.completionReported = false;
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

      if (slot.particleSystem->IsFinished()) {
         if (!slot.completionReported) {
            slot.completionReported = true;
            anyFinished = true;
            if (slot.onFinished) slot.onFinished(i);
            if (slot.playOnceAndDestroy) slotsToRemove.push_back(i);
         }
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


   }

   // 後ろから削除する（インデックスずれを防ぐ）
   for (std::int32_t i = static_cast<std::int32_t>(slotsToRemove.size()) - 1; i >= 0; --i) {
      RemoveSlot(slotsToRemove[i]);
   }

   // 全スロット終了コールバック
   if (anyFinished && (slots_.empty() || IsFinished())) {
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

void ParticleEmitterComponent::ApplySlotSettings(EmitterSlot& slot) {
   if (slot.particleSystem) {
      auto main = slot.particleSystem->DescribeMainModule();
      if (main.IsLooping() != slot.loop) {
         main.SetLooping(slot.loop);
         slot.particleSystem->ConfigureModule(main);
      }
      SyncSimulationSpace(slot.particleSystem.get(), slot.attachConfig.simulationSpace);
   }
}

bool ParticleEmitterComponent::ConfigureSlot(std::int32_t index, const SlotConfiguration& configuration) {
   auto* slot = GetSlot(index);

   if (!slot) {
      return false;
   }

   EmitterSlot candidate;
   static_cast<SlotConfiguration&>(candidate) = ValidateConfiguration(configuration);
   if (HasOwner() && !candidate.jsonPath.empty() && !LoadSlot(candidate)) return false;
   candidate.onFinished = std::move(slot->onFinished);
   *slot = std::move(candidate);
   return true;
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
   slot->completionReported = false;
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
      auto* world = HasOwner() ? GetOwner().GetWorld() : nullptr;
      auto* device = world ? &world->GetGraphicsDevice() : EngineContext::GetGraphicsDevice();
      auto* assets = world ? &world->GetAssets() : EngineContext::GetAssets();

      if (!device || !assets) {
         Logger::Error("Cannot load particle slot without graphics and asset services: " + slot.jsonPath);
         return false;
      }
      auto ps = std::make_unique<ParticleSystem>(*device, *assets);
      if (!slot.jsonPath.empty() && !ps->LoadFromJson(slot.jsonPath)) {
         Logger::Error("[ParticleEmitterComponent] Failed to load: " + slot.jsonPath);
         return false;
      }

   {
      auto configuration = ps->DescribeMainModule();
      configuration.SetLooping(slot.loop);
      ps->ConfigureModule(configuration);
   }

   ps->Create();
   ps->SetWorld(world);
   slot.completionReported = false;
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
   if (data.contains("slots") && data.at("slots").is_array()) {
      std::vector<EmitterSlot> candidates;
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

         const auto index = candidates.size();
         const bool replacing = !initializeRuntime && index < slots_.size();
         if (replacing) {
            static_cast<SlotConfiguration&>(slot) = ValidateConfiguration(slot);
         }
         const bool reuse = replacing && slots_[index].particleSystem && slots_[index].jsonPath == slot.jsonPath;
         if (HasOwner() && !reuse && !slot.jsonPath.empty() && !LoadSlot(slot)) {
            throw std::runtime_error("Could not restore emitter asset: " + slot.jsonPath);
         }
         candidates.push_back(std::move(slot));
      }
      // 新規読み込みに成功してから既存の再生状態を移す。
      for (size_t i = 0; i < candidates.size() && i < slots_.size(); ++i) {
         auto& next = candidates[i];
         auto& current = slots_[i];
         next.onFinished = std::move(current.onFinished);
         if (!initializeRuntime && current.particleSystem && current.jsonPath == next.jsonPath) {
            next.particleSystem = std::move(current.particleSystem);
            next.completionReported = current.completionReported;
            ApplySlotSettings(next);
            ApplyEmitterToShapeModule(next.particleSystem.get(), ComputeEmitterMatrix(next.attachConfig));
         }
      }
      slots_.swap(candidates);
   } else if (initializeRuntime) {
      ClearSlots();
   }

   if (data.contains("maxCullDistance") && data.at("maxCullDistance").is_number()) {
      maxCullDistance = data.at("maxCullDistance").get<float>();
   }

   if (data.contains("debugDrawAttachments") && data.at("debugDrawAttachments").is_boolean()) {
      debugDrawAttachments = data.at("debugDrawAttachments").get<bool>();
   }
}

} // namespace GameEngine
