#include "GameEngine/pch.h"
#include "GameEngine/Utility/NamedValue.h"
#include "GameEngine/Input/InputBinding.h"
#include "GameEngine/UI/Text/Utf8Decoder.h"
#include "GameEngine/Utility/Logger.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <type_traits>
#include <utility>

namespace GameEngine {
namespace {
using json = nlohmann::json;
constexpr std::string_view kBindingSeparator = " / ";
constexpr float kKeycapReleaseSeconds = 0.14f; ///< 解放後に通常の配色へ戻るまでの時間（秒）。

void AppendPromptIcon(InputPrompt& prompt, std::string_view label, bool pressed, char begin = kInlineKeycapBegin) {
   if (!prompt.text.empty()) {
      prompt.text += kBindingSeparator;
   }

   prompt.text += begin;
   prompt.text += label;
   prompt.text += kInlineKeycapEnd;
   prompt.pressed.push_back(pressed);
}

const std::pair<const char*, KeyCode> kKnownKeys[] = {{"A", KeyCode::A}, {"B", KeyCode::B}, {"C", KeyCode::C},
   {"D", KeyCode::D}, {"E", KeyCode::E}, {"F", KeyCode::F}, {"G", KeyCode::G}, {"H", KeyCode::H}, {"I", KeyCode::I},
   {"J", KeyCode::J}, {"K", KeyCode::K}, {"L", KeyCode::L}, {"M", KeyCode::M}, {"N", KeyCode::N}, {"O", KeyCode::O},
   {"P", KeyCode::P}, {"Q", KeyCode::Q}, {"R", KeyCode::R}, {"S", KeyCode::S}, {"T", KeyCode::T}, {"U", KeyCode::U},
   {"V", KeyCode::V}, {"W", KeyCode::W}, {"X", KeyCode::X}, {"Y", KeyCode::Y}, {"Z", KeyCode::Z},
   {"Num0", KeyCode::Num0}, {"Num1", KeyCode::Num1}, {"Num2", KeyCode::Num2}, {"Num3", KeyCode::Num3},
   {"Num4", KeyCode::Num4}, {"Num5", KeyCode::Num5}, {"Num6", KeyCode::Num6}, {"Num7", KeyCode::Num7},
   {"Num8", KeyCode::Num8}, {"Num9", KeyCode::Num9},

   // F1はデバッグカメラ専用ショートカットのため再割り当て候補から除外する。
   {"F2", KeyCode::F2}, {"F3", KeyCode::F3}, {"F4", KeyCode::F4}, {"F5", KeyCode::F5}, {"F6", KeyCode::F6},
   {"F7", KeyCode::F7}, {"F8", KeyCode::F8}, {"F9", KeyCode::F9}, {"F10", KeyCode::F10}, {"F11", KeyCode::F11},
   {"F12", KeyCode::F12}, {"Escape", KeyCode::Escape}, {"Tab", KeyCode::Tab}, {"CapsLock", KeyCode::CapsLock},
   {"LeftShift", KeyCode::LeftShift}, {"RightShift", KeyCode::RightShift}, {"LeftCtrl", KeyCode::LeftCtrl},
   {"RightCtrl", KeyCode::RightCtrl}, {"LeftAlt", KeyCode::LeftAlt}, {"RightAlt", KeyCode::RightAlt},
   {"Space", KeyCode::Space}, {"Enter", KeyCode::Enter}, {"Backspace", KeyCode::Backspace}, {"Delete", KeyCode::Delete},
   {"Insert", KeyCode::Insert}, {"Home", KeyCode::Home}, {"End", KeyCode::End}, {"PageUp", KeyCode::PageUp},
   {"PageDown", KeyCode::PageDown}, {"Up", KeyCode::Up}, {"Down", KeyCode::Down}, {"Left", KeyCode::Left},
   {"Right", KeyCode::Right}, {"Numpad0", KeyCode::Numpad0}, {"Numpad1", KeyCode::Numpad1},
   {"Numpad2", KeyCode::Numpad2}, {"Numpad3", KeyCode::Numpad3}, {"Numpad4", KeyCode::Numpad4},
   {"Numpad5", KeyCode::Numpad5}, {"Numpad6", KeyCode::Numpad6}, {"Numpad7", KeyCode::Numpad7},
   {"Numpad8", KeyCode::Numpad8}, {"Numpad9", KeyCode::Numpad9}, {"NumpadEnter", KeyCode::NumpadEnter},
   {"NumpadPlus", KeyCode::NumpadPlus}, {"NumpadMinus", KeyCode::NumpadMinus},
   {"NumpadMultiply", KeyCode::NumpadMultiply}, {"NumpadDivide", KeyCode::NumpadDivide},
   {"NumpadDecimal", KeyCode::NumpadDecimal}, {"Minus", KeyCode::Minus}, {"Equals", KeyCode::Equals},
   {"LeftBracket", KeyCode::LeftBracket}, {"RightBracket", KeyCode::RightBracket}, {"Semicolon", KeyCode::Semicolon},
   {"Apostrophe", KeyCode::Apostrophe}, {"Grave", KeyCode::Grave}, {"Backslash", KeyCode::Backslash},
   {"Comma", KeyCode::Comma}, {"Period", KeyCode::Period}, {"Slash", KeyCode::Slash}};

const std::pair<const char*, GamepadButton> kKnownGamepadButtons[] = {{"DPadUp", GamepadButton::DPadUp},
   {"DPadDown", GamepadButton::DPadDown}, {"DPadLeft", GamepadButton::DPadLeft},
   {"DPadRight", GamepadButton::DPadRight}, {"Start", GamepadButton::Start}, {"Back", GamepadButton::Back},
   {"LeftThumb", GamepadButton::LeftThumb}, {"RightThumb", GamepadButton::RightThumb}, {"A", GamepadButton::A},
   {"B", GamepadButton::B}, {"X", GamepadButton::X}, {"Y", GamepadButton::Y},
   {"LeftShoulder", GamepadButton::LeftShoulder}, {"RightShoulder", GamepadButton::RightShoulder}};

constexpr GameEngine::NamedValue<InputBindingAxis> kBindingAxes[] = {
   {"Both", InputBindingAxis::Both},
   {"X", InputBindingAxis::X},
   {"Y", InputBindingAxis::Y},
};

const char* ToString(InputBindingAxis axis) {
   if (const auto* name = GameEngine::NameForValue(axis, kBindingAxes, nullptr)) {
      return name;
   }

   Logger::Fail("Unknown input binding axis: " + std::to_string(static_cast<int>(axis)));
}

bool TryParseBindingAxis(const std::string& text, InputBindingAxis& axis) {
   if (const auto parsed = GameEngine::FindNamedValue(text, kBindingAxes)) {
      axis = *parsed;
      return true;
   }

   return false;
}

const char* ToString(KeyCode key) {
   for (const auto& [name, value] : kKnownKeys) {
      if (value == key) {
         return name;
      }
   }

   Logger::Fail("Unknown key in input binding: " + std::to_string(static_cast<int>(key)));
}

bool TryParseKey(const std::string& text, KeyCode& key) {
   for (const auto& [name, value] : kKnownKeys) {
      if (text == name) {
         key = value;
         return true;
      }
   }

   return false;
}

const char* ToString(GamepadButton button) {
   for (const auto& [name, value] : kKnownGamepadButtons) {
      if (value == button) {
         return name;
      }
   }

   Logger::Fail("Unknown gamepad button in input binding: " + std::to_string(static_cast<int>(button)));
}

bool TryParseGamepadButton(const std::string& text, GamepadButton& button) {
   for (const auto& [name, value] : kKnownGamepadButtons) {
      if (text == name) {
         button = value;
         return true;
      }
   }

   return false;
}

bool IsKnownControl(const InputPhysicalControl& control) {
   if (control.type == InputPhysicalControl::Type::Key) {
      return std::any_of(std::begin(kKnownKeys), std::end(kKnownKeys),
         [&control](const auto& entry) { return static_cast<std::uint32_t>(entry.second) == control.value; });
   }

   if (control.type == InputPhysicalControl::Type::GamepadButton) {
      return std::any_of(std::begin(kKnownGamepadButtons), std::end(kKnownGamepadButtons),
         [&control](const auto& entry) { return static_cast<std::uint32_t>(entry.second) == control.value; });
   }

   return control.value == 0 && (control.type == InputPhysicalControl::Type::LeftStick ||
                                   control.type == InputPhysicalControl::Type::RightStick);
}

auto KeyFields(KeyInputBinding& data) {
   return std::array{std::pair{"key", &data.key}};
}

auto KeyFields(KeyAxis1DInputBinding& data) {
   return std::array{std::pair{"negative", &data.negative}, std::pair{"positive", &data.positive}};
}

auto KeyFields(KeyAxis2DInputBinding& data) {
   return std::array{std::pair{"left", &data.left}, std::pair{"right", &data.right}, std::pair{"up", &data.up},
      std::pair{"down", &data.down}};
}

template <class Payload> struct KeyboardPolicy {
   static void AppendPromptIcons(Payload data, InputPrompt& prompt, IInputBackend& backend,
      std::uint32_t playerSlot, float) {
      // 軸の合成では逆方向のキーが相殺されるため、アイコンは各キーの押下を個別に読む。
      for (const auto& [name, key] : KeyFields(data)) {
         (void)name;
         AppendPromptIcon(prompt, ToString(*key), playerSlot == 0 && backend.IsKeyPressed(*key));
      }
   }

   static json Write(Payload data) {
      json result = json::object();

      for (const auto& [name, key] : KeyFields(data)) {
         result[name] = ToString(*key);
      }

      return result;
   }

   static bool Read(const json& source, Payload& data) {
      for (const auto& [name, key] : KeyFields(data)) {
         if (!source.contains(name) || !source.at(name).is_string() ||
             !TryParseKey(source.at(name).get<std::string>(), *key)) {
            return false;
         }
      }

      return true;
   }

   static std::vector<InputPhysicalControl> Controls(Payload data) {
      std::vector<InputPhysicalControl> result;

      for (const auto& [name, key] : KeyFields(data)) {
         (void)name;
         result.push_back({InputPhysicalControl::Type::Key, static_cast<std::uint32_t>(*key)});
      }

      return result;
   }

   static bool SetControl(Payload& data, size_t index, const InputPhysicalControl& control) {
      const auto fields = KeyFields(data);

      if (control.type != InputPhysicalControl::Type::Key || index >= fields.size()) {
         return false;
      }

      *fields[index].second = static_cast<KeyCode>(control.value);
      return true;
   }

   static std::vector<InputBindingEditPart> EditParts(Payload data) {
      const auto fields = KeyFields(data);

      if (fields.size() == 1) {
         return {{"Rebind", std::nullopt}};
      }

      std::vector<InputBindingEditPart> result;

      for (size_t index = 0; index < fields.size(); ++index) {
         result.push_back({fields[index].first, index});
      }

      return result;
   }

   static bool Valid(Payload data) {
      const auto controls = Controls(data);
      return std::all_of(controls.begin(), controls.end(), IsKnownControl);
   }
};

float KeyValue(IInputBackend& backend, KeyCode key, std::uint32_t playerSlot) {
   return playerSlot == 0 && backend.IsKeyPressed(key) ? 1.0f : 0.0f;
}

template <class Payload> struct BindingPolicy;

template <> struct BindingPolicy<KeyInputBinding> : KeyboardPolicy<KeyInputBinding> {
   static constexpr const char* kTypeName = "Key";

   static Vector2 Evaluate(const KeyInputBinding& data, IInputBackend& backend, std::uint32_t playerSlot, float) {
      return {KeyValue(backend, data.key, playerSlot), 0.0f};
   }

   static std::string Describe(const KeyInputBinding& data) { return std::string("Key ") + ToString(data.key); }
};

template <> struct BindingPolicy<KeyAxis1DInputBinding> : KeyboardPolicy<KeyAxis1DInputBinding> {
   static constexpr const char* kTypeName = "KeyAxis1D";

   static Vector2 Evaluate(const KeyAxis1DInputBinding& data, IInputBackend& backend, std::uint32_t playerSlot, float) {
      return {KeyValue(backend, data.positive, playerSlot) - KeyValue(backend, data.negative, playerSlot), 0.0f};
   }

   static std::string Describe(const KeyAxis1DInputBinding& data) {
      return std::string(ToString(data.negative)) + " / " + ToString(data.positive);
   }
};

template <> struct BindingPolicy<KeyAxis2DInputBinding> : KeyboardPolicy<KeyAxis2DInputBinding> {
   static constexpr const char* kTypeName = "KeyAxis2D";

   static Vector2 Evaluate(const KeyAxis2DInputBinding& data, IInputBackend& backend, std::uint32_t playerSlot, float) {
      return {KeyValue(backend, data.right, playerSlot) - KeyValue(backend, data.left, playerSlot),
         KeyValue(backend, data.up, playerSlot) - KeyValue(backend, data.down, playerSlot)};
   }

   static std::string Describe(const KeyAxis2DInputBinding& data) {
      return std::string(ToString(data.left)) + " / " + ToString(data.right) + " / " + ToString(data.up) + " / " +
             ToString(data.down);
   }
};

template <> struct BindingPolicy<GamepadButtonInputBinding> {
   static constexpr const char* kTypeName = "GamePadButton";

   static json Write(const GamepadButtonInputBinding& data) { return {{"button", ToString(data.button)}}; }

   static bool Read(const json& source, GamepadButtonInputBinding& data) {
      return source.contains("button") && source.at("button").is_string() &&
             TryParseGamepadButton(source.at("button").get<std::string>(), data.button);
   }

   static Vector2 Evaluate(
      const GamepadButtonInputBinding& data, IInputBackend& backend, std::uint32_t playerSlot, float) {
      return {backend.IsGamepadButtonPressed(data.button, playerSlot) ? 1.0f : 0.0f, 0.0f};
   }

   static std::string Describe(const GamepadButtonInputBinding& data) {
      return std::string("GamePad ") + ToString(data.button);
   }

   static void AppendPromptIcons(const GamepadButtonInputBinding& data, InputPrompt& prompt, IInputBackend& backend,
      std::uint32_t playerSlot, float deadZone) {
      struct ButtonPrompt {
         GamepadButton button;
         const char* label;
         char begin = kInlineGamepadButtonBegin;
      };

      constexpr ButtonPrompt kPrompts[] = {
         {GamepadButton::DPadUp, "↑"},
         {GamepadButton::DPadDown, "↓"},
         {GamepadButton::DPadLeft, "←"},
         {GamepadButton::DPadRight, "→"},
         {GamepadButton::LeftThumb, "L3"},
         {GamepadButton::RightThumb, "R3"},
         {GamepadButton::LeftShoulder, "LB", kInlineLeftShoulderBegin},
         {GamepadButton::RightShoulder, "RB", kInlineRightShoulderBegin},
      };
      const auto found = std::ranges::find(kPrompts, data.button, &ButtonPrompt::button);
      const auto icon = found == std::end(kPrompts) ? ButtonPrompt{data.button, ToString(data.button)} : *found;
      AppendPromptIcon(prompt, icon.label, Evaluate(data, backend, playerSlot, deadZone).x != 0.0f, icon.begin);
   }

   static std::vector<InputPhysicalControl> Controls(const GamepadButtonInputBinding& data) {
      return {{InputPhysicalControl::Type::GamepadButton, static_cast<std::uint32_t>(data.button)}};
   }

   static bool SetControl(GamepadButtonInputBinding& data, size_t index, const InputPhysicalControl& control) {
      if (index != 0 || control.type != InputPhysicalControl::Type::GamepadButton) {
         return false;
      }

      data.button = static_cast<GamepadButton>(control.value);
      return true;
   }

   static std::vector<InputBindingEditPart> EditParts(const GamepadButtonInputBinding&) {
      return {{"Rebind", std::nullopt}};
   }

   static bool Valid(const GamepadButtonInputBinding& data) { return IsKnownControl(Controls(data).front()); }
};

template <class Payload, bool IsLeft> struct StickPolicy {
   static json Write(const Payload& data) { return {{"axis", ToString(data.axis)}}; }

   static bool Read(const json& source, Payload& data) {
      return source.contains("axis") && source.at("axis").is_string() &&
             TryParseBindingAxis(source.at("axis").get<std::string>(), data.axis);
   }

   static Vector2 Evaluate(const Payload& data, IInputBackend& backend, std::uint32_t playerSlot, float deadZone) {
      Vector2 value = IsLeft ? backend.GetLeftStick(playerSlot, deadZone) : backend.GetRightStick(playerSlot, deadZone);

      // 一次元アクションはX成分を読むため、Y指定の入力もXへ詰め替える。
      if (data.axis == InputBindingAxis::X) {
         value.y = 0.0f;
      } else if (data.axis == InputBindingAxis::Y) {
         value.x = value.y;
         value.y = 0.0f;
      }

      return value;
   }

   static std::string Describe(const Payload& data) {
      return std::string(IsLeft ? "Left Stick " : "Right Stick ") + ToString(data.axis);
   }

   static void AppendPromptIcons(const Payload& data, InputPrompt& prompt, IInputBackend& backend,
      std::uint32_t playerSlot, float deadZone) {
      // 表示している軸だけを評価する。上下の案内はスティックを横に倒しても反応しない。
      const auto value = Evaluate(data, backend, playerSlot, deadZone);
      const bool pressed = value.x != 0.0f || value.y != 0.0f;

      struct StickPrompt {
         InputBindingAxis axis;
         const char* right;
         const char* left;
         char begin;
      };

      constexpr StickPrompt kPrompts[] = {
         {InputBindingAxis::Both, "R", "L", kInlineGamepadStickBegin},
         {InputBindingAxis::X, "R←→", "L←→", kInlineDirectionalStickBegin},
         {InputBindingAxis::Y, "R↓↑", "L↓↑", kInlineDirectionalStickBegin},
      };
      const auto found = std::ranges::find(kPrompts, data.axis, &StickPrompt::axis);
      const auto& icon = found == std::end(kPrompts) ? kPrompts[0] : *found;
      AppendPromptIcon(prompt, IsLeft ? icon.left : icon.right, pressed, icon.begin);
   }

   static std::vector<InputPhysicalControl> Controls(const Payload&) {
      return {{IsLeft ? InputPhysicalControl::Type::LeftStick : InputPhysicalControl::Type::RightStick, 0}};
   }

   static bool SetControl(Payload&, size_t, const InputPhysicalControl&) { return false; }

   static std::vector<InputBindingEditPart> EditParts(const Payload&) { return {}; }

   static bool Valid(const Payload& data) {
      return data.axis == InputBindingAxis::Both || data.axis == InputBindingAxis::X ||
             data.axis == InputBindingAxis::Y;
   }
};

template <> struct BindingPolicy<LeftStickInputBinding> : StickPolicy<LeftStickInputBinding, true> {
   static constexpr const char* kTypeName = "LeftStick";
};

template <> struct BindingPolicy<RightStickInputBinding> : StickPolicy<RightStickInputBinding, false> {
   static constexpr const char* kTypeName = "RightStick";
};

template <size_t... Indices>
std::optional<InputBinding> ReadBinding(
   const json& source, const std::string& type, float scale, std::index_sequence<Indices...>) {
   std::optional<InputBinding> result;
   const auto tryPayload = [&]<class Payload>() {
      if (type != BindingPolicy<Payload>::kTypeName) return;

      Payload data;

      if (BindingPolicy<Payload>::Read(source, data)) {
         result = InputBinding{std::move(data), scale};
      }
   };
   (tryPayload.template operator()<std::variant_alternative_t<Indices, InputBinding::Source>>(), ...);
   return result;
}

} // namespace

Vector2 InputBinding::Evaluate(IInputBackend& backend, std::uint32_t playerSlot, float deadZone) const {
   if (!std::isfinite(scale)) {
      return {};
   }

   Vector2 value = std::visit(
      [&](const auto& data) {
         return BindingPolicy<std::decay_t<decltype(data)>>::Evaluate(data, backend, playerSlot, deadZone);
      },
      source);
   value.x *= scale;
   value.y *= scale;
   return value;
}

nlohmann::json InputBinding::Serialize() const {
   json result = std::visit(
      [](const auto& data) {
         using Policy = BindingPolicy<std::decay_t<decltype(data)>>;
         json encoded = Policy::Write(data);
         encoded["type"] = Policy::kTypeName;
         return encoded;
      },
      source);
   result["scale"] = scale;
   return result;
}

std::optional<InputBinding> InputBinding::Deserialize(const nlohmann::json& data) {
   try {
      if (!data.is_object() || !data.contains("type") || !data.at("type").is_string() ||
          (data.contains("scale") && !data.at("scale").is_number())) {
         return std::nullopt;
      }

      const float scale = data.value("scale", 1.0f);

      if (!std::isfinite(scale)) {
         return std::nullopt;
      }

      return ReadBinding(
         data, data.at("type").get<std::string>(), scale, std::make_index_sequence<std::variant_size_v<Source>>{});
   } catch (const json::exception&) {
      return std::nullopt;
   }
}

std::string InputBinding::Describe() const {
   return std::visit(
      [](const auto& data) { return BindingPolicy<std::decay_t<decltype(data)>>::Describe(data); }, source);
}

void InputBinding::AppendPromptIcons(
   InputPrompt& prompt, IInputBackend& backend, std::uint32_t playerSlot, float deadZone) const {
   std::visit([&](const auto& data) {
      BindingPolicy<std::decay_t<decltype(data)>>::AppendPromptIcons(data, prompt, backend, playerSlot, deadZone);
   }, source);
}

void InputPrompt::AppendLine(const InputPrompt& line) {
   if (line.text.empty()) return;

   if (!text.empty()) {
      text += '\n';
   }

   text += line.text;
   pressed.insert(pressed.end(), line.pressed.begin(), line.pressed.end());
}

void InputPrompt::UpdateKeycapInversion(std::vector<float>& amounts, bool sameText, float deltaTime) const {
   if (!sameText) {
      amounts.clear();
   }

   amounts.resize(pressed.size());
   const float step = std::max(deltaTime, 0.0f) / kKeycapReleaseSeconds;

   // 短いタップでも押下フレームを見落とさないよう、反転は即時、通常色への復帰だけを補間する。
   for (size_t index = 0; index < pressed.size(); ++index) {
      amounts[index] = pressed[index] ? 1.0f : std::max(amounts[index] - step, 0.0f);
   }
}

InputPrompt FormatInputPrompt(InputPrompt prompt, std::string_view action) {
   if (!prompt.text.empty() && !action.empty()) {
      prompt.text += "：";
      prompt.text += action;
   }

   return prompt;
}

bool InputBinding::IsValid() const {
   return std::isfinite(scale) &&
          std::visit([](const auto& data) { return BindingPolicy<std::decay_t<decltype(data)>>::Valid(data); }, source);
}

std::vector<InputPhysicalControl> InputBinding::GetPhysicalControls() const {
   return std::visit(
      [](const auto& data) { return BindingPolicy<std::decay_t<decltype(data)>>::Controls(data); }, source);
}

std::vector<InputBindingEditPart> InputBinding::GetEditParts() const {
   return std::visit(
      [](const auto& data) { return BindingPolicy<std::decay_t<decltype(data)>>::EditParts(data); }, source);
}

bool InputBinding::SetPhysicalControl(size_t index, const InputPhysicalControl& control) {
   if (!IsKnownControl(control)) {
      return false;
   }

   return std::visit(
      [&](auto& data) { return BindingPolicy<std::decay_t<decltype(data)>>::SetControl(data, index, control); },
      source);
}

bool InputBinding::ReplacePhysicalControl(const InputPhysicalControl& target, const InputPhysicalControl& replacement) {
   if (target.type != replacement.type) {
      return false;
   }

   const auto controls = GetPhysicalControls();
   bool replaced = false;

   for (size_t index = 0; index < controls.size(); ++index) {
      if (controls[index] == target) {
         replaced = SetPhysicalControl(index, replacement) || replaced;
      }
   }

   return replaced;
}

bool InputBinding::SharesPhysicalControl(const InputBinding& other) const {
   const auto controls = GetPhysicalControls();
   const auto otherControls = other.GetPhysicalControls();
   return std::any_of(controls.begin(), controls.end(), [&otherControls](const InputPhysicalControl& control) {
      return std::find(otherControls.begin(), otherControls.end(), control) != otherControls.end();
   });
}

bool InputBinding::ContainsPhysicalControl(const InputPhysicalControl& control) const {
   const auto controls = GetPhysicalControls();
   return std::find(controls.begin(), controls.end(), control) != controls.end();
}

std::optional<InputBinding> InputBinding::Rebind(
   const InputPhysicalControl& control, std::optional<size_t> controlIndex) const {
   InputBinding result = *this;

   if (controlIndex) {
      if (control.type != InputPhysicalControl::Type::Key || !result.SetPhysicalControl(*controlIndex, control)) {
         return std::nullopt;
      }
   } else if (control.type == InputPhysicalControl::Type::Key && IsKnownControl(control)) {
      result.source = KeyInputBinding{static_cast<KeyCode>(control.value)};
   } else if (control.type == InputPhysicalControl::Type::GamepadButton && IsKnownControl(control)) {
      result.source = GamepadButtonInputBinding{static_cast<GamepadButton>(control.value)};
   } else {
      return std::nullopt;
   }

   return result.IsValid() ? std::optional{result} : std::nullopt;
}

std::optional<InputPhysicalControl> CaptureRebindControl(IInputBackend& backend, bool allowGamepad) {
   // 押下中ではなくトリガーだけを拾い、待受開始前から押されている入力を誤採用しない。
   for (const auto& [name, key] : kKnownKeys) {
      (void)name;

      if (backend.IsKeyTriggered(key)) {
         return InputPhysicalControl{InputPhysicalControl::Type::Key, static_cast<std::uint32_t>(key)};
      }
   }

   if (allowGamepad) {
      for (const auto& [name, button] : kKnownGamepadButtons) {
         (void)name;

         if (backend.IsGamepadButtonTriggered(button, 0)) {
            return InputPhysicalControl{InputPhysicalControl::Type::GamepadButton, static_cast<std::uint32_t>(button)};
         }
      }
   }

   return std::nullopt;
}

} // namespace GameEngine
