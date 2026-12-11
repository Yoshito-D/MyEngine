#include "GameEngine/pch.h"
#include "GameEngine/UI/Text/TextLayout.h"
#include "GameEngine/UI/Text/Utf8Decoder.h"
#include "GameEngine/Assets/Font/FontManager.h"
#include "GameEngine/Utility/Logger.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <span>

namespace GameEngine {
namespace {
constexpr std::u32string_view kProhibitedLineStart =
   U"、。，．・：；？！…‥ーゝゞヽヾ々ぁぃぅぇぉっゃゅょゎァィゥェォッャュョヮ）］｝〉》」』】〕〗〙〛”’％,.:;?!)]}%";
constexpr std::u32string_view kProhibitedLineEnd = U"（［｛〈《「『【〔〖〘〚“‘([{";
constexpr float kKeycapHorizontalPaddingEm = 0.24f;
constexpr float kKeycapVerticalPaddingEm = 0.12f;
constexpr float kButtonLabelDiameterRatio = 0.86f; ///< 単円の輪郭の内側に収まる文字の対角線の最大比。
constexpr float kStickLabelDiameterRatio = 0.60f;  ///< 二重円の内側に収まる文字の対角線の最大比。
constexpr float kShoulderHeightRatio = 0.62f;     ///< 行高に対する肩ボタンの高さ。
constexpr float kShoulderAspectRatio = 2.3f;      ///< 肩ボタンの高さに対する横幅。
constexpr Vector2 kShoulderLabelRatio{0.82f, 0.70f}; ///< 肩ボタンの輪郭内に収まる文字の幅と高さの最大比。

TextAtlasType GetKeycapType(char32_t codePoint) {
   switch (codePoint) {
      case kInlineGamepadStickBegin:
      case kInlineDirectionalStickBegin:
         return TextAtlasType::GamepadStick;
      case kInlineGamepadButtonBegin:
         return TextAtlasType::GamepadButton;
      case kInlineLeftShoulderBegin:
         return TextAtlasType::LeftShoulder;
      case kInlineRightShoulderBegin:
         return TextAtlasType::RightShoulder;
      default:
         return TextAtlasType::Keycap;
   }
}

bool IsShoulderKeycap(TextAtlasType type) {
   return type == TextAtlasType::LeftShoulder || type == TextAtlasType::RightShoulder;
}

void FitKeycapLabel(std::span<GlyphPlacement> glyphs, Vector2 keycapSize, Vector2 center, TextAtlasType type) {
   Vector2 topLeft = glyphs.front().position;
   Vector2 bottomRight = topLeft + glyphs.front().glyph.bitmapSize;

   // 送り幅ではなく文字の描画領域の中心を使い、幅の違うL・RやLB・RBをアイコンの中央にそろえる。
   for (const auto& placement : glyphs) {
      const auto end = placement.position + placement.glyph.bitmapSize;
      topLeft.x = std::min(topLeft.x, placement.position.x);
      topLeft.y = std::min(topLeft.y, placement.position.y);
      bottomRight.x = std::max(bottomRight.x, end.x);
      bottomRight.y = std::max(bottomRight.y, end.y);
   }

   const auto size = bottomRight - topLeft;
   float scale = 1.0f;

   if (IsShoulderKeycap(type)) {
      const float width = keycapSize.x * kShoulderLabelRatio.x;
      const float height = keycapSize.y * kShoulderLabelRatio.y;
      scale = std::min(width / std::max(width, size.x), height / std::max(height, size.y));
   } else {
      const float ratio = type == TextAtlasType::GamepadStick ? kStickLabelDiameterRatio : kButtonLabelDiameterRatio;
      const float diagonalLimit = keycapSize.x * ratio;
      scale = diagonalLimit / std::max(diagonalLimit, std::hypot(size.x, size.y));
   }

   const Vector2 offset = center - (topLeft + bottomRight) * (scale * 0.5f);

   for (auto& placement : glyphs) {
      placement.position = placement.position * scale + offset;
      placement.glyph.bitmapSize = placement.glyph.bitmapSize * scale;
   }
}
}

TextLayoutResult TextLayout::Build(FontManager& fontManager, std::string_view text, const TextStyle& style) {
   TextLayoutResult result{};

   if (text.empty()) {
      return result;
   }

   if (style.fontSize == 0 || !fontManager.HasFont(style.fontId)) {
      Logger::Fail("Invalid text font or size: " + style.fontId);
   }

   const auto codePoints = DecodeUtf8(text);

   if (codePoints.empty()) {
      return result;
   }

   const FontMetrics metrics = fontManager.GetMetrics(style.fontId, style.fontSize);

   if (!std::isfinite(metrics.lineHeight) || metrics.lineHeight <= 0.0f ||
       !std::isfinite(metrics.ascender) || metrics.ascender <= 0.0f) {
      Logger::Fail("Invalid font metrics: " + style.fontId);
   }

   const bool hasKeycaps = std::ranges::any_of(codePoints, IsInlineKeycapBegin);
   const float fontSize = static_cast<float>(style.fontSize);
   const float keycapPaddingY = hasKeycaps ? fontSize * kKeycapVerticalPaddingEm : 0.0f;
   const float lineHeight = metrics.lineHeight + keycapPaddingY * 2.0f;
   const float lineAdvance = lineHeight * std::max(style.lineSpacing, 0.1f);
   float baseline = metrics.ascender + keycapPaddingY;
   result.baseline = baseline;

   std::vector<LineRange> lines;
   size_t lineBegin = 0;
   float penX = 0.0f;
   float maximumLineWidth = 0.0f;
   uint32_t previousGlyphIndex = 0;

   const auto finishLine = [&](size_t end) {
      // 空行も範囲として残し、改行数を最終レイアウト高へ正しく反映する。
      lines.push_back({lineBegin, end, penX});
      maximumLineWidth = std::max(maximumLineWidth, penX);
      lineBegin = end;
      penX = 0.0f;

      // カーニングは行境界をまたがないため、直前グリフをリセットする。
      previousGlyphIndex = 0;
   };

   const auto appendGlyphs = [&](std::span<const char32_t> characters, float x, uint32_t& previous) {
      for (const auto codePoint : characters) {
         const GlyphInfo* glyph = fontManager.GetOrCreateGlyph(style.fontId, style.fontSize, codePoint);

         if (!glyph) {
            Logger::Fail(std::format("Missing glyph U+{:04X} in font {}", static_cast<uint32_t>(codePoint), style.fontId));
         }

         x += fontManager.GetKerning(style.fontId, previous, glyph->glyphIndex, style.fontSize);

         // bearingはベースライン基準なので、上向き量をY座標から差し引く。
         result.glyphs.push_back({*glyph, {x + glyph->bearing.x, -glyph->bearing.y}});
         x += glyph->advance;
         previous = glyph->glyphIndex;
      }

      return x;
   };
   const std::span<const char32_t> characters(codePoints);
   size_t cursor = 0;

   while (cursor < characters.size()) {
      const auto codePoint = characters[cursor];

      if (codePoint == U'\r') {
         ++cursor;
         continue;
      }

      if (codePoint == U'\n') {
         finishLine(result.glyphs.size());
         baseline += lineAdvance;
         ++cursor;
         continue;
      }

      const size_t firstGlyph = result.glyphs.size();
      const bool keycap = IsInlineKeycapBegin(codePoint);
      const auto keycapType = GetKeycapType(codePoint);
      uint32_t groupLastGlyph = keycap ? 0 : previousGlyphIndex;
      float groupWidth = 0.0f;
      Vector2 keycapSize{0.0f, lineHeight};
      size_t keycapGlyphEnd = firstGlyph;

      if (keycap) {
         const size_t begin = ++cursor;

         while (cursor < characters.size() && characters[cursor] != kInlineKeycapEnd &&
                !IsInlineKeycapBegin(characters[cursor]) && characters[cursor] != U'\n' &&
                characters[cursor] != U'\r') {
            ++cursor;
         }

         if (cursor == begin || cursor == characters.size() || characters[cursor] != kInlineKeycapEnd) {
            Logger::Fail("Invalid inline keycap in UI text");
         }

         auto label = characters.subspan(begin, cursor - begin);
         std::span<const char32_t> directionArrows;

         if (codePoint == kInlineDirectionalStickBegin) {
            if (label.size() != 3 || (label.front() != U'L' && label.front() != U'R') ||
                !((label[1] == U'←' && label[2] == U'→') || (label[1] == U'↓' && label[2] == U'↑'))) {
               Logger::Fail("Invalid directional stick label in UI text");
            }

            // 矢印を同じ折り返し単位に含め、スティックの反転に使うグリフ範囲からは外す。
            directionArrows = label.subspan(1);
            label = label.first(1);
         }

         const float labelWidth = appendGlyphs(label, 0.0f, groupLastGlyph);
         keycapGlyphEnd = result.glyphs.size();

         if (keycapType == TextAtlasType::Keycap) {
            keycapSize.x = std::max(lineHeight, labelWidth + 2.0f * fontSize * kKeycapHorizontalPaddingEm);

            for (size_t index = firstGlyph; index < result.glyphs.size(); ++index) {
               result.glyphs[index].position.x += (keycapSize.x - labelWidth) * 0.5f;
            }
         } else {
            keycapSize.x = lineHeight;

            if (IsShoulderKeycap(keycapType)) {
               keycapSize.y = lineHeight * kShoulderHeightRatio;
               keycapSize.x = keycapSize.y * kShoulderAspectRatio;
            }

            const Vector2 center{keycapSize.x * 0.5f, lineHeight * 0.5f - result.baseline};
            FitKeycapLabel(std::span(result.glyphs).subspan(firstGlyph), keycapSize, center, keycapType);
         }

         groupLastGlyph = 0;
         groupWidth = appendGlyphs(directionArrows, keycapSize.x, groupLastGlyph);
         ++cursor;
      } else {
         const size_t begin = cursor++;

         // 開き括弧は後続の文字と組にして、行末だけに残らないようにする。
         while (cursor < characters.size() && kProhibitedLineEnd.contains(characters[cursor - 1]) &&
                characters[cursor] != U'\r' && characters[cursor] != U'\n' &&
                !IsInlineKeycapBegin(characters[cursor])) {
            ++cursor;
         }

         groupWidth = appendGlyphs(characters.subspan(begin, cursor - begin), 0.0f, groupLastGlyph);
      }

      // 句読点・閉じ括弧などを前の文字またはキー枠と同じ単位で折り返す。
      const size_t trailingBegin = cursor;

      while (cursor < characters.size() && kProhibitedLineStart.contains(characters[cursor])) {
         ++cursor;
      }

      groupWidth = appendGlyphs(characters.subspan(trailingBegin, cursor - trailingBegin), groupWidth, groupLastGlyph);
      float groupX = penX;

      if (style.maxWidth > 0.0f && firstGlyph > lineBegin && penX + groupWidth > style.maxWidth) {
         // 折り返した先には前行のグリフがないため、境界のカーニングを取り消す。
         const float leadingKerning = keycap ? 0.0f : fontManager.GetKerning(
            style.fontId, previousGlyphIndex, result.glyphs[firstGlyph].glyph.glyphIndex, style.fontSize);
         finishLine(firstGlyph);
         baseline += lineAdvance;
         groupX = -leadingKerning;
      }

      if (keycap) {
         const float keycapTop = baseline - result.baseline + (lineHeight - keycapSize.y) * 0.5f;
         result.keycaps.push_back({{groupX, keycapTop}, keycapSize, firstGlyph, keycapGlyphEnd,
            keycapType});
      }

      for (size_t index = firstGlyph; index < result.glyphs.size(); ++index) {
         result.glyphs[index].position.x += groupX;
         result.glyphs[index].position.y += baseline;
      }

      penX = groupX + groupWidth;
      previousGlyphIndex = groupLastGlyph;
   }

   finishLine(result.glyphs.size());

   const float layoutWidth = std::max(style.maxWidth, maximumLineWidth);
   size_t keycapIndex = 0;

   // 行が確定して幅が分かった後に、各行だけを横方向へ移動して整列する。
   for (const LineRange& line : lines) {
      float offsetX = 0.0f;

      if (style.horizontalAlignment == TextHorizontalAlignment::Center) {
         offsetX = (layoutWidth - line.width) * 0.5f;
      } else if (style.horizontalAlignment == TextHorizontalAlignment::Right) {
         offsetX = layoutWidth - line.width;
      }

      for (size_t glyphIndex = line.begin; glyphIndex < line.end; ++glyphIndex) {
         result.glyphs[glyphIndex].position.x += offsetX;
      }

      while (keycapIndex < result.keycaps.size() && result.keycaps[keycapIndex].firstGlyph < line.end) {
         result.keycaps[keycapIndex++].position.x += offsetX;
      }
   }

   result.size.x = layoutWidth;
   result.size.y = lineHeight + static_cast<float>(lines.size() - 1u) * lineAdvance;
   return result;
}

} // namespace GameEngine
