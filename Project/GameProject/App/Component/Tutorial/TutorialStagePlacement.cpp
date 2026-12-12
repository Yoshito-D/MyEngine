#include "GameProject/App/Component/Tutorial/TutorialStagePlacement.h"
#include "GameEngine/Utility/Logger.h"
#include "GameProject/App/Component/Gravity/SphericalGravityAttractor.h"
#include "GameProject/App/Component/Gravity/PlanetSwitcher.h"
#include "GameEngine/Object/Component/Base/TransformComponent.h"
#include "GameEngine/Object/Object.h"
#include "GameEngine/Math/Functions/QuaternionOperations.h"
#include <algorithm>
#include <cmath>

namespace App {
bool ApplyTutorialDestination(GameEngine::Object& player, GameEngine::Object& target, GameEngine::Object& goal,
   PlanetSwitcher& switcher, float gap) {
   auto* playerTransform = player.GetComponent<GameEngine::TransformComponent>();
   auto* targetTransform = target.GetComponent<GameEngine::TransformComponent>();
   auto* goalTransform = goal.GetComponent<GameEngine::TransformComponent>();
   GameEngine::Vector3 sourceCenter{};
   float sourceRadius = 0.0f;

   if (!playerTransform || !targetTransform || !goalTransform ||
       !switcher.TryGetLandingPlanet(sourceCenter, sourceRadius)) {
      return false;
   }

   const auto targetSurface = PlanetSurface::From(target);
   if (!targetSurface) {
      return false;
   }

   auto playerPose = playerTransform->GetLocalPose();
   playerPose.translation = GameEngine::TransformCoordinate({}, player.GetWorldMatrix());
   playerPose.SetRotationQuaternion(player.GetWorldRotation());
   auto targetPose = targetTransform->GetLocalPose();
   auto goalPose = goalTransform->GetLocalPose();
   if (!PlaceTutorialDestination(
          playerPose, sourceCenter, sourceRadius, targetSurface->radius, gap, targetPose, goalPose)) {
      return false;
   }

   // 旗が出現先の惑星の子孫なら、その親階層ごと移動する差分を先に除く。
   for (auto* parent = goal.GetParent(); parent; parent = parent->GetParent()) {
      if (parent == &target) {
         goalPose.translation -= targetPose.translation - targetSurface->center;
         break;
      }
   }
   targetPose.translation =
      GameEngine::TransformCoordinate(targetPose.translation, target.GetParentWorldMatrix().Inverse());
   goalPose.translation = GameEngine::TransformCoordinate(goalPose.translation, goal.GetParentWorldMatrix().Inverse());
   if (const auto* parent = goal.GetParent()) {
      goalPose.SetRotationQuaternion(parent->GetWorldRotation().Inverse() * goalPose.GetActiveQuaternion());
   }
   if (!targetPose.IsFinite() || !goalPose.IsFinite()) {
      Logger::Fail("Invalid parent transform for tutorial destination", Logger::LogChannel::Game);
   }
   targetTransform->ApplyLocalPose(targetPose);
   goalTransform->ApplyLocalPose(goalPose);
   return true;
}

bool PlaceTutorialDestination(const GameEngine::Transform& playerPose, const GameEngine::Vector3& sourceCenter,
   float sourceRadius, float targetRadius, float surfaceGap, GameEngine::Transform& targetPose, GameEngine::Transform& goalPose) {
   const auto up = (playerPose.translation - sourceCenter).Normalize();
   auto forward = GameEngine::RotateVector({0.0f, 0.0f, 1.0f}, playerPose.GetActiveQuaternion());
   forward = forward - up * forward.Dot(up);

   if (forward.LengthSquared() < 1.0e-6f) {
      return false;
   }

   forward = forward.Normalize();
   constexpr float kMinimumPlanetGap = 10.0f; ///< 惑星同士を離す最小地表間隔（m）。
   const float minimumCenterDistance = sourceRadius + targetRadius + kMinimumPlanetGap;
   const float minimumForwardDistance =
      std::sqrt(std::max(minimumCenterDistance * minimumCenterDistance - sourceRadius * sourceRadius, 0.0f));
   const float forwardDistance = std::max(targetRadius + surfaceGap, minimumForwardDistance);

   // 長時間説明を読んだ場合や周回後でも、練習開始時の正面に出現させる。
   // 惑星同士に最小地表間隔を確保し、元の地表と重ならないようにする。
   targetPose.translation = sourceCenter + up * sourceRadius + forward * forwardDistance;
   const auto goalNormal = (up * 0.6f - forward * 0.8f).Normalize();
   goalPose.translation = targetPose.translation + goalNormal * targetRadius;
   // 旗の支柱の+Yを地表の外向き法線へ合わせ、地中へ埋めず地表から垂直に立てる。
   goalPose.SetRotationQuaternion(GameEngine::LookRotation(up * 0.8f + forward * 0.6f, goalNormal));
   return true;
}
}
