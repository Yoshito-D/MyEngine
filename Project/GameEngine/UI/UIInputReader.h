#pragma once

#include "GameEngine/Math/MathUtils.h"

namespace GameEngine {
class Input;
class InputActionService;
class Window;
class RendererEditorController;
struct UIInputFrame;

/// @brief ウィンドウとゲームビューの座標・フォーカスを UI の入力に変換する。
class UIInputReader {
public:
   /// @brief 現在の表示領域を基準に、ポインターと操作割り当てを一度読み取る。
   UIInputFrame Read(Input& input, const InputActionService& actions, Window& window, Vector2 uiViewportSize,
      bool mouseEnabled, const RendererEditorController* editor);

private:
   Vector2 previousUIPointer_{}; ///< 前フレームのUI論理座標でのポインター位置。
};
}
