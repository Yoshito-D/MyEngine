#include "GameProject/App/Component/Character/CharacterJump.h"
#include "GameEngine/Editor/ParameterAssetEditor.h"
#include "GameProject/App/Component/Gravity/GravityBody.h"
#include "GameEngine/Object/Object.h"

#ifdef USE_IMGUI
#include "GameEngine/Editor/ImGui/ImGuiManager.h"
#endif

namespace App {

std::optional<SurfaceContact> CharacterJump::Jump() {
   if (!HasOwner()) {
      return std::nullopt;
   }

   auto* landing = GetOwner().GetComponent<CharacterLanding>();
   auto* body = GetOwner().GetComponent<GravityBody>();

   if (!landing || !landing->IsEnabled() || !body || !body->IsEnabled() || jumpStrength <= 0.0f) {
      return std::nullopt;
   }

   const auto contact = landing->Takeoff();

   if (contact) {
      body->AddVelocityImpulse(contact->normal * jumpStrength);
   }

   return contact;
}

#ifdef USE_IMGUI
void CharacterJump::DrawInspector() {
   auto tr = GameEngine::LocalizeEditorText;
   const std::string header = GameEngine::MakeObjectComponentHeaderLabel(kTypeName);

   if (!GameEngine::DrawParameterInspectorHeader(header.c_str())) return;

   ImGui::Separator();
   ImGui::DragFloat(tr("ジャンプ力 (m/s)", "Jump Strength (m/s)"), &jumpStrength, 0.1f, 0.0f, 30.0f);
   Configure(DescribeSettings());
}
#endif

nlohmann::json CharacterJump::Serialize() const {
   nlohmann::json json;
   json["jumpStrength"] = jumpStrength;
   return json;
}

nlohmann::json CharacterJump::GetSharedParameters() const {
   return ExtractSharedParameters({});
}

void CharacterJump::Deserialize(const nlohmann::json& data) {
   ReadParameters(data);
}

void CharacterJump::ApplySharedParameters(const nlohmann::json& data) {
   ReadParameters(data);
}

void CharacterJump::ReadParameters(const nlohmann::json& data) {
   if (data.contains("jumpStrength")) {
      jumpStrength = data["jumpStrength"];
   }

   Configure(DescribeSettings());
}

} // namespace App

namespace App {

CharacterJump::Settings CharacterJump::DescribeSettings() const {
   Settings settings;
   settings.jumpStrength = jumpStrength;
   return settings;
}

void CharacterJump::Configure(const Settings& requested) {
   auto settings = requested;
   [[maybe_unused]] const Settings defaults;

   if (!std::isfinite(settings.jumpStrength)) {
      settings.jumpStrength = defaults.jumpStrength;
   }

   jumpStrength = settings.jumpStrength;
}

} // namespace App
