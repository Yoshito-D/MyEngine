#include "GameEngine/pch.h"
#include "GameEngine/Utility/Logger.h"
#include "GameEngine/Editor/ParameterAssetEditor.h"
#include <cstdint>
#include "GameEngine/Object/Component/UI/UITextComponent.h"
#include "GameEngine/Assets/Font/FontManager.h"
#include "GameEngine/Object/Component/Base/ComponentRegistry.h"
#include "GameEngine/Framework/EngineContext.h"
#include "GameEngine/Object/Object.h"
#include <algorithm>

#ifdef USE_IMGUI
#include "imgui.h"
#include "GameEngine/Editor/ImGui/ImGuiHelper.h"
#endif

namespace {
// シーン JSON の型名からコンポーネントを生成できるよう、起動時にファクトリーを登録する。
// 対象を UIText に限定し、互換性のないオブジェクトへエディターから追加されることを防ぐ。
const bool kRegistered = GameEngine::ComponentRegistry::GetInstance().RegisterFactory(
   GameEngine::UITextComponent::kTypeName,
   [](GameEngine::Object& object) -> GameEngine::IObjectComponent* {
      return object.AddComponent<GameEngine::UITextComponent>();
   },
   GameEngine::UITextComponent::kDisplayName, GameEngine::ToObjectTypeMask(GameEngine::ObjectType::UIText));

const char* ToAnchorName(GameEngine::UIAnchor anchor) {
   // 列挙値そのものではなく意味のある文字列で保存し、JSON の可読性と値追加時の互換性を保つ。
   static constexpr const char* kNames[] = {"TopLeft", "TopCenter", "TopRight", "MiddleLeft", "MiddleCenter",
      "MiddleRight", "BottomLeft", "BottomCenter", "BottomRight"};
   const size_t index = static_cast<size_t>(anchor);
   return index < std::size(kNames) ? kNames[index] : kNames[0];
}

GameEngine::UIAnchor ParseAnchor(const nlohmann::json& value) {
   if (!value.is_string()) {
      Logger::Fail("Invalid screenAnchor value: " + value.dump());
   }

   const std::string name = value.get<std::string>();

   for (std::int32_t index = 0; index <= static_cast<std::int32_t>(GameEngine::UIAnchor::BottomRight); ++index) {
      const auto anchor = static_cast<GameEngine::UIAnchor>(index);

      if (name == ToAnchorName(anchor)) {
         return anchor;
      }
   }

   Logger::Fail("Invalid screenAnchor value: " + value.dump());
}

const char* ToAlignmentName(GameEngine::TextHorizontalAlignment alignment) {
   switch (alignment) {
      case GameEngine::TextHorizontalAlignment::Center:
         return "Center";
      case GameEngine::TextHorizontalAlignment::Right:
         return "Right";
      case GameEngine::TextHorizontalAlignment::Left:
      default:
         return "Left";
   }
}

GameEngine::TextHorizontalAlignment ParseAlignment(
   const nlohmann::json& value) {
   if (!value.is_string()) {
      Logger::Fail("Invalid horizontalAlignment value: " + value.dump());
   }

   const std::string name = value.get<std::string>();

   if (name == "Center") {
      return GameEngine::TextHorizontalAlignment::Center;
   }

   if (name == "Right") {
      return GameEngine::TextHorizontalAlignment::Right;
   }

   if (name == "Left") {
      return GameEngine::TextHorizontalAlignment::Left;
   }

   Logger::Fail("Invalid horizontalAlignment value: " + value.dump());
}
}

