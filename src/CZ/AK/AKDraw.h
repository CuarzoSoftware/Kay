#ifndef CZ_AKDRAW_H
#define CZ_AKDRAW_H

#include <CZ/AK/AK.h>
#include <CZ/skia/core/SkCanvas.h>
#include <CZ/skia/core/SkColor.h>
#include <CZ/skia/core/SkFont.h>
#include <string>
#include <string_view>

/**
 * @brief Drawing text and simple shapes in a canvas (see AKCanvas::draw()).
 *
 * For lines of text which are part of a drawing (a calendar, the rows of a list, a ruler): to show a
 * text by itself, use AKText or AKCoreTextEditor. Characters the font doesn't have (emojis, other
 * scripts) are drawn with the fonts that do, as in Kay's texts.
 */
namespace CZ::AKDraw
{
    /** @brief Where a text is from its x. */
    enum class Align { Left, Center, Right };

    /** @brief The interface's font (Inter, else the system's sans-serif) at @p size points. @p weight: 400 regular, 700 bold. */
    SkFont Font(float size, int weight = 400) noexcept;

    /** @brief How wide @p text is. */
    float TextWidth(std::string_view text, const SkFont &font) noexcept;

    /** @brief Draws @p text with its baseline at @p y and its left end, center or right end at @p x. Returns its width. */
    float DrawText(SkCanvas &canvas, std::string_view text, float x, float y, const SkFont &font, SkColor color, Align align = Align::Left) noexcept;

    /** @brief @p text cut with "…" to fit in @p maxWidth, never inside a character. Empty if nothing fits. */
    std::string Elide(std::string_view text, const SkFont &font, float maxWidth) noexcept;

    /** @brief The baseline which centers the font's capitals from @p top to @p top + @p height. */
    float CenterBaseline(const SkFont &font, float top, float height) noexcept;

    void FillRect(SkCanvas &canvas, const SkRect &rect, SkColor color) noexcept;
    void FillRRect(SkCanvas &canvas, const SkRect &rect, float radius, SkColor color) noexcept;
    void FillCircle(SkCanvas &canvas, float cx, float cy, float radius, SkColor color) noexcept;

    /** @brief A line without antialiasing (a divider). */
    void Line(SkCanvas &canvas, float x0, float y0, float x1, float y1, SkColor color, float width = 1.f) noexcept;
}

#endif // CZ_AKDRAW_H
