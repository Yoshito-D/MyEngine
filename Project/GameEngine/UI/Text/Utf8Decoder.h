#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace GameEngine {

/// @brief 操作案内のインラインキーキャップを開始する内部書式。画面には描画しない。
constexpr char kInlineKeycapBegin = '\x1e';

/// @brief ゲームパッドのボタンを単円で囲むインライン書式。
constexpr char kInlineGamepadButtonBegin = '\x1c';

/// @brief ゲームパッドのスティックを二重円で囲むインライン書式。
constexpr char kInlineGamepadStickBegin = '\x1d';

/// @brief スティックの二重円の右側に方向を示す矢印を並べるインライン書式。
constexpr char kInlineDirectionalStickBegin = '\x1b';

/// @brief 左肩ボタンを横長の輪郭で囲むインライン書式。
constexpr char kInlineLeftShoulderBegin = '\x19';

/// @brief 右肩ボタンを横長の輪郭で囲むインライン書式。
constexpr char kInlineRightShoulderBegin = '\x1a';

/// @brief キー・ボタン・スティックのいずれかの開始記号かを返す。
constexpr bool IsInlineKeycapBegin(char32_t codePoint) {
   return codePoint == kInlineKeycapBegin || codePoint == kInlineGamepadButtonBegin ||
          codePoint == kInlineGamepadStickBegin || codePoint == kInlineDirectionalStickBegin ||
          codePoint == kInlineLeftShoulderBegin || codePoint == kInlineRightShoulderBegin;
}

/// @brief 操作案内のインラインキーキャップを終了する内部書式。画面には描画しない。
constexpr char kInlineKeycapEnd = '\x1f';

/// @brief UTF-8文字列をUnicodeコードポイント列へ変換する
/// @param text UTF-8文字列
/// @return 不正なシーケンスをU+FFFDへ置換したコードポイント列
std::vector<char32_t> DecodeUtf8(std::string_view text);

/// @brief UI上で文字送りの対象になるコードポイント数を数える
/// @param text UTF-8文字列
/// @return 改行コードとインライン書式を除いたコードポイント数
size_t CountRenderableCodePoints(std::string_view text);

} // namespace GameEngine
