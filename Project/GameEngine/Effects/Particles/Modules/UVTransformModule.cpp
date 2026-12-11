#include "GameEngine/pch.h"
#include <cstdint>
#include "GameEngine/Effects/Particles/Modules/UVTransformModule.h"

namespace GameEngine {
UVTransformModule::UVTransformModule() = default;

namespace {
using ValueMode = UVTransformModule::ValueMode;

template <class Value, class Random>
void InitializeChannel(
   Value& current, ValueMode mode, const Value& constant, const Random& random, const Value& start) {
   switch (mode) {
      case ValueMode::Constant:
         current = constant;
         break;
      case ValueMode::RandomBetweenTwoConstants:
         current = random.GetValue();
         break;
      case ValueMode::Curve:
         current = start;
         break;
   }
}

template <class Value>
void UpdateCurve(Value& current, ValueMode mode, const Value& start, const Value& end, float progress) {
   if (mode == ValueMode::Curve) {
      current = start + (end - start) * progress;
   }
}
}

void UVTransformModule::InitializeParticle(Particle& particle) const {
   if (!IsEnabled()) return;

   // ランダム値は生成時に一度だけ確定し、フレームごとのちらつきを防ぐ。
   InitializeChannel(particle.uvScroll, scrollMode_, scrollConstant_, scrollRandom_, scrollCurveStart_);
   InitializeChannel(particle.uvRotation, rotationMode_, rotationConstant_, rotationRandom_, rotationCurveStart_);
   InitializeChannel(particle.uvScale, scaleMode_, scaleConstant_, scaleRandom_, scaleCurveStart_);
   particle.uvOffset = Vector2{0.0f, 0.0f};
}

void UVTransformModule::UpdateUV(Particle& particle, float deltaTime) const {
   if (!IsEnabled()) return;

   const float progress = particle.GetLifeProgress();

   // カーブは寿命に対する速度を返すため、オフセット自体は経過時間で積分する。
   UpdateCurve(particle.uvScroll, scrollMode_, scrollCurveStart_, scrollCurveEnd_, progress);
   particle.uvOffset += particle.uvScroll * deltaTime;

   // 回転とスケールは累積値ではなく寿命上の絶対値として評価し、更新頻度への依存をなくす。
   UpdateCurve(particle.uvRotation, rotationMode_, rotationCurveStart_, rotationCurveEnd_, progress);
   UpdateCurve(particle.uvScale, scaleMode_, scaleCurveStart_, scaleCurveEnd_, progress);
}

nlohmann::json UVTransformModule::ToJson() const {
   nlohmann::json j;
   j["enabled"] = IsEnabled();
   j["scrollMode"] = static_cast<std::int32_t>(scrollMode_);
   j["scrollConstant"] = {scrollConstant_.x, scrollConstant_.y};
   j["scrollRandom"] = scrollRandom_.ToJson();
   j["scrollCurveStart"] = {scrollCurveStart_.x, scrollCurveStart_.y};
   j["scrollCurveEnd"] = {scrollCurveEnd_.x, scrollCurveEnd_.y};
   j["rotationMode"] = static_cast<std::int32_t>(rotationMode_);
   j["rotationConstant"] = rotationConstant_;
   j["rotationRandom"] = rotationRandom_.ToJson();
   j["rotationCurveStart"] = rotationCurveStart_;
   j["rotationCurveEnd"] = rotationCurveEnd_;
   j["scaleMode"] = static_cast<std::int32_t>(scaleMode_);
   j["scaleConstant"] = {scaleConstant_.x, scaleConstant_.y};
   j["scaleRandom"] = scaleRandom_.ToJson();
   j["scaleCurveStart"] = {scaleCurveStart_.x, scaleCurveStart_.y};
   j["scaleCurveEnd"] = {scaleCurveEnd_.x, scaleCurveEnd_.y};
   return j;
}

void UVTransformModule::FromJson(const nlohmann::json& j) {
   if (j.contains("enabled")) {
      SetEnabled(j["enabled"].get<bool>());
   }

   if (j.contains("scrollMode")) {
      scrollMode_ = static_cast<ValueMode>(j["scrollMode"].get<std::int32_t>());
   }

   if (j.contains("scrollConstant") && j["scrollConstant"].is_array() && j["scrollConstant"].size() >= 2) {
      auto arr = j["scrollConstant"];
      scrollConstant_ = Vector2{arr[0], arr[1]};
   }

   if (j.contains("scrollRandom") && j["scrollRandom"].is_object()) {
      scrollRandom_.FromJson(j["scrollRandom"]);
   }

   if (j.contains("scrollCurveStart") && j["scrollCurveStart"].is_array() && j["scrollCurveStart"].size() >= 2) {
      auto arr = j["scrollCurveStart"];
      scrollCurveStart_ = Vector2{arr[0], arr[1]};
   }

   if (j.contains("scrollCurveEnd") && j["scrollCurveEnd"].is_array() && j["scrollCurveEnd"].size() >= 2) {
      auto arr = j["scrollCurveEnd"];
      scrollCurveEnd_ = Vector2{arr[0], arr[1]};
   }

   if (j.contains("rotationMode")) {
      rotationMode_ = static_cast<ValueMode>(j["rotationMode"].get<std::int32_t>());
   }

   if (j.contains("rotationConstant")) {
      rotationConstant_ = j["rotationConstant"];
   }

   if (j.contains("rotationRandom") && j["rotationRandom"].is_object()) {
      rotationRandom_.FromJson(j["rotationRandom"]);
   }

   if (j.contains("rotationCurveStart")) {
      rotationCurveStart_ = j["rotationCurveStart"];
   }

   if (j.contains("rotationCurveEnd")) {
      rotationCurveEnd_ = j["rotationCurveEnd"];
   }

   if (j.contains("scaleMode")) {
      scaleMode_ = static_cast<ValueMode>(j["scaleMode"].get<std::int32_t>());
   }

   if (j.contains("scaleConstant") && j["scaleConstant"].is_array() && j["scaleConstant"].size() >= 2) {
      auto arr = j["scaleConstant"];
      scaleConstant_ = Vector2{arr[0], arr[1]};
   }

   if (j.contains("scaleRandom") && j["scaleRandom"].is_object()) {
      scaleRandom_.FromJson(j["scaleRandom"]);
   }

   if (j.contains("scaleCurveStart") && j["scaleCurveStart"].is_array() && j["scaleCurveStart"].size() >= 2) {
      auto arr = j["scaleCurveStart"];
      scaleCurveStart_ = Vector2{arr[0], arr[1]};
   }

   if (j.contains("scaleCurveEnd") && j["scaleCurveEnd"].is_array() && j["scaleCurveEnd"].size() >= 2) {
      auto arr = j["scaleCurveEnd"];
      scaleCurveEnd_ = Vector2{arr[0], arr[1]};
   }
}
}
