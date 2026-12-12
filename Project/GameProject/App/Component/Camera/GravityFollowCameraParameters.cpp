#include "GameProject/App/Component/Camera/GravityFollowCamera.h"
#include "GameProject/App/Component/Camera/CameraMath.h"
#include "GameProject/App/Component/FloatSetting.h"
#include "GameEngine/Scene/Camera/Core/VirtualCamera.h"
#include <algorithm>

#ifdef USE_IMGUI
#include "imgui.h"
#include "GameEngine/Editor/ImGui/ImGuiHelper.h"
#include "GameEngine/Object/Component/Base/IObjectComponent.h"
#endif

namespace App {
namespace {
using Settings = GravityFollowCamera::Settings;

constexpr FloatSetting<Settings> kFloatSettings[] = {
   {"rotateSpeed", &Settings::rotateSpeed},
   {"scrollSpeed", &Settings::scrollSpeed},
   {"gravityUpLerpSpeed", &Settings::gravityUpLerpSpeed},
   {"fovDefault", &Settings::fovDefault},
   {"fovBoostMax", &Settings::fovBoostMax},
   {"fovLerpSpeed", &Settings::fovLerpSpeed},
   {"speedBoostThreshold", &Settings::speedBoostThreshold},
   {"speedBoostMax", &Settings::speedBoostMax},
   {"distanceBoostMax", &Settings::distanceBoostMax},
   {"springStiffness", &Settings::springStiffness},
   {"springDamping", &Settings::springDamping},
   {"accelToFovKick", &Settings::accelToFovKick},
   {"accelToDistanceKick", &Settings::accelToDistanceKick},
   {"turboFovKickMax", &Settings::turboFovKickMax},
   {"turboDistanceKickMax", &Settings::turboDistanceKickMax},
   {"positionLerpSpeed", &Settings::positionLerpSpeed},
};
} // namespace

void GravityFollowCamera::Configure(const Settings& requested) {
   ValidateFloatSettings(GetComponentName(), requested, kFloatSettings);
   settings_ = requested;
}

nlohmann::json GravityFollowCamera::Serialize() const {
   nlohmann::json data{{"pitch", pitch_}, {"flatForward", GameEngine::JsonValue::WriteVector3(flatForward_)},
      {"gravityUp", GameEngine::JsonValue::WriteVector3(gravityUp_)},
      {"currentGravityUp", GameEngine::JsonValue::WriteVector3(currentGravityUp_)},
      {"pivotTarget", GameEngine::JsonValue::WriteVector3(pivotTarget_)}, {"playerSpeed", playerSpeed_},
      {"autoSpeed", autoSpeed_}, {"currentFov", currentFov_}, {"springFovOffset", speedSpring_.fovOffset},
      {"springFovVelocity", speedSpring_.fovVelocity}, {"springDistanceOffset", speedSpring_.distanceOffset},
      {"springDistanceVelocity", speedSpring_.distanceVelocity},
      {"previousPlayerSpeed", speedSpring_.previousPlayerSpeed},
      {"isSpeedInitialized", speedSpring_.isSpeedInitialized},
      {"currentEyeOffset", GameEngine::JsonValue::WriteVector3(currentEyeOffset_)},
      {"isEyeInitialized", isEyeInitialized_}, {"cachedRight", GameEngine::JsonValue::WriteVector3(cachedRight_)},
      {"cachedUp", GameEngine::JsonValue::WriteVector3(cachedUp_)}};
   data.update(GetSharedParameters());
   return data;
}

nlohmann::json GravityFollowCamera::GetSharedParameters() const {
   auto data = WriteFloatSettings(settings_, kFloatSettings);
   data["distance"] = distance_;
   return data;
}

void GravityFollowCamera::ApplySharedParameters(const nlohmann::json& data) {
   if (!data.is_object()) {
      Logger::Fail("GravityFollowCamera settings must be a JSON object", Logger::LogChannel::Game);
   }

   auto settings = ReadFloatSettings(data, settings_, kFloatSettings);
   settings.fovDefault = CameraMath::ClampCameraFov(settings.fovDefault);
   settings.fovBoostMax = std::max(0.0f, settings.fovBoostMax);
   const float distance = GameEngine::JsonValue::ReadFloat(data, "distance", distance_);
   Configure(settings);
   SetDistance(distance);
}

void GravityFollowCamera::Deserialize(const nlohmann::json& data) {
   using namespace GameEngine::JsonValue;
   const auto readVector = [&](const char* key, const GameEngine::Vector3& current) {
      return data.contains(key) ? ReadVector3(data.at(key)) : current;
   };

   // シーン固有の入力と補間履歴を先に検証し、共有設定だけの更新では触れない。
   const float pitch = std::clamp(ReadFloat(data, "pitch", pitch_), 0.1f, 1.4f);
   const auto flatForward = readVector("flatForward", flatForward_);
   const auto gravityUp = readVector("gravityUp", gravityUp_);
   const auto currentGravityUp = readVector("currentGravityUp", currentGravityUp_);
   const auto pivotTarget = readVector("pivotTarget", pivotTarget_);
   const float playerSpeed = ReadFloat(data, "playerSpeed", playerSpeed_);
   const float autoSpeed = ReadFloat(data, "autoSpeed", autoSpeed_);
   const auto currentEyeOffset = readVector("currentEyeOffset", currentEyeOffset_);
   const bool isEyeInitialized = ReadBool(data, "isEyeInitialized", isEyeInitialized_);
   const auto cachedRight = readVector("cachedRight", cachedRight_);
   const auto cachedUp = readVector("cachedUp", cachedUp_);

   // 保存時の一時的な FOV/spring 状態をゲーム開始時へ持ち越すと、
   // 初回の速度差や大きな dt と合わさって画角が負へ飛ぶため設定値から再開する。
   ReadFloat(data, "currentFov", currentFov_);
   ReadFloat(data, "springFovOffset", speedSpring_.fovOffset);
   ReadFloat(data, "springFovVelocity", speedSpring_.fovVelocity);
   ReadFloat(data, "springDistanceOffset", speedSpring_.distanceOffset);
   ReadFloat(data, "springDistanceVelocity", speedSpring_.distanceVelocity);
   ReadFloat(data, "previousPlayerSpeed", speedSpring_.previousPlayerSpeed);
   ReadBool(data, "isSpeedInitialized", speedSpring_.isSpeedInitialized);

   ApplySharedParameters(data);
   pitch_ = pitch;
   flatForward_ = flatForward;
   gravityUp_ = gravityUp;
   currentGravityUp_ = currentGravityUp;
   pivotTarget_ = pivotTarget;
   playerSpeed_ = playerSpeed;
   autoSpeed_ = autoSpeed;
   currentEyeOffset_ = currentEyeOffset;
   isEyeInitialized_ = isEyeInitialized;
   cachedRight_ = cachedRight;
   cachedUp_ = cachedUp;
   currentFov_ = settings_.fovDefault;
   speedSpring_ = {};
   speedSpring_.previousPlayerSpeed = playerSpeed_;
   driftDistanceScale_ = 1.0f;
   driftCameraHeightOffset_ = 0.0f;
   driftLookTargetHeightOffset_ = 0.0f;

   if (auto* owner = GetOwnerCamera()) {
      auto state = owner->GetState();
      state.fov = currentFov_;
      owner->SetState(state);
   }
}

#ifdef USE_IMGUI
void GravityFollowCamera::DrawInspector() {
   auto settings = DescribeSettings();
   auto tr = GameEngine::LocalizeEditorText;
   bool enabled = IsEnabled();

   if (ImGui::Checkbox(tr("有効", "Enabled"), &enabled)) {
      SetEnabled(enabled);
   }

   ImGui::DragFloat(tr("距離 (m)", "Distance (m)"), &distance_, 0.1f, 0.5f, 200.0f);
   float rotateSpeedDeg = settings.rotateSpeed * GameEngine::MathConstants::kRadiansToDegrees;

   if (ImGui::DragFloat(
          tr("回転速度 (deg/pixel)", "Rotate Speed (deg/pixel)"), &rotateSpeedDeg, 0.01f, 0.0f, 6.0f, "%.2f")) {
      settings.rotateSpeed = rotateSpeedDeg * GameEngine::MathConstants::kDegreesToRadians;
   }

   ImGui::DragFloat(
      tr("スクロール速度 (m/wheel)", "Scroll Speed (m/wheel)"), &settings.scrollSpeed, 0.0001f, 0.0f, 0.1f, "%.4f");
   GameEngine::ImGuiHelper::DragRadiansAsDegrees(tr("GravityUp補間 (deg/s)", "GravityUp Lerp (deg/s)"),
      settings.gravityUpLerpSpeed, 0.1f * GameEngine::MathConstants::kRadiansToDegrees,
      0.1f * GameEngine::MathConstants::kRadiansToDegrees, 30.0f * GameEngine::MathConstants::kRadiansToDegrees);
   GameEngine::ImGuiHelper::DragRadiansAsDegrees(tr("FOV デフォルト (deg)", "FOV Default (deg)"), settings.fovDefault,
      0.001f * GameEngine::MathConstants::kRadiansToDegrees, 0.1f * GameEngine::MathConstants::kRadiansToDegrees,
      1.5f * GameEngine::MathConstants::kRadiansToDegrees);
   GameEngine::ImGuiHelper::DragRadiansAsDegrees(tr("FOV ブースト最大 (deg)", "FOV Boost Max (deg)"),
      settings.fovBoostMax, 0.001f * GameEngine::MathConstants::kRadiansToDegrees, 0.0f,
      0.5f * GameEngine::MathConstants::kRadiansToDegrees);
   ImGui::DragFloat(tr("FOV 補間速度 (1/s)", "FOV Lerp Speed (1/s)"), &settings.fovLerpSpeed, 0.1f, 0.1f, 20.0f);
   ImGui::DragFloat(tr("距離ブースト (m)", "Distance Boost (m)"), &settings.distanceBoostMax, 0.05f, 0.0f, 10.0f);
   ImGui::DragFloat(tr("ばね剛性 (1/s²)", "Spring Stiffness (1/s²)"), &settings.springStiffness, 1.0f, 1.0f, 300.0f);
   ImGui::DragFloat(tr("ばね減衰 (1/s)", "Spring Damping (1/s)"), &settings.springDamping, 0.5f, 0.0f, 100.0f);
   GameEngine::ImGuiHelper::DragRadiansAsDegrees(tr("速度差→FOVキック (deg·s/m)", "Speed Delta to FOV Kick (deg·s/m)"),
      settings.accelToFovKick, 0.0001f * GameEngine::MathConstants::kRadiansToDegrees, 0.0f,
      0.02f * GameEngine::MathConstants::kRadiansToDegrees);
   ImGui::DragFloat(tr("速度差→距離キック (s)", "Speed Delta to Distance Kick (s)"), &settings.accelToDistanceKick,
      0.001f, 0.0f, 0.5f, "%.3f");
   GameEngine::ImGuiHelper::DragRadiansAsDegrees(tr("ターボFOVキック (deg)", "Turbo FOV Kick (deg)"),
      settings.turboFovKickMax, 0.001f * GameEngine::MathConstants::kRadiansToDegrees, 0.0f,
      0.3f * GameEngine::MathConstants::kRadiansToDegrees);
   ImGui::DragFloat(
      tr("ターボ距離キック (m)", "Turbo Dist Kick (m)"), &settings.turboDistanceKickMax, 0.05f, 0.0f, 8.0f);
   ImGui::DragFloat(
      tr("速度しきい値 (m/s)", "Speed Threshold (m/s)"), &settings.speedBoostThreshold, 0.5f, 0.0f, 100.0f);
   ImGui::DragFloat(tr("速度ブースト最大 (m/s)", "Speed Boost Max (m/s)"), &settings.speedBoostMax, 0.5f, 0.0f, 200.0f);
   ImGui::DragFloat(tr("位置補間 (1/s)", "Position Lerp (1/s)"), &settings.positionLerpSpeed, 0.5f, 1.0f, 100.0f);

   float pitchDeg = pitch_ * GameEngine::MathConstants::kRadiansToDegrees;

   if (ImGui::SliderFloat(tr("ピッチ (deg)", "Pitch (deg)"), &pitchDeg, 5.0f, 80.0f)) {
      pitch_ = pitchDeg * GameEngine::MathConstants::kDegreesToRadians;
   }

   ImGui::Separator();
   ImGui::Text(
      "%s: (%.2f, %.2f, %.2f)", tr("目標GravityUp", "Target GravityUp"), gravityUp_.x, gravityUp_.y, gravityUp_.z);
   ImGui::Text("%s: (%.2f, %.2f, %.2f)", tr("現在GravityUp", "Current GravityUp"), currentGravityUp_.x,
      currentGravityUp_.y, currentGravityUp_.z);
   ImGui::Text(
      "%s: (%.2f, %.2f, %.2f)", tr("ピボット目標", "Pivot Target"), pivotTarget_.x, pivotTarget_.y, pivotTarget_.z);
   ImGui::Text(
      "%s: (%.2f, %.2f, %.2f)", tr("水平前方向", "Flat Forward"), flatForward_.x, flatForward_.y, flatForward_.z);
   ImGui::Text("%s: %.2f  %s: %.3f", tr("プレイヤー速度", "Player Speed"), playerSpeed_,
      tr("現在FOV (deg)", "Current FOV (deg)"), currentFov_ * GameEngine::MathConstants::kRadiansToDegrees);
   Configure(settings);
}
#endif

} // namespace App
