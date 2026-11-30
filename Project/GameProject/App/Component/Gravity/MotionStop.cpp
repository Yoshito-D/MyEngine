#include "GameProject/App/Component/Gravity/MotionStop.h"
#include "GameEngine/Object/Object.h"

namespace App {

bool IsMotionStopped(const GameEngine::Object& object) {
   const auto* source = object.GetComponentDerived<IMotionStopSource>();
   return source && source->IsMotionStopped();
}

} // namespace App
