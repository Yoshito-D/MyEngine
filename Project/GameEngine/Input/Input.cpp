#include "GameEngine/pch.h"
#include "GameEngine/Input/Input.h"
#include <format>

#pragma comment(lib, "dinput8.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "xinput.lib")

namespace {
constexpr DWORD kInputEventBufferCapacity = 64;

void CheckInputResult(HRESULT result, const char* operation) {
   if (FAILED(result)) {
      Logger::Fail(std::format("{} failed: HRESULT=0x{:08X}", operation, static_cast<std::uint32_t>(result)));
   }
}

void ConfigureInputBuffer(IDirectInputDevice8* device) {
   DIPROPDWORD property{};
   property.diph.dwSize = sizeof(property);
   property.diph.dwHeaderSize = sizeof(property.diph);
   property.diph.dwHow = DIPH_DEVICE;
   property.dwData = kInputEventBufferCapacity;
   if (FAILED(device->SetProperty(DIPROP_BUFFERSIZE, &property.diph))) {
      Logger::Warning("DirectInput event buffer could not be configured");
   }
}

template <typename Apply> void ReadBufferedInput(IDirectInputDevice8* device, const Apply& apply) {
   std::array<DIDEVICEOBJECTDATA, kInputEventBufferCapacity> events{};
   DWORD count = static_cast<DWORD>(events.size());
   if (FAILED(device->GetDeviceData(sizeof(DIDEVICEOBJECTDATA), events.data(), &count, 0))) return;
   for (DWORD index = 0; index < count; ++index) {
      apply(events[index]);
   }
}

GameEngine::Vector2 NormalizeStick(SHORT x, SHORT y, float deadZone) {
   using GameEngine::Vector2;
   // 軸ごとのデッドゾーンでは斜め入力の角度が歪むため、スティック全体を円形領域として評価する。
   float normX = static_cast<float>(x) / 32767.0f;
   float normY = static_cast<float>(y) / 32767.0f;
   float length = std::sqrt(normX * normX + normY * normY);

   // ゼロ長とデッドゾーン上限では除算できないため、先に中立値を返す。
   if (!std::isfinite(deadZone) || deadZone >= 1.0f) {
      return Vector2(0.0f, 0.0f);
   }

   deadZone = std::max(0.0f, deadZone);

   if (length <= deadZone) {
      return Vector2(0.0f, 0.0f);
   }

   // デッドゾーン外の残り区間を0～1へ再マップし、境界で値が急にdeadZone分跳ねないようにする。
   float scale = (length - deadZone) / (1.0f - deadZone);
   scale = std::clamp(scale, 0.0f, 1.0f);

   return Vector2((normX / length) * scale, (normY / length) * scale);
}
}

