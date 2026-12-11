#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

namespace GameEngine {

/// @brief 保存名や表示名と値の固定された対応。
template <class T> struct NamedValue {
   const char* name; ///< 通信・保存形式または表示で使う名前。
   T value;          ///< 名前に対応する値。
};

/// @brief 名前に完全一致する値を探す。
/// @param name 検索する名前。大文字と小文字は区別する。
/// @param entries 検索する対応表。
/// @return 一致する値。一致する名前がなければ空。
template <class T, std::size_t N>
constexpr std::optional<T> FindNamedValue(std::string_view name, const NamedValue<T> (&entries)[N]) {
   for (const auto& entry : entries) {
      if (name == entry.name) {
         return entry.value;
      }
   }

   return std::nullopt;
}

/// @brief 値に対応する最初の名前を返す。
/// @param value 検索する値。
/// @param entries 検索する対応表。
/// @param fallback 一致する値がないときに返す名前。
/// @return 対応する名前、またはフォールバック名。
template <class T, std::size_t N>
constexpr const char* NameForValue(T value, const NamedValue<T> (&entries)[N], const char* fallback) {
   for (const auto& entry : entries) {
      if (value == entry.value) {
         return entry.name;
      }
   }

   return fallback;
}

/// @brief 対応表の順番で選択欄などに渡す名前の配列を作る。
/// @param entries 名前を取り出す対応表。
/// @return 対応表と同じ要素数と並びの名前の配列。
template <class T, std::size_t N>
constexpr std::array<const char*, N> NamedValueLabels(const NamedValue<T> (&entries)[N]) {
   std::array<const char*, N> names{};

   for (std::size_t index = 0; index < N; ++index) {
      names[index] = entries[index].name;
   }

   return names;
}

}