namespace GameEngine {

const char* UITextComponent::GetTypeName() const {
   return kTypeName;
}

void UITextComponent::SetText(std::string text) {
   keycapInversion_.clear();

   if (text_ == text) return;

   text_ = std::move(text);

   // レイアウトの作り直しとは別に版数も進め、タイプライター等が本文変更だけを検出できるようにする。
   ++textRevision_;
   InvalidateLayout();
}

void UITextComponent::SetText(std::u8string_view text) {
   // エンジン内部の本文は UTF-8 バイト列を std::string で保持する。
   // ここでは文字コード変換を行わず、char8_t の所有権だけを通常文字列へコピーする。
   SetText(std::string(reinterpret_cast<const char*>(text.data()), text.size()));
}

void UITextComponent::SetInputPrompt(InputPrompt prompt) {
   const bool sameText = text_ == prompt.text;

   if (!sameText) {
      SetText(std::move(prompt.text));
   }

   // 配色だけが動くフレームは、文字配置のキャッシュと本文の版数を保つ。
   prompt.UpdateKeycapInversion(keycapInversion_, sameText, EngineContext::GetUnscaledDeltaTime());
}

void UITextComponent::SetStyle(const TextStyle& style) {
   // 0 サイズや非正の行間はグリフ配置を成立させないため、外部入力の入口で安全域へ補正する。
   // アルファ値も描画側のブレンド計算が想定する正規化範囲に限定する。
   TextStyle sanitizedStyle = style;
   sanitizedStyle.fontSize = std::max(sanitizedStyle.fontSize, 1u);
   sanitizedStyle.lineSpacing = std::max(sanitizedStyle.lineSpacing, 0.1f);
   sanitizedStyle.color.w = std::clamp(sanitizedStyle.color.w, 0.0f, 1.0f);

   // 色・アンカー・描画順は既存のグリフ形状を再利用できる。
   // フォント選択や折り返し条件など、字形配置へ影響する項目だけでキャッシュを無効化する。
   const bool layoutChanged = style_.fontId != sanitizedStyle.fontId || style_.fontSize != sanitizedStyle.fontSize ||
                              style_.horizontalAlignment != sanitizedStyle.horizontalAlignment ||
                              style_.maxWidth != sanitizedStyle.maxWidth ||
                              style_.lineSpacing != sanitizedStyle.lineSpacing;
   style_ = std::move(sanitizedStyle);

   if (layoutChanged) {
      InvalidateLayout();
   }
}

void UITextComponent::SetFontId(std::string fontId) {
   if (style_.fontId == fontId) return;

   style_.fontId = std::move(fontId);
   InvalidateLayout();
}

void UITextComponent::SetFontSize(uint32_t fontSize) {
   fontSize = (std::max)(fontSize, 1u);

   if (style_.fontSize == fontSize) return;

   style_.fontSize = fontSize;
   InvalidateLayout();
}

void UITextComponent::SetColor(const Vector4& color) {
   style_.color = color;
   style_.color.w = (std::clamp)(style_.color.w, 0.0f, 1.0f);
}

void UITextComponent::SetOpacity(float opacity) {
   style_.color.w = (std::clamp)(opacity, 0.0f, 1.0f);
}

const TextLayoutResult& UITextComponent::GetLayout(FontManager& fontManager) const {
   // フォントが文字設定後に登録された場合も、空キャッシュを固定しない。
   if (layoutDirty_ || layoutFontRevision_ != fontManager.GetRevision() ||
       (!text_.empty() && cachedLayout_.glyphs.empty())) {
      cachedLayout_ = fontManager.LayoutText(text_, style_);
      layoutFontRevision_ = fontManager.GetRevision();
      layoutDirty_ = false;
   }

   return cachedLayout_;
}

nlohmann::json UITextComponent::Serialize() const {
   return nlohmann::json{{"text", text_}, {"fontId", style_.fontId}, {"fontSize", style_.fontSize},
      {"color", {style_.color.x, style_.color.y, style_.color.z, style_.color.w}},
      {"screenAnchor", ToAnchorName(style_.screenAnchor)}, {"pivot", {style_.pivot.x, style_.pivot.y}},
      {"horizontalAlignment", ToAlignmentName(style_.horizontalAlignment)}, {"maxWidth", style_.maxWidth},
      {"lineSpacing", style_.lineSpacing}, {"sortingOrder", style_.sortingOrder}};
}

nlohmann::json UITextComponent::GetSharedParameters() const {
   return ExtractSharedParameters({"screenAnchor", "pivot", "sortingOrder"});
}

void UITextComponent::Deserialize(const nlohmann::json& data) {
   ReadParameters(data, true);
}

void UITextComponent::ApplySharedParameters(const nlohmann::json& data) {
   ReadParameters(data, false);
}

void UITextComponent::ReadParameters(const nlohmann::json& data, [[maybe_unused]] bool initializeRuntime) {
   // 欠落キーは現在値を残す部分更新として扱い、古いシーンや最小設定の JSON も読み込めるようにする。
   // 最後に SetStyle を一度だけ通すことで、値の補正とレイアウト無効化判定を通常更新と共通化する。
   TextStyle style = style_;

   if (data.contains("text") && data.at("text").is_string()) {
      SetText(data.at("text").get<std::string>());
   }

   if (data.contains("fontId") && data.at("fontId").is_string()) {
      style.fontId = data.at("fontId").get<std::string>();
   }

   if (data.contains("fontSize") && data.at("fontSize").is_number_unsigned()) {
      style.fontSize = data.at("fontSize").get<uint32_t>();
   }

   if (data.contains("color") && data.at("color").is_array() && data.at("color").size() >= 4) {
      const auto& color = data.at("color");
      style.color = {color[0].get<float>(), color[1].get<float>(), color[2].get<float>(), color[3].get<float>()};
   }

   if (data.contains("screenAnchor")) {
      style.screenAnchor = ParseAnchor(data.at("screenAnchor"));
   }

   if (data.contains("pivot") && data.at("pivot").is_array() && data.at("pivot").size() >= 2) {
      const auto& pivot = data.at("pivot");
      style.pivot = {pivot[0].get<float>(), pivot[1].get<float>()};
   }

   if (data.contains("horizontalAlignment")) {
      style.horizontalAlignment = ParseAlignment(data.at("horizontalAlignment"));
   }

   if (data.contains("maxWidth") && data.at("maxWidth").is_number()) {
      style.maxWidth = data.at("maxWidth").get<float>();
   }

   if (data.contains("lineSpacing") && data.at("lineSpacing").is_number()) {
      style.lineSpacing = data.at("lineSpacing").get<float>();
   }

   if (data.contains("sortingOrder") && data.at("sortingOrder").is_number_integer()) {
      style.sortingOrder = data.at("sortingOrder").get<int32_t>();
   }

   SetStyle(style);
}

void UITextComponent::InvalidateLayout() {
   layoutDirty_ = true;
}

#ifdef USE_IMGUI
void UITextComponent::DrawInspector() {
   const std::string header = MakeObjectComponentHeaderLabel(GetTypeName());

   if (!GameEngine::DrawParameterInspectorHeader(header.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) return;

   // 複数ウィジェットの編集結果を一時値へ集約し、フレーム末尾に一括適用する。
   // これにより、途中状態ごとにレイアウトキャッシュを何度も破棄せずに済む。
   TextStyle editedStyle = style_;
   std::string editedText = text_;

   if (ImGuiHelper::DrawMultilineText(ImGuiHelper::Localize({"テキスト", "Text"}), editedText, 4096)) {
      SetText(std::move(editedText));
   }

   const auto fontIds = EngineContext::GetFontIds();
   const char* preview = editedStyle.fontId.empty() ? "<none>" : editedStyle.fontId.c_str();

   if (ImGui::BeginCombo(ImGuiHelper::Localize({"フォント", "Font"}), preview)) {
      for (const std::string& fontId : fontIds) {
         const bool selected = fontId == editedStyle.fontId;

         if (ImGui::Selectable(fontId.c_str(), selected)) {
            editedStyle.fontId = fontId;
         }

         if (selected) {
            ImGui::SetItemDefaultFocus();
         }
      }

      ImGui::EndCombo();
   }

   std::int32_t fontSize = static_cast<std::int32_t>(editedStyle.fontSize);
   ImGui::DragInt(ImGuiHelper::Localize({"文字サイズ", "Font Size"}), &fontSize, 1.0f, 1, 512);
   editedStyle.fontSize = static_cast<uint32_t>(std::max(fontSize, 1));
   ImGui::ColorEdit4(ImGuiHelper::Localize({"文字色", "Color"}), &editedStyle.color.x);
   ImGui::DragFloat2(ImGuiHelper::Localize({"ピボット", "Pivot"}), &editedStyle.pivot.x, 0.01f, 0.0f, 1.0f);
   ImGui::DragFloat(ImGuiHelper::Localize({"最大幅", "Max Width"}), &editedStyle.maxWidth, 1.0f, 0.0f, 10000.0f);
   ImGui::DragFloat(ImGuiHelper::Localize({"行間", "Line Spacing"}), &editedStyle.lineSpacing, 0.01f, 0.1f, 10.0f);
   ImGui::DragInt(ImGuiHelper::Localize({"描画順", "Sorting Order"}), &editedStyle.sortingOrder);

   const char* anchorNames[] = {"Top Left", "Top Center", "Top Right", "Middle Left", "Middle Center", "Middle Right",
      "Bottom Left", "Bottom Center", "Bottom Right"};
   std::int32_t anchorIndex = static_cast<std::int32_t>(editedStyle.screenAnchor);

   if (ImGui::Combo(ImGuiHelper::Localize({"画面アンカー", "Screen Anchor"}), &anchorIndex, anchorNames,
          static_cast<std::int32_t>(std::size(anchorNames)))) {
      editedStyle.screenAnchor = static_cast<UIAnchor>(anchorIndex);
   }

   const char* alignmentNames[] = {"Left", "Center", "Right"};
   std::int32_t alignmentIndex = static_cast<std::int32_t>(editedStyle.horizontalAlignment);

   if (ImGui::Combo(ImGuiHelper::Localize({"水平揃え", "Horizontal Alignment"}), &alignmentIndex, alignmentNames, 3)) {
      editedStyle.horizontalAlignment = static_cast<TextHorizontalAlignment>(alignmentIndex);
   }

   SetStyle(editedStyle);
   ImGui::Spacing();
}
#endif

} // namespace GameEngine
