#include "GameProject/App/Component/Camera/RearFollow/PlayerRearFollowCamera.h"
#include "GameProject/App/Component/Camera/CameraMath.h"
#include "GameProject/App/Component/FloatSetting.h"
#include <algorithm>

namespace App {
namespace {
constexpr float kMinimumSpeedBoostRange = 0.001f;
constexpr float kMinimumGravityDirectionBoostRange = 0.001f;
constexpr float kMinimumLookAtRecoveryRange = 1e-4f;

constexpr FloatSetting<RearCameraSettings> kFloatSettings[] = {
   {"distance", &RearCameraSettings::distance},
   {"height", &RearCameraSettings::height},
   {"groundedTargetHeight", &RearCameraSettings::groundedTargetHeight},
   {"takeoffFramingBlendSeconds", &RearCameraSettings::takeoffFramingBlendSeconds},
   {"landingFramingBlendSeconds", &RearCameraSettings::landingFramingBlendSeconds},
   {"airborneDistanceOffset", &RearCameraSettings::airborneDistanceOffset},
   {"airborneFovOffset", &RearCameraSettings::airborneFovOffset},
   {"airbornePlanetDirectionBlend", &RearCameraSettings::airbornePlanetDirectionBlend},
   {"airbornePlanetDirectionLerpSpeed", &RearCameraSettings::airbornePlanetDirectionLerpSpeed},
   {"jumpPlanetDirectionDelaySeconds", &RearCameraSettings::jumpPlanetDirectionDelaySeconds},
   {"jumpPlanetDirectionRestoreSeconds", &RearCameraSettings::jumpPlanetDirectionRestoreSeconds},
   {"airborneGravityDirectionBoostThreshold", &RearCameraSettings::airborneGravityDirectionBoostThreshold},
   {"airborneGravityDirectionBoostFullThreshold", &RearCameraSettings::airborneGravityDirectionBoostFullThreshold},
   {"airborneGravityDirectionBoostBias", &RearCameraSettings::airborneGravityDirectionBoostBias},
   {"airborneBlendLerpSpeed", &RearCameraSettings::airborneBlendLerpSpeed},
   {"preLandingPredictionSeconds", &RearCameraSettings::preLandingPredictionSeconds},
   {"preLandingFullBlendSeconds", &RearCameraSettings::preLandingFullBlendSeconds},
   {"preLandingBlendLerpSpeed", &RearCameraSettings::preLandingBlendLerpSpeed},
   {"preLandingReleaseLerpSpeed", &RearCameraSettings::preLandingReleaseLerpSpeed},
   {"preLandingTerrainLookAhead", &RearCameraSettings::preLandingTerrainLookAhead},
   {"preLandingTerrainLookBlend", &RearCameraSettings::preLandingTerrainLookBlend},
   {"preLandingMinOutwardHeight", &RearCameraSettings::preLandingMinOutwardHeight},
   {"airborneForwardLerpSpeed", &RearCameraSettings::airborneForwardLerpSpeed},
   {"rearLerpSpeed", &RearCameraSettings::rearLerpSpeed},
   {"landingRearLerpRampSeconds", &RearCameraSettings::landingRearLerpRampSeconds},
   {"gravityUpLerpSpeed", &RearCameraSettings::gravityUpLerpSpeed},
   {"fovDefault", &RearCameraSettings::fovDefault},
   {"fovBoostMax", &RearCameraSettings::fovBoostMax},
   {"fovLerpSpeed", &RearCameraSettings::fovLerpSpeed},
   {"distanceBoostMax", &RearCameraSettings::distanceBoostMax},
   {"springStiffness", &RearCameraSettings::springStiffness},
   {"springDamping", &RearCameraSettings::springDamping},
   {"speedChangeFovKickMax", &RearCameraSettings::speedChangeFovKickMax},
   {"speedChangeDistanceKickMax", &RearCameraSettings::speedChangeDistanceKickMax},
   {"speedBoostThreshold", &RearCameraSettings::speedBoostThreshold},
   {"speedBoostMax", &RearCameraSettings::speedBoostMax},
   {"positionLerpSpeed", &RearCameraSettings::positionLerpSpeed},
   {"eyeDirectionMaxAngularSpeed", &RearCameraSettings::eyeDirectionMaxAngularSpeed},
   {"rotationLerpSpeed", &RearCameraSettings::rotationLerpSpeed},
   {"lookAtRecoveryRange", &RearCameraSettings::lookAtRecoveryRange},
   {"lookAtRecoveryCurveControl1", &RearCameraSettings::lookAtRecoveryCurveControl1},
   {"lookAtRecoveryCurveControl2", &RearCameraSettings::lookAtRecoveryCurveControl2},
};

constexpr struct {
   const char* key;
   bool RearCameraSettings::* member;
} kSwitches[] = {
   {"enableAirbornePlanetDirectionGuide", &RearCameraSettings::enableAirbornePlanetDirectionGuide},
   {"enableAirborneGravityDirectionBoost", &RearCameraSettings::enableAirborneGravityDirectionBoost},
   {"enablePreLandingCamera", &RearCameraSettings::enablePreLandingCamera},
};
} // namespace

void PlayerRearFollowCamera::Configure(const RearCameraSettings& requested) {
   ValidateFloatSettings(GetComponentName(), requested, kFloatSettings);
   auto settings = requested;
   settings.distance = std::max(settings.distance, 0.0f);

   // FOVはラジアンで保持し、投影が退化する0度・180度を避けて1度〜179度に制限する。
   settings.fovDefault = std::clamp(settings.fovDefault, CameraMath::kMinSafeFov, CameraMath::kMaxSafeFov);

   // 強度を正規化する区間には幅を持たせ、着地の最大ブレンド時刻は予測区間内に収める。
   settings.speedBoostMax = std::max(settings.speedBoostThreshold + kMinimumSpeedBoostRange, settings.speedBoostMax);
   settings.preLandingFullBlendSeconds =
      std::clamp(settings.preLandingFullBlendSeconds, 0.0f, std::max(0.0f, settings.preLandingPredictionSeconds));
   settings.airborneGravityDirectionBoostFullThreshold =
      std::max(settings.airborneGravityDirectionBoostThreshold + kMinimumGravityDirectionBoostRange,
         settings.airborneGravityDirectionBoostFullThreshold);
   settings_ = settings;
}

nlohmann::json PlayerRearFollowCamera::Serialize() const {
   auto data = WriteFloatSettings(settings_, kFloatSettings);

   for (const auto& field : kSwitches) {
      data[field.key] = settings_.*field.member;
   }

   return data;
}

nlohmann::json PlayerRearFollowCamera::GetSharedParameters() const {
   return Serialize();
}

void PlayerRearFollowCamera::Deserialize(const nlohmann::json& data) {
   const float autoSpeed = GameEngine::JsonValue::ReadFloat(data, "autoSpeed", input_.autoSpeed);
   ApplySharedParameters(data);
   input_.autoSpeed = autoSpeed;

   // シーン復元時だけ履歴を初期化し、共有設定を編集中に反映するときは追従・補間状態を維持する。
   ResetRuntimeState();
}

void PlayerRearFollowCamera::ApplySharedParameters(const nlohmann::json& data) {
   if (!data.is_object()) {
      Logger::Fail("PlayerRearFollowCamera settings must be a JSON object", Logger::LogChannel::Game);
   }

   auto settings = ReadFloatSettings(data, settings_, kFloatSettings);

   for (const auto& field : kSwitches) {
      auto& value = settings.*field.member;
      value = GameEngine::JsonValue::ReadBool(data, field.key, value);
   }

   settings.takeoffFramingBlendSeconds = std::max(0.0f, settings.takeoffFramingBlendSeconds);
   settings.landingFramingBlendSeconds = std::max(0.0f, settings.landingFramingBlendSeconds);
   settings.jumpPlanetDirectionDelaySeconds = std::max(0.0f, settings.jumpPlanetDirectionDelaySeconds);
   settings.jumpPlanetDirectionRestoreSeconds = std::max(0.0f, settings.jumpPlanetDirectionRestoreSeconds);
   settings.preLandingPredictionSeconds = std::max(0.0f, settings.preLandingPredictionSeconds);
   settings.preLandingBlendLerpSpeed = std::max(0.0f, settings.preLandingBlendLerpSpeed);
   settings.preLandingReleaseLerpSpeed = std::max(0.0f, settings.preLandingReleaseLerpSpeed);
   settings.preLandingTerrainLookAhead = std::max(0.0f, settings.preLandingTerrainLookAhead);
   settings.preLandingTerrainLookBlend = std::clamp(settings.preLandingTerrainLookBlend, 0.0f, 1.0f);
   settings.preLandingMinOutwardHeight = std::max(0.0f, settings.preLandingMinOutwardHeight);
   settings.fovBoostMax = std::max(0.0f, settings.fovBoostMax);
   settings.speedChangeFovKickMax = std::max(0.0f, settings.speedChangeFovKickMax);
   settings.speedChangeDistanceKickMax = std::max(0.0f, settings.speedChangeDistanceKickMax);
   settings.eyeDirectionMaxAngularSpeed = std::max(0.0f, settings.eyeDirectionMaxAngularSpeed);
   settings.lookAtRecoveryRange = std::max(kMinimumLookAtRecoveryRange, settings.lookAtRecoveryRange);
   settings.lookAtRecoveryCurveControl1 = std::clamp(settings.lookAtRecoveryCurveControl1, 0.0f, 1.0f);
   settings.lookAtRecoveryCurveControl2 = std::clamp(settings.lookAtRecoveryCurveControl2, 0.0f, 1.0f);
   Configure(settings);
}

} // namespace App
