#include <CZ/AK/AKDraw.h>
#include <CZ/AK/AKApp.h>
#include <CZ/AK/AKEmoji.h>
#include <CZ/skia/core/SkFontMetrics.h>
#include <CZ/skia/core/SkFontMgr.h>
#include <CZ/skia/core/SkPaint.h>
#include <CZ/skia/core/SkRRect.h>
#include <CZ/skia/core/SkTypeface.h>
#include <CZ/skia/modules/skparagraph/include/ParagraphBuilder.h>
#include <CZ/skia/src/base/SkUTF.h>
#include <algorithm>
#include <map>
#include <memory>
#include <vector>

namespace CZ::AKDraw
{

SkFont Font(float size, int weight) noexcept
{
    static std::map<int, sk_sp<SkTypeface>> faces;
    auto &face { faces[weight] };

    // Inter (Kay's font), else the system's sans-serif: a face of its own either way, its metrics
    // are what text is centered with (Skia's empty default face has none)
    if (!face)
        if (auto app { AKApp::Get() })
        {
            const SkFontStyle style { weight, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant };
            auto fonts { app->fontManager() };

            for (const char *family : { "Inter", "sans-serif" })
                if (!face)
                    face = fonts->matchFamilyStyle(family, style);

            if (!face)
                face = fonts->legacyMakeTypeface(nullptr, style);
        }

    SkFont font { face, size };
    font.setEdging(SkFont::Edging::kSubpixelAntiAlias);
    font.setSubpixel(true);
    font.setHinting(SkFontHinting::kSlight);
    return font;
}

/// A part of a text: in the font given, or (emoji, other scripts...) in the ones that have it.
struct Run
{
    std::string_view text;
    bool fallback;
};

static std::vector<Run> RunsOf(std::string_view text, const SkFont &font) noexcept
{
    std::vector<Run> runs;

    // Most of them
    if (std::all_of(text.begin(), text.end(), [](char c){ return uint8_t(c) < 0x80; }))
    {
        if (!text.empty())
            runs.push_back({ text, false });

        return runs;
    }

    for (size_t pos = 0; pos < text.size(); )
    {
        SkUnichar c { -1 };
        const size_t next { AKNextCharacter(text, pos, &c) };

        // Missing, or several code points (emojis, joined when shaped)
        const bool fallback { c >= 0 && font.getTypeface() && (font.getTypeface()->unicharToGlyph(c) == 0 || next - pos > SkUTF::ToUTF8(c)) };

        if (!runs.empty() && runs.back().fallback == fallback)
            runs.back().text = { runs.back().text.data(), runs.back().text.size() + next - pos };
        else
            runs.push_back({ text.substr(pos, next - pos), fallback });

        pos = next;
    }

    return runs;
}

/// @p text with the fonts that have its characters (like Kay's texts), shaped: an emoji may be several joined.
static std::unique_ptr<skia::textlayout::Paragraph> Shape(std::string_view text, const SkFont &font, SkColor color) noexcept
{
    using namespace skia::textlayout;
    auto app { AKApp::Get() };

    if (!app)
        return nullptr;

    SkString family;
    font.getTypeface()->getFamilyName(&family);

    SkPaint paint;
    paint.setAntiAlias(true);
    paint.setColor(color);

    TextStyle style;
    style.setFontFamilies({ family });
    style.setFontStyle(font.getTypeface()->fontStyle());
    style.setFontSize(font.getSize());
    style.setForegroundPaint(paint);

    ParagraphStyle paragraphStyle;
    paragraphStyle.setTextStyle(style);
    paragraphStyle.setMaxLines(1);

    auto builder { ParagraphBuilder::make(paragraphStyle, app->fontCollection()) };

    if (!builder)
        return nullptr;

    AKAddText(*builder, style, text);
    auto paragraph { builder->Build() };
    paragraph->layout(100000.f);
    return paragraph;
}

float TextWidth(std::string_view text, const SkFont &font) noexcept
{
    float width { 0.f };

    for (const Run &run : RunsOf(text, font))
    {
        if (run.fallback)
            if (const auto paragraph { Shape(run.text, font, SK_ColorBLACK) })
            {
                width += paragraph->getMaxIntrinsicWidth();
                continue;
            }

        width += font.measureText(run.text.data(), run.text.size(), SkTextEncoding::kUTF8);
    }

    return width;
}

float DrawText(SkCanvas &c, std::string_view text, float x, float y, const SkFont &font, SkColor color, Align align) noexcept
{
    if (align != Align::Left)
        x -= TextWidth(text, font) * (align == Align::Center ? 0.5f : 1.f);

    const float left { x };
    SkPaint paint;
    paint.setAntiAlias(true);
    paint.setColor(color);

    for (const Run &run : RunsOf(text, font))
    {
        if (run.fallback)
            if (const auto paragraph { Shape(run.text, font, color) })
            {
                paragraph->paint(&c, x, y - paragraph->getAlphabeticBaseline());
                x += paragraph->getMaxIntrinsicWidth();
                continue;
            }

        c.drawSimpleText(run.text.data(), run.text.size(), SkTextEncoding::kUTF8, x, y, font, paint);
        x += font.measureText(run.text.data(), run.text.size(), SkTextEncoding::kUTF8);
    }

    return x - left;
}

std::string Elide(std::string_view text, const SkFont &font, float maxWidth) noexcept
{
    if (maxWidth <= 0.f)
        return {};

    if (TextWidth(text, font) <= maxWidth)
        return std::string(text);

    // Where it may be cut: between characters (not inside of an emoji)
    std::vector<size_t> cuts;

    for (size_t pos = 0; pos < text.size(); pos = AKNextCharacter(text, pos))
        cuts.push_back(pos);

    // The longest that fits
    const auto at { [&](size_t cut){
        std::string out { text.substr(0, cut) };

        while (!out.empty() && out.back() == ' ')
            out.pop_back();

        return out.empty() ? out : out + "…";
    } };
    size_t fits { 0 }, fails { cuts.size() };

    while (fails - fits > 1)
    {
        const size_t middle { (fits + fails) / 2 };

        if (TextWidth(at(cuts[middle]), font) <= maxWidth)
            fits = middle;
        else
            fails = middle;
    }

    return fits == 0 ? std::string() : at(cuts[fits]);
}

float CenterBaseline(const SkFont &font, float top, float height) noexcept
{
    SkFontMetrics m;
    font.getMetrics(&m);
    const float cap { m.fCapHeight > 0.f ? m.fCapHeight : -m.fAscent * 0.7f };
    return top + (height + cap) * 0.5f;
}

void FillRect(SkCanvas &c, const SkRect &rect, SkColor color) noexcept
{
    SkPaint p;
    p.setColor(color);
    c.drawRect(rect, p);
}

void FillRRect(SkCanvas &c, const SkRect &rect, float radius, SkColor color) noexcept
{
    SkPaint p;
    p.setAntiAlias(true);
    p.setColor(color);
    c.drawRRect(SkRRect::MakeRectXY(rect, radius, radius), p);
}

void FillCircle(SkCanvas &c, float cx, float cy, float radius, SkColor color) noexcept
{
    SkPaint p;
    p.setAntiAlias(true);
    p.setColor(color);
    c.drawCircle(cx, cy, radius, p);
}

void Line(SkCanvas &c, float x0, float y0, float x1, float y1, SkColor color, float width) noexcept
{
    SkPaint p;
    p.setColor(color);
    p.setStrokeWidth(width);
    p.setAntiAlias(false);
    c.drawLine(x0, y0, x1, y1, p);
}

}
