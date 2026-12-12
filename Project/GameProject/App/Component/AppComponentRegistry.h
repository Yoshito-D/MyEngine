#pragma once

namespace GameEngine {
class ComponentRegistry;
}

namespace App {
/// @brief ゲーム固有の生成関数と接続可能なオブジェクト種別を起動時に登録する。
void RegisterAppComponents(GameEngine::ComponentRegistry& registry);
}
