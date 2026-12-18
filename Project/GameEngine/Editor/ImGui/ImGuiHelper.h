#pragma once

#include <cstdint>
#include "GameEngine/Math/VectorMath.h"

#ifdef USE_IMGUI

#include "imgui.h"
#include <cstddef>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace GameEngine {
namespace ImGuiHelper {

/// @brief プロパティUIで使用する既定のラベル列幅
constexpr float kDefaultColumnWidth = 120.0f;

/// @brief 1行テキスト入力で確保する既定のバイト数
constexpr size_t kDefaultTextBufferSize = 256;

/// @brief 複数行テキスト入力で確保する既定のバイト数
constexpr size_t kDefaultMultilineTextBufferSize = 1024;

/// @brief パス入力で確保する既定のバイト数
constexpr size_t kDefaultPathBufferSize = 512;

/// @brief 複数行テキスト入力欄の既定高さ
constexpr float kDefaultMultilineTextHeight = 80.0f;

/// @brief 利用可能な横幅全体を使うことを表すImGui幅指定
constexpr float kFillAvailableWidth = -1.0f;

namespace Detail {
/// @brief ベクトル入力の1軸分の値とボタン表示設定。
struct VectorComponent {
   const char* label;   ///< 編集するベクトル軸を示すボタンラベル。
   float* value;        ///< 編集対象となるベクトル成分への非所有参照。
   float resetValue;    ///< 軸ボタンで初期化する値。
   ImVec4 buttonColor;  ///< 通常状態の軸ボタンの色。
   ImVec4 hoveredColor; ///< カーソルが重なった軸ボタンの色。
   ImVec4 activeColor;  ///< 操作中の軸ボタンの色。
};
} // namespace Detail

// 言語・ローカライズ --------------------------------------------------------
enum class EditorLanguage {
   Japanese,
   English
};

struct LocalizedText {
   const char* japanese = ""; ///< 日本語を選択しているときに表示する文字列。
   const char* english = "";  ///< 英語を選択しているときに表示する文字列。
};

void SetLanguage(EditorLanguage language);
EditorLanguage GetLanguage();
const char* Localize(const LocalizedText& text);
const char* LanguageDisplayName(EditorLanguage language);

// 角度変換 -------------------------------------------------------------------
float RadiansToDegrees(float radians);
float DegreesToRadians(float degrees);
Vector3 RadiansToDegrees(const Vector3& radians);
Vector3 DegreesToRadians(const Vector3& degrees);

// 小さなUI補助 ----------------------------------------------------------------
/// @brief シーン編集パネルを開始し、遷移中もドッキング位置を維持する。
/// @param label 固定IDを含むウィンドウ名。
/// @param open 閉じるボタンに連動する表示状態。省略時は閉じるボタンを表示しない。
/// @return パネルの内容を描画できる場合はtrue。戻り値にかかわらずImGui::Endを呼ぶ。
bool BeginScenePanel(const char* label, bool* open = nullptr);

void HelpMarker(const char* desc);
void Tooltip(const char* desc);
void TextWithHelp(const std::string& text, const char* helpText);

/// @brief 画像付きフォルダーノードを描き、通常の開閉状態をImGuiへ任せる。
/// @param label 表示するフォルダー名。呼び出し側で安定IDをPushIDする。
/// @param selected 現在のフォルダーとして選択表示する場合true。
/// @param revealAncestor 明示的な移動先の祖先を今回だけ開く場合true。
/// @param icon フォルダー画像。未解決ならラベルだけ描く。
/// @return 開いている場合true。呼び出し側で子を描画しTreePopする。
bool DrawFolderTreeNode(const char* label, bool selected, bool revealAncestor, ImTextureRef icon);

// Inspectorセクション --------------------------------------------------------
bool BeginSection(const std::string& label, bool defaultOpen = true);
void EndSection();

// 基本プロパティ操作 ----------------------------------------------------------
bool DrawButton(const std::string& label, const std::string& buttonLabel, float columnWidth = kDefaultColumnWidth);
bool DrawCheckbox(const std::string& label, bool& value, float columnWidth = kDefaultColumnWidth);
bool DrawIntControl(const std::string& label, std::int32_t& value, std::int32_t resetValue = 0,
   float columnWidth = kDefaultColumnWidth, float speed = 1.0f, std::int32_t minValue = 0, std::int32_t maxValue = 0);

// 数値・ベクトル操作 ----------------------------------------------------------
// Unity風に、ラベル列と入力列を分けて、小さなリセットボタンを入力の横に置きます。
bool DrawFloatControl(const std::string& label, float& value, float resetValue = 0.0f,
   float columnWidth = kDefaultColumnWidth, float speed = 0.1f, float minValue = 0.0f, float maxValue = 0.0f,
   const char* format = "%.2f");

bool DrawSliderFloat(const std::string& label, float& value, float minValue, float maxValue,
   float columnWidth = kDefaultColumnWidth, const char* format = "%.2f");

bool DrawRangeFloat(const std::string& label, float& minValue, float& maxValue, float limitMin, float limitMax,
   float columnWidth = kDefaultColumnWidth, float speed = 0.1f, const char* format = "%.2f");

bool DrawVec2Control(const std::string& label, Vector2& values, float resetValue = 0.0f,
   float columnWidth = kDefaultColumnWidth, float speed = 0.1f, float minValue = 0.0f, float maxValue = 0.0f,
   const char* format = "%.2f");

bool DrawVec3Control(const std::string& label, Vector3& values, float resetValue = 0.0f,
   float columnWidth = kDefaultColumnWidth, float speed = 0.1f, float minValue = 0.0f, float maxValue = 0.0f,
   const char* format = "%.2f");

bool DrawVec4Control(const std::string& label, Vector4& values, float resetValue = 0.0f,
   float columnWidth = kDefaultColumnWidth, float speed = 0.1f, float minValue = 0.0f, float maxValue = 0.0f,
   const char* format = "%.2f");

bool DrawQuaternionControl(const std::string& label, Quaternion& value, float columnWidth = kDefaultColumnWidth,
   float speed = 0.01f, bool normalizeOnEdit = true);

/// @brief rad基準の角度・角速度をdegree基準で表示・編集し、変更時だけradへ戻す。
/// @param label deg・deg/sなど表示単位を含むラベル。
/// @param radians 内部値（radまたはrad/s）。
/// @param speedDegrees ドラッグ感度（degまたはdeg/s）。
/// @param minDegrees 編集下限。maxDegreesと同じ場合は制限しない。
/// @param maxDegrees 編集上限。
/// @param format degree値の表示書式。
/// @return 値を変更した場合はtrue。
bool DragRadiansAsDegrees(const char* label, float& radians, float speedDegrees = 0.1f, float minDegrees = 0.0f,
   float maxDegrees = 0.0f, const char* format = "%.2f");

bool DrawEulerDegreesControl(const std::string& label, Vector3& eulerRadians, float resetDegrees = 0.0f,
   float columnWidth = kDefaultColumnWidth, float speedDegrees = 0.1f, float minDegrees = 0.0f, float maxDegrees = 0.0f,
   const char* format = "%.1f");

bool DrawQuaternionAsEulerDegrees(const std::string& label, Quaternion& value, float columnWidth = kDefaultColumnWidth,
   float speedDegrees = 0.1f, float minDegrees = 0.0f, float maxDegrees = 0.0f, const char* format = "%.1f");

/// @brief トランスフォームを編集する。回転はdegreeで表示し、内部の姿勢はQuaternionで保持する。
bool DrawTransformControl(const std::string& label, Transform& transform, float columnWidth = kDefaultColumnWidth);

// テキスト操作 ----------------------------------------------------------------
bool InputString(const std::string& label, std::string& text, size_t bufferSize = kDefaultTextBufferSize);
bool DrawInputString(const std::string& label, std::string& text, size_t bufferSize = kDefaultTextBufferSize,
   float columnWidth = kDefaultColumnWidth);
bool DrawMultilineText(const std::string& label, std::string& text, size_t bufferSize = kDefaultMultilineTextBufferSize,
   float columnWidth = kDefaultColumnWidth, float height = kDefaultMultilineTextHeight);

// ドロップダウン・列挙値操作 --------------------------------------------------
bool DrawCombo(const std::string& label, std::int32_t& currentIndex, const std::vector<std::string>& items,
   float columnWidth = kDefaultColumnWidth);
bool DrawCombo(const std::string& label, std::int32_t& currentIndex, const std::vector<const char*>& items,
   float columnWidth = kDefaultColumnWidth);
bool DrawLanguageCombo(const std::string& label, EditorLanguage& language, float columnWidth = kDefaultColumnWidth);

// 色操作 ----------------------------------------------------------------------
bool DrawColorEdit3(const std::string& label, Vector3& color, float columnWidth = kDefaultColumnWidth);
bool DrawColorEdit4(const std::string& label, Vector4& color, float columnWidth = kDefaultColumnWidth);

// 検索・参照操作 --------------------------------------------------------------
bool DrawSearchBox(std::string& filterText, const char* hint = "Search...", float width = kFillAvailableWidth,
   size_t bufferSize = kDefaultTextBufferSize);
bool DrawReadOnlyText(const std::string& label, const std::string& text, float columnWidth = kDefaultColumnWidth);
bool DrawPathControl(const std::string& label, std::string& path, size_t bufferSize = kDefaultPathBufferSize,
   float columnWidth = kDefaultColumnWidth, bool showClearButton = true);

bool AcceptStringDragDrop(const char* payloadType, std::string& value);

template <typename Enum>
bool DrawEnumCombo(const std::string& label, Enum& value, const std::vector<std::pair<Enum, std::string>>& items,
   float columnWidth = kDefaultColumnWidth) {
   static_assert(std::is_enum_v<Enum>, "DrawEnumCombo requires an enum type.");

   if (items.empty()) {
      return false;
   }

   std::vector<std::string> labels;
   labels.reserve(items.size());

   std::int32_t currentIndex = 0;

   for (std::int32_t i = 0; i < static_cast<std::int32_t>(items.size()); ++i) {
      labels.emplace_back(items[i].second);

      if (items[i].first == value) {
         currentIndex = i;
      }
   }

   if (!DrawCombo(label, currentIndex, labels, columnWidth)) {
      return false;
   }

   value = items[currentIndex].first;
   return true;
}

template <typename Enum>
bool DrawLocalizedEnumCombo(const std::string& label, Enum& value,
   const std::vector<std::pair<Enum, LocalizedText>>& items, float columnWidth = kDefaultColumnWidth) {
   static_assert(std::is_enum_v<Enum>, "DrawLocalizedEnumCombo requires an enum type.");

   if (items.empty()) {
      return false;
   }

   std::vector<std::pair<Enum, std::string>> localizedItems;
   localizedItems.reserve(items.size());

   for (const auto& item : items) {
      localizedItems.emplace_back(item.first, Localize(item.second));
   }

   return DrawEnumCombo(label, value, localizedItems, columnWidth);
}
}
}
#endif
