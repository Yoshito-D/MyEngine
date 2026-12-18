#pragma once

#include "GameEngine/Object/Object.h"
#include "GameEngine/UI/UISystem.h"
#include "GameEngine/Utility/Logger.h"
#include <format>
#include <span>
#include <string>

namespace App {

/// @brief メニューの必須要素を取得する。要素または指定コンポーネントの欠落時は画面とキーを報告して停止する。
template <typename T> T& RequireElement(GameEngine::UISystem& ui, const std::string& screenId, const std::string& key) {
   auto* object = ui.FindElement(screenId, key);
   auto* component = object ? object->GetComponent<T>() : nullptr;

   if (!component) {
      Logger::Fail(std::format("Missing {} on {} in screen {}", T::kTypeName, key, screenId), Logger::LogChannel::Game);
   }

   return *component;
}

/// @brief 選択された項目の枠を表示し、押下色と四辺の光の位置を経過時間（秒）に合わせて更新する。
void UpdateSelectionVisuals(
   GameEngine::UISystem& ui, const std::string& screenId, std::span<const char* const> keys, float deltaTime);

} // namespace App
