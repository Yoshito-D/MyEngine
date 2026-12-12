#pragma once

#include "GameEngine/Utility/JsonValue.h"
#include "GameEngine/Utility/Logger.h"
#include <cmath>
#include <cstddef>
#include <string>

namespace App {

/// @brief 保存キーと調整値の対応。範囲制限や項目間の制約は各コンポーネントで扱う。
template <typename Settings> struct FloatSetting {
   const char* key;          ///< 保存用のJSONキー。
   float Settings::* member; ///< 設定構造体内の対応する値。
};

/// @brief 指定された調整値だけをJSONへ書き出す。実行中の補間履歴は含めない。
template <typename Settings, size_t N>
nlohmann::json WriteFloatSettings(const Settings& settings, const FloatSetting<Settings> (&fields)[N]) {
   auto data = nlohmann::json::object();

   for (const auto& field : fields) {
      data[field.key] = settings.*field.member;
   }

   return data;
}

/// @brief 部分更新用の設定を組み立てる。全項目の読み込みが成功するまで適用先を変更しない。
template <typename Settings, size_t N>
Settings ReadFloatSettings(const nlohmann::json& data, Settings settings, const FloatSetting<Settings> (&fields)[N]) {
   for (const auto& field : fields) {
      auto& value = settings.*field.member;
      value = GameEngine::JsonValue::ReadFloat(data, field.key, value);
   }

   return settings;
}

/// @brief エディターやコードから直接指定された非有限値も、補間処理に渡す前に拒否する。
template <typename Settings, size_t N>
void ValidateFloatSettings(const char* component, const Settings& settings, const FloatSetting<Settings> (&fields)[N]) {
   for (const auto& field : fields) {
      if (!std::isfinite(settings.*field.member)) {
         Logger::Fail(std::string(component) + "." + field.key + " must be finite", Logger::LogChannel::Game);
      }
   }
}

} // namespace App
