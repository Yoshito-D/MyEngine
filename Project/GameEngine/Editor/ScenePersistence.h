#pragma once

#ifdef USE_IMGUI
#include <filesystem>
#include <nlohmann/json.hpp>

namespace GameEngine {
class Object;

/// @brief シーンを指定先へ原子的に書き込む。失敗時は例外を通知する。
void SaveSceneDocument(const std::filesystem::path& path, const nlohmann::json& data);

/// @brief 明示的に保存したコンポーネントの有効状態と個別値をディスクと再生停止用の状態へ反映する。
void SaveSceneComponent(
   const std::filesystem::path& path, nlohmann::json& snapshot, const Object& object, const std::string& componentType);
} // namespace GameEngine
#endif
