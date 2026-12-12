#include "GameProject/App/Component/Vehicle/VehicleFlightEffects.h"
#include "GameEngine/Math/Types/Transform.h"
#include "GameEngine/Object/Component/Base/TransformComponent.h"
#include "GameEngine/Object/Component/Effects/ParticleEmitterComponent.h"
#include "GameEngine/Object/Component/Effects/TrailComponent.h"
#include "GameEngine/Object/Component/Rendering/MeshComponent.h"
#include "GameEngine/Object/Object.h"
#include "GameProject/App/Component/Gravity/GravityBody.h"
#include <algorithm>
#include <cmath>
#include <optional>

namespace App {
namespace {
constexpr float kFlightTrailMinSpeed = 0.5f;           ///< ほぼ停止しているときのトレイル放出を抑える速度（m/s）。
constexpr float kFlightTrailLengthTime = 0.085f;       ///< 速度に掛けてトレイルの目標長を求める時間（秒）。
constexpr float kFlightTrailMaxLength = 3.0f;          ///< 飛行中のトレイルの最大長（m）。
constexpr float kFlightSmokeDiameterTravelTime = 1.0f; ///< 放出のしきい値として球の直径を進む基準時間（秒）。

void UpdateFlightTrail(GameEngine::Object& owner, bool isAirborne) {
   auto* trail = owner.GetComponent<GameEngine::TrailComponent>();

   if (!trail) return;

   const auto* body = owner.GetComponent<GravityBody>();

   if (!isAirborne || !body || !body->IsEnabled()) {
      trail->SetEmitting(false);
      return;
   }

   // 速度のしきい値はワールド空間で評価する。
   const auto velocity = body->GetVelocity();
   const float speedSquared = velocity.LengthSquared();

   if (!std::isfinite(speedSquared) || speedSquared < kFlightTrailMinSpeed * kFlightTrailMinSpeed) {
      trail->SetEmitting(false);
      return;
   }

   const float targetLength = std::min(std::sqrt(speedSquared) * kFlightTrailLengthTime, kFlightTrailMaxLength);
   trail->SetTargetLength(targetLength);
   trail->SetEmitting(true);
}

std::optional<GameEngine::Transform> CalculateFlightSmokePose(const GameEngine::Object& owner) {
   const auto* body = owner.GetComponent<GravityBody>();
   const auto* transform = owner.GetComponent<GameEngine::TransformComponent>();
   const auto* mesh = owner.GetComponent<GameEngine::MeshComponent>();
   const auto model = mesh ? mesh->GetModelAssetHandle() : nullptr;

   if (!body || !body->IsEnabled() || !transform || !model) {
      return std::nullopt;
   }

   // 描画と同じ変換を使い、タイヤを含む全メッシュの境界をワールド空間へ移す。
   auto modelWorld = transform->HasWorldMatrixOverride() ? transform->GetWorldMatrixOverride()
                                                         : GameEngine::MakeAffineMatrix(transform->GetLocalPose());

   if (!model->HasSkinningData()) {
      modelWorld = model->GetRootNode().localMatrix * modelWorld;
   }

   modelWorld = transform->ComposeWorldMatrix(modelWorld);

   const auto& bounds = model->GetLocalBounds();
   const auto center = (bounds.min + bounds.max) * 0.5f;
   const auto halfSize = (bounds.max - bounds.min) * 0.5f;
   const auto x = GameEngine::TransformNormal({halfSize.x, 0.0f, 0.0f}, modelWorld);
   const auto y = GameEngine::TransformNormal({0.0f, halfSize.y, 0.0f}, modelWorld);
   const auto z = GameEngine::TransformNormal({0.0f, 0.0f, halfSize.z}, modelWorld);

   // 非一様な拡縮でも全頂点を囲めるよう、対称な8隅のうち4隅から最長の半径を求める。
   const float radiusSquared = std::max({(x + y + z).LengthSquared(), (x + y - z).LengthSquared(),
      (x - y + z).LengthSquared(), (x - y - z).LengthSquared()});

   if (!std::isfinite(radiusSquared) || radiusSquared <= 0.0f) {
      return std::nullopt;
   }

   const auto velocity = body->GetVelocity();
   const float speedSquared = velocity.LengthSquared();
   const float radius = std::sqrt(radiusSquared);
   const float minSpeed = 2.0f * radius / kFlightSmokeDiameterTravelTime;

   if (!std::isfinite(speedSquared) || speedSquared <= minSpeed * minSpeed) {
      return std::nullopt;
   }

   const auto direction = velocity / std::sqrt(speedSquared);
   GameEngine::Transform pose;
   pose.translation = GameEngine::TransformCoordinate(center, modelWorld) - direction * radius;
   const auto up = GameEngine::TransformNormal({0.0f, 1.0f, 0.0f}, modelWorld);
   pose.SetRotationQuaternion(GameEngine::LookRotation(direction, up));
   return pose;
}
} // namespace

void VehicleFlightEffects::StopSmoke(GameEngine::ParticleEmitterComponent* emitter) {
   // 低速時や着地時も新規放出だけを止め、残った煙は寿命まで表示する。
   if (emitter) {
      for (const auto slot : activeSmokeSlots_) {
         emitter->EnableEmission(slot, false);
      }
   }

   activeSmokeSlots_.clear();
}

void VehicleFlightEffects::Update(GameEngine::Object& owner, GameEngine::ParticleEmitterComponent* emitter,
   std::span<const VehicleEffectBinding> bindings, bool isAirborne, bool useTrail) {
   UpdateFlightTrail(owner, isAirborne && useTrail);
   const auto pose =
      isAirborne && !useTrail && emitter && emitter->IsEnabled() ? CalculateFlightSmokePose(owner) : std::nullopt;

   if (!pose) {
      StopSmoke(emitter);
      return;
   }

   // 共有設定の編集で割り当てを外された煙も、次の着地を待たずに放出を止める。
   std::erase_if(activeSmokeSlots_, [&](std::int32_t slot) {
      const VehicleEffectBinding binding{VehicleEffectRole::FlightSmoke, slot};

      if (std::ranges::contains(bindings, binding)) {
         return false;
      }

      emitter->EnableEmission(slot, false);
      return true;
   });

   for (const auto& binding : bindings) {
      if (binding.role != VehicleEffectRole::FlightSmoke || !emitter->DescribeSlot(binding.slot)) {
         continue;
      }

      emitter->ApplySlotEmitterPose(binding.slot, *pose);
      const bool wasActive = std::ranges::contains(activeSmokeSlots_, binding.slot);

      if (!wasActive || !emitter->IsPlaying(binding.slot)) {
         emitter->EnableEmission(binding.slot, true);
         emitter->Play(binding.slot);
      }

      if (!wasActive) {
         activeSmokeSlots_.push_back(binding.slot);
      }
   }
}

} // namespace App
