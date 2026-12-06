#include "GameProject/App/Component/Gravity/MotionStop.h"
#include "GameProject/App/Component/Gravity/GravityBody.h"
#include "GameEngine/Object/Object.h"

namespace App {

void MotionStop::SetStopped(const void* requester, bool stopped) {
   if (!stopped) {
      requests_.erase(requester);
      return;
   }

   const bool wasStopped = IsStopped();
   requests_.insert(requester);

   if (!wasStopped && HasOwner()) {
      if (auto* body = GetOwner().GetComponent<GravityBody>()) {
         body->StopMotion();
      }
   }
}

bool IsMotionStopped(const GameEngine::Object& object) {
   const auto* state = object.GetComponent<MotionStop>();
   return state && state->IsStopped();
}

} // namespace App
