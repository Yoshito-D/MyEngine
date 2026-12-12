#include "GameEngine/Object/Component/Base/ComponentRegistry.h"
#include "GameProject/App/Component/AppComponentRegistry.h"
#include "GameProject/App/Component/Rendering/PlayerShadowComponent.h"
#include "GameEngine/Object/Object.h"

#include "GameProject/App/Component/Camera/CameraGravityBridge.h"
#include "GameProject/App/Component/Camera/CameraModeSwitcher.h"
#include "GameProject/App/Component/Character/CharacterJump.h"
#include "GameProject/App/Component/Character/CharacterLanding.h"
#include "GameProject/App/Component/Character/CharacterWalker.h"
#include "GameProject/App/Component/Character/ScreenSpaceBasis.h"
#include "GameProject/App/Component/Gravity/GravityAttractorLink.h"
#include "GameProject/App/Component/Gravity/GravityBody.h"
#include "GameProject/App/Component/Gravity/MotionStop.h"
#include "GameProject/App/Component/Gravity/MeshNormalGravityAttractor.h"
#include "GameProject/App/Component/Gravity/PlanetSwitcher.h"
#include "GameProject/App/Component/Gravity/SphericalGravityAttractor.h"
#include "GameProject/App/Component/Rendering/PlanetDistanceColorComponent.h"
#include "GameProject/App/Component/Race/UI/GamepadGuideTextComponent.h"
#include "GameProject/App/Component/Race/RaceGateComponent.h"
#include "GameProject/App/Component/Race/RaceGoalDirectionWorldComponent.h"
#include "GameProject/App/Component/Race/UI/RaceCountdownTextComponent.h"
#include "GameProject/App/Component/Race/UI/RaceGoalDirectionHUDComponent.h"
#include "GameProject/App/Component/Race/UI/RaceMinimapHUDComponent.h"
#include "GameProject/App/Component/Race/RaceManagerComponent.h"
#include "GameProject/App/Component/Race/UI/RaceResultUIComponent.h"
#include "GameProject/App/Component/Race/UI/RaceTimeTextComponent.h"
#include "GameProject/App/Component/Race/UI/VehicleSpeedGaugeUIComponent.h"
#include "GameProject/App/Component/Title/TitleStartComponent.h"
#include "GameProject/App/Component/Tutorial/TutorialProgressComponent.h"
#include "GameProject/App/Component/UI/MenuSelectionAnimationComponent.h"
#include "GameProject/App/Component/UI/PauseMenuComponent.h"
#include "GameProject/App/Component/Vehicle/VehicleAirController.h"
#include "GameProject/App/Component/Vehicle/VehicleAudioController.h"
#include "GameProject/App/Component/Vehicle/VehicleController.h"
#include "GameProject/App/Component/Vehicle/VehicleDrift.h"
#include "GameProject/App/Component/Vehicle/VehicleEffectController.h"
#include "GameProject/App/Component/Vehicle/VehicleEvents.h"
#include "GameProject/App/Component/Vehicle/VehicleGroundMover.h"
#include "GameProject/App/Component/Vehicle/VehicleInputComponent.h"
#include "GameProject/App/Component/Vehicle/VehicleLandingAligner.h"
#include "GameProject/App/Component/Vehicle/VehicleLandingBoost.h"
#include "GameProject/App/Component/Vehicle/VehicleMover.h"
#include "GameProject/App/Component/Vehicle/VehicleSpeedPostEffectController.h"

namespace App {
void RegisterAppComponents(GameEngine::ComponentRegistry& registry) {
   // デフォルトを Model に限定し、対応型を明示していないゲームプレイ機能が不適切な UI 等へ付くのを防ぐ。
   // UI 専用機能や管理オブジェクトは個別の型マスクを指定し、エディターの追加候補と JSON 復元を同じ制約に揃える。
   registry.Register<CameraGravityBridge>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<CameraModeSwitcher>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<ScreenSpaceBasis>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<CharacterJump>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<CharacterLanding>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<CharacterWalker>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<GravityAttractorLink>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<GravityBody>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<MotionStop>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<MeshNormalGravityAttractor>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<PlanetSwitcher>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<SphericalGravityAttractor>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<PlanetDistanceColorComponent>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<GamepadGuideTextComponent>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::UIText));
   registry.Register<RaceManagerComponent>(GameEngine::ObjectType::Generic | GameEngine::ObjectType::Model);
   registry.Register<RaceGateComponent>(
      GameEngine::ObjectType::Generic | GameEngine::ObjectType::Model | GameEngine::ObjectType::Sprite);
   registry.Register<RaceCountdownTextComponent>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::UIText));
   registry.Register<RaceGoalDirectionHUDComponent>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<RaceGoalDirectionWorldComponent>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<RaceMinimapHUDComponent>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Generic));
   registry.Register<RaceResultUIComponent>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::UIText));
   registry.Register<RaceTimeTextComponent>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::UIText));
   registry.Register<VehicleSpeedGaugeUIComponent>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Sprite));
   registry.Register<TitleStartComponent>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::UIText));
   registry.Register<MenuSelectionAnimationComponent>(GameEngine::ObjectType::Generic | GameEngine::ObjectType::UIText);
   registry.Register<PauseMenuComponent>(GameEngine::ObjectType::Generic | GameEngine::ObjectType::UIText);
   registry.Register<TutorialProgressComponent>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::UIText));
   registry.Register<VehicleAirController>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<VehicleAudioController>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<VehicleController>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<PlayerShadowComponent>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<VehicleDrift>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<VehicleEffectController>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<VehicleEvents>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<VehicleGroundMover>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<VehicleInputComponent>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<VehicleLandingAligner>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<VehicleLandingBoost>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<VehicleMover>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
   registry.Register<VehicleSpeedPostEffectController>(GameEngine::ToObjectTypeMask(GameEngine::ObjectType::Model));
}
} // namespace App
