#pragma once

#ifdef USE_IMGUI

namespace GameEngine {

/// @brief 編集画面を持つコンポーネントだけが実装するInspector表示機能。
class IEditorInspectable {
public:
   /// @brief 派生するInspector実装を安全に破棄する。
   virtual ~IEditorInspectable() = default;

   /// @brief 対象の現在値を表示し、ユーザーが編集した値を反映する。
   virtual void DrawInspector() = 0;
};

} // namespace GameEngine

#endif