namespace GameEngine {
Input::~Input() {
   // アプリ終了後にコントローラーが振動し続けないよう、保持している出力を明示的に停止する。
   for (uint32_t index = 0; index < std::size(gamepadConnected_); ++index) {
      if (gamepadConnected_[index]) {
         SetVibration(index, 0.0f, 0.0f);
      }
   }
}

void Input::Initialize(HINSTANCE hInstance, HWND hwnd) {
   HRESULT result = DirectInput8Create(hInstance, DIRECTINPUT_VERSION, IID_IDirectInput8,
      reinterpret_cast<void**>(directInput_.GetAddressOf()), nullptr);

   CheckInputResult(result, "DirectInput8Create");

   // キーボードデバイスの初期化
   // FOREGROUNDで非アクティブ時の入力を遮断し、NONEXCLUSIVEでOSやImGuiとの共有を許可する。
   result = directInput_->CreateDevice(GUID_SysKeyboard, &keyboard_, NULL);
   CheckInputResult(result, "Create keyboard device");

   result = keyboard_->SetDataFormat(&c_dfDIKeyboard);
   CheckInputResult(result, "Set keyboard data format");

   result = keyboard_->SetCooperativeLevel(hwnd, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE);
   CheckInputResult(result, "Set keyboard cooperative level");

   // マウスにもキーボードと同じ協調レベルを設定し、ウィンドウのフォーカス規則を統一する。
   // マウスデバイスの初期化
   result = directInput_->CreateDevice(GUID_SysMouse, &mouse_, NULL);
   CheckInputResult(result, "Create mouse device");

   result = mouse_->SetDataFormat(&c_dfDIMouse);
   CheckInputResult(result, "Set mouse data format");

   result = mouse_->SetCooperativeLevel(hwnd, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE);
   CheckInputResult(result, "Set mouse cooperative level");

   ConfigureInputBuffer(keyboard_.Get());
   ConfigureInputBuffer(mouse_.Get());
   hwnd_ = hwnd;
   Logger::Debug("DirectInput keyboard and mouse initialized");
}

void Input::Update() {
   // 全デバイスを同じフレーム境界で更新し、Pressed/Triggered/Releasedの比較元を揃える。
   KeyboardUpdate();
   MouseUpdate();
   GamepadUpdate();
}

bool Input::HasInputTrigger(uint32_t gamepadIndex, bool includeMouse) const {
   for (size_t key = 0; key < std::size(key_); ++key) {
      if ((key_[key] & kPressedStateMask) && !(prevKey_[key] & kPressedStateMask)) {
         return true;
      }
   }

   if (includeMouse) {
      for (size_t button = 0; button < std::size(mouseState_.rgbButtons); ++button) {
         if ((mouseState_.rgbButtons[button] & kPressedStateMask) &&
             !(prevMouseState_.rgbButtons[button] & kPressedStateMask)) {
            return true;
         }
      }

      if (GetMouseWheelDelta() != 0) {
         return true;
      }
   }

   if (gamepadIndex >= std::size(gamepadState_)) {
      return false;
   }

   const auto& current = gamepadState_[gamepadIndex].Gamepad;
   const auto& previous = prevGamepadState_[gamepadIndex].Gamepad;

   // デッドゾーンを越えた瞬間を拾い、入力の持ち越しやスティックの微小な揺れを除く。
   const auto stickTriggered = [](SHORT x, SHORT y, SHORT previousX, SHORT previousY, SHORT deadZone) {
      const auto radius = static_cast<float>(deadZone);
      return std::hypot(static_cast<float>(x), static_cast<float>(y)) > radius &&
             std::hypot(static_cast<float>(previousX), static_cast<float>(previousY)) <= radius;
   };

   return (current.wButtons & ~previous.wButtons) != 0 ||
          (current.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD &&
             previous.bLeftTrigger <= XINPUT_GAMEPAD_TRIGGER_THRESHOLD) ||
          (current.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD &&
             previous.bRightTrigger <= XINPUT_GAMEPAD_TRIGGER_THRESHOLD) ||
          stickTriggered(current.sThumbLX, current.sThumbLY, previous.sThumbLX, previous.sThumbLY,
             XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE) ||
          stickTriggered(current.sThumbRX, current.sThumbRY, previous.sThumbRX, previous.sThumbRY,
             XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
}

void Input::KeyboardUpdate() {
   // 読み込み前に現在値を前フレームへ退避する。Acquire/GetDeviceStateが失敗した場合は
   // クリア済み状態が残り、フォーカス喪失を「全キー解放」として安全に扱える。
   memcpy(prevKey_, key_, sizeof(key_));
   std::fill(std::begin(key_), std::end(key_), static_cast<BYTE>(0));
   keyboard_->Acquire();
   keyboard_->GetDeviceState(sizeof(key_), key_);
   // フレーム間に押して離した入力も一フレームの押下として残し、短いUI操作を取りこぼさない。
   ReadBufferedInput(keyboard_.Get(), [this](const DIDEVICEOBJECTDATA& event) {
      if (event.dwOfs < std::size(key_) && (event.dwData & kPressedStateMask) != 0) {
         key_[event.dwOfs] |= kPressedStateMask;
      }
   });
}

void Input::MouseUpdate() {
   // DIMOUSESTATEの移動量はフレーム相対値なので、毎回ゼロ初期化してから取得する。
   prevMouseState_ = mouseState_;
   ZeroMemory(&mouseState_, sizeof(mouseState_));
   mouse_->Acquire();
   mouse_->GetDeviceState(sizeof(mouseState_), &mouseState_);
   // 座標・移動量は状態取得を使い、短いクリックの押下だけをイベントキューから補う。
   ReadBufferedInput(mouse_.Get(), [this](const DIDEVICEOBJECTDATA& event) {
      if (event.dwOfs >= DIMOFS_BUTTON0 && event.dwOfs < DIMOFS_BUTTON0 + std::size(mouseState_.rgbButtons) &&
          (event.dwData & kPressedStateMask) != 0) {
         mouseState_.rgbButtons[event.dwOfs - DIMOFS_BUTTON0] |= kPressedStateMask;
      }
   });
}

void Input::GamepadUpdate() {
   // 未接続ポートもゼロ状態へ更新し、切断したフレームにReleaseエッジを生成できるようにする。
   for (uint32_t i = 0; i < XUSER_MAX_COUNT; ++i) {
      prevGamepadState_[i] = gamepadState_[i];

      XINPUT_STATE state{};
      const bool wasConnected = gamepadConnected_[i];
      const bool connected = XInputGetState(i, &state) == ERROR_SUCCESS;
      gamepadConnected_[i] = connected;
      gamepadState_[i] = connected ? state : XINPUT_STATE{};

      if (connected != wasConnected) {
         Logger::Info(std::format("Gamepad {}: {}", i + 1, connected ? "connected" : "disconnected"));
      }
   }
}

bool Input::IsKeyPressed(uint8_t key) {
   return (key_[key] & kPressedStateMask) != 0;
}

bool Input::IsKeyPressed(KeyCode key) {
   return IsKeyPressed(static_cast<uint8_t>(key));
}

bool Input::IsKeyNotPressed(uint8_t key) {
   return (key_[key] & kPressedStateMask) == 0;
}

bool Input::IsKeyNotPressed(KeyCode key) {
   return IsKeyNotPressed(static_cast<uint8_t>(key));
}

bool Input::IsKeyTriggered(uint8_t key) {
   return (key_[key] & kPressedStateMask) != 0 && (prevKey_[key] & kPressedStateMask) == 0;
}

bool Input::IsKeyTriggered(KeyCode key) {
   return IsKeyTriggered(static_cast<uint8_t>(key));
}

bool Input::IsKeyReleased(uint8_t key) {
   return (key_[key] & kPressedStateMask) == 0 && (prevKey_[key] & kPressedStateMask) != 0;
}

bool Input::IsKeyReleased(KeyCode key) {
   return IsKeyReleased(static_cast<uint8_t>(key));
}

bool Input::IsMousePressed(MouseButton button) {
   const auto index = static_cast<uint8_t>(button);
   return index < std::size(mouseState_.rgbButtons) && (mouseState_.rgbButtons[index] & kPressedStateMask) != 0;
}

bool Input::IsMouseNotPressed(MouseButton button) {
   const auto index = static_cast<uint8_t>(button);
   return index < std::size(mouseState_.rgbButtons) && !IsMousePressed(button);
}

bool Input::IsMouseTriggered(MouseButton button) {
   const auto index = static_cast<uint8_t>(button);
   return IsMousePressed(button) && (prevMouseState_.rgbButtons[index] & kPressedStateMask) == 0;
}

bool Input::IsMouseReleased(MouseButton button) {
   const auto index = static_cast<uint8_t>(button);
   return IsMouseNotPressed(button) && (prevMouseState_.rgbButtons[index] & kPressedStateMask) != 0;
}

Vector2 Input::GetMouseScreenPosition() const {
   // Win32のスクリーン座標を、この入力デバイスに関連付けたウィンドウのクライアント座標へ変換する。
   POINT pt{};
   GetCursorPos(&pt);
   ScreenToClient(hwnd_, &pt);
   return Vector2{static_cast<float>(pt.x), static_cast<float>(pt.y)};
}

Vector2 Input::GetMouseDelta() const {
   return Vector2{static_cast<float>(mouseState_.lX), static_cast<float>(mouseState_.lY)};
}

int32_t Input::GetMouseWheelDelta() const {
   return static_cast<int32_t>(mouseState_.lZ);
}

bool Input::IsGamepadConnected(uint32_t index) const {
   return index < std::size(gamepadConnected_) && gamepadConnected_[index];
}

uint32_t Input::GetConnectedGamepadCount() const {
   return static_cast<uint32_t>(std::ranges::count(gamepadConnected_, true));
}

bool Input::IsGamepadButtonPressed(WORD button, uint32_t index) const {
   return (index < XUSER_MAX_COUNT) && ((gamepadState_[index].Gamepad.wButtons & button) != 0);
}

bool Input::IsGamepadButtonPressed(GamepadButton button, uint32_t index) const {
   return IsGamepadButtonPressed(static_cast<WORD>(button), index);
}

bool Input::IsGamepadButtonNotPressed(WORD button, uint32_t index) const {
   return (index < XUSER_MAX_COUNT) && ((gamepadState_[index].Gamepad.wButtons & button) == 0);
}

bool Input::IsGamepadButtonNotPressed(GamepadButton button, uint32_t index) const {
   return IsGamepadButtonNotPressed(static_cast<WORD>(button), index);
}

bool Input::IsGamepadButtonTriggered(WORD button, uint32_t index) const {
   return (index < XUSER_MAX_COUNT) && (gamepadState_[index].Gamepad.wButtons & button) &&
          !(prevGamepadState_[index].Gamepad.wButtons & button);
}

bool Input::IsGamepadButtonTriggered(GamepadButton button, uint32_t index) const {
   return IsGamepadButtonTriggered(static_cast<WORD>(button), index);
}

bool Input::IsGamepadButtonReleased(WORD button, uint32_t index) const {
   return (index < XUSER_MAX_COUNT) && !(gamepadState_[index].Gamepad.wButtons & button) &&
          (prevGamepadState_[index].Gamepad.wButtons & button);
}

bool Input::IsGamepadButtonReleased(GamepadButton button, uint32_t index) const {
   return IsGamepadButtonReleased(static_cast<WORD>(button), index);
}

Vector2 Input::GetLeftStick(uint32_t index, float deadZone) const {
   if (index >= XUSER_MAX_COUNT) {
      return {};
   }

   const auto& pad = gamepadState_[index].Gamepad;
   return NormalizeStick(pad.sThumbLX, pad.sThumbLY, deadZone);
}

Vector2 Input::GetRightStick(uint32_t index, float deadZone) const {
   if (index >= XUSER_MAX_COUNT) {
      return {};
   }

   const auto& pad = gamepadState_[index].Gamepad;
   return NormalizeStick(pad.sThumbRX, pad.sThumbRY, deadZone);
}

float Input::GetLeftTrigger(uint32_t index, float deadZone) const {
   if (index >= 4 || !std::isfinite(deadZone) || deadZone >= 1.0f) {
      return 0.0f;
   }

   deadZone = std::max(0.0f, deadZone);

   // 8bit入力を正規化し、デッドゾーンより上の範囲を再び0～1へ広げる。
   float value = gamepadState_[index].Gamepad.bLeftTrigger / 255.0f;
   return (value < deadZone) ? 0.0f : (value - deadZone) / (1.0f - deadZone);
}

float Input::GetRightTrigger(uint32_t index, float deadZone) const {
   if (index >= 4 || !std::isfinite(deadZone) || deadZone >= 1.0f) {
      return 0.0f;
   }

   deadZone = std::max(0.0f, deadZone);
   float value = gamepadState_[index].Gamepad.bRightTrigger / 255.0f;
   return (value < deadZone) ? 0.0f : (value - deadZone) / (1.0f - deadZone);
}

void Input::SetVibration(uint32_t index, float leftMotor, float rightMotor) {
   if (index >= 4) return;

   // 範囲外のゲーム側パラメーターを先にClampし、WORDへの変換時の折り返しを防ぐ。
   // 0.0f～1.0f → 0～65535 に変換
   WORD leftValue = static_cast<WORD>(std::clamp(leftMotor, 0.0f, 1.0f) * 65535.0f);
   WORD rightValue = static_cast<WORD>(std::clamp(rightMotor, 0.0f, 1.0f) * 65535.0f);

   XINPUT_VIBRATION vibration{};
   vibration.wLeftMotorSpeed = leftValue;
   vibration.wRightMotorSpeed = rightValue;

   XInputSetState(index, &vibration);
}
}
