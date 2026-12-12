#include "GameEngine/pch.h"
#include "GameEngine/Input/Input.h"
#include "GameEngine/UI/UIInputReader.h"
#include "GameEngine/UI/UISystem.h"
#include "GameEngine/Input/InputActionService.h"
#include "GameEngine/Window/Window.h"
#ifdef USE_IMGUI
#include "GameEngine/Editor/Renderer/RendererEditorController.h"
#endif

namespace GameEngine {
UIInputFrame UIInputReader::Read(Input& input, const InputActionService& actions, Window& window,
   Vector2 uiViewportSize, bool mouseEnabled, [[maybe_unused]] const RendererEditorController* editor) {
   UIInputFrame frame;
   frame.gamepadConnected = input.GetConnectedGamepadCount() != 0;
   Vector2 origin{};
   Vector2 size{};
   bool focused = false;
   bool clientCoordinates = false;

#ifdef USE_IMGUI
   if (editor && editor->UsesDockedView()) {
      const auto& view = editor->GetGameView();
      origin = view.origin;
      size = view.size;
      focused = view.focused;
      clientCoordinates = view.clientCoordinates;
   } else
#endif
   {
      const auto hwnd = window.GetHwnd();
      RECT rectangle{};
      GetClientRect(hwnd, &rectangle);
      POINT screenOrigin{};
      ClientToScreen(hwnd, &screenOrigin);
      origin = {static_cast<float>(screenOrigin.x), static_cast<float>(screenOrigin.y)};
      size = {static_cast<float>(rectangle.right), static_cast<float>(rectangle.bottom)};
      focused = hwnd && GetForegroundWindow() == hwnd;
   }

   DWORD foregroundProcess = 0;
   GetWindowThreadProcessId(GetForegroundWindow(), &foregroundProcess);
   frame.active = foregroundProcess == GetCurrentProcessId() && focused && size.x > 0.0f && size.y > 0.0f;

   // 無効時はポインターの全フィールドを空に保ち、ホバーによるフォーカス移動や方向入力の遮断も防ぐ。
   if (mouseEnabled) {
      POINT pointer{};
      GetCursorPos(&pointer);
      // Viewports無効時のImGui座標はクライアント座標であり、デスクトップ座標を直接引かない。
      if (clientCoordinates) {
         const auto client = input.GetMouseScreenPosition();
         pointer = {static_cast<LONG>(client.x), static_cast<LONG>(client.y)};
      }
      const Vector2 local{static_cast<float>(pointer.x) - origin.x, static_cast<float>(pointer.y) - origin.y};
      frame.pointerInside = frame.active && local.x >= 0.0f && local.y >= 0.0f && local.x < size.x && local.y < size.y;

      if (frame.active) {
         frame.pointer = {local.x * uiViewportSize.x / size.x, local.y * uiViewportSize.y / size.y};
      }

      frame.pointerMoved = frame.pointer.x != previousUIPointer_.x || frame.pointer.y != previousUIPointer_.y;
      previousUIPointer_ = frame.pointer;
      frame.pointerDown = input.IsMousePressed(MouseButton::Left);
      frame.pointerPressed = input.IsMouseTriggered(MouseButton::Left);
      frame.pointerReleased = input.IsMouseReleased(MouseButton::Left);
   }

   frame.confirm = actions.GetActionState("UI", "UI.Confirm").triggered;
   frame.cancel = actions.GetActionState("UI", "UI.Cancel").triggered;
   frame.vertical = actions.GetActionState("UI", "UI.Navigate").value.x;
   frame.horizontal = actions.GetActionState("UI", "UI.NavigateHorizontal").value.x;
   const bool tab = input.IsKeyTriggered(KeyCode::Tab);
   const bool shift = input.IsKeyPressed(KeyCode::LeftShift) || input.IsKeyPressed(KeyCode::RightShift);
   frame.next = tab && !shift;
   frame.previous = tab && shift;
   return frame;
}
} // namespace GameEngine
