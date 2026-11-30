#pragma once

#ifdef USE_IMGUI
#include <string>

namespace GameEngine {

class Object;

/// @brief Inspectorで対象コンポーネントに対して要求された操作。
struct ComponentInspectorAction {
   std::string removedTypeName; ///< 外すコンポーネント型名。
   std::string savedTypeName;   ///< プレイ中の値を保存するコンポーネント型名。
};

/// @brief 対象の各コンポーネントを表示し、保存・削除の要求を呼び出し側に返す。
ComponentInspectorAction DrawObjectComponentInspector(Object& object, bool canSaveComponent);

} // namespace GameEngine

#endif
