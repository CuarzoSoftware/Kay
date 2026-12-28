#include <CZ/skia/core/SkCanvas.h>
#include <CZ/AK/Nodes/AKText.h>
#include <CZ/AK/Events/AKBakeEvent.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/AK/AKEmoji.h>
#include <CZ/AK/AKLog.h>
#include <CZ/AK/AKApp.h>
#include <CZ/Core/Events/CZLayoutEvent.h>
#include <CZ/Ream/RSurface.h>
#include <CZ/Ream/RPass.h>
#include <limits>
#include <locale>
#include <codecvt>

using namespace CZ;

static void replaceAllInPlace(std::string &dst, const std::string &find, const std::string &replace) {
    size_t pos { 0 };
    while ((pos = dst.find(find, pos)) != std::string::npos) {
        dst.replace(pos, 1, replace);
        pos += replace.size();
    }
}

AKText::AKText(const std::string &text, AKNode *parent) noexcept : AKBakeable(parent)
{
    m_paragraphStyle.setTextDirection(skia::textlayout::TextDirection::kLtr);
    setTextStyle(theme()->DefaultTextStyle);
    setText(text);
    setTextColor(AKTheme::Text);
    setPassive();

    // Re-resolve the adaptive glyph color (and the selection highlight) when the scheme changes.
    // Skips the re-bake when neither the resolved color nor the selection would look different.
    onColorSchemeChanged.subscribe(this, [this](CZColorScheme)
    {
        const SkColor resolved { m_color.resolve(colorScheme()) };
        const bool colorChanged { resolved != m_textStyle.getColor() };
        const bool hasSelection { m_selection[1] != 0 };

        if (!colorChanged && !hasSelection)
            return;

        applyTextColor(resolved);
        applyStyleChange(CHColor);
    });
}

bool AKText::setText(const std::string &text) noexcept
{
    if (m_text == text)
        return false;

    m_text = text;
    m_skText = text;
    replaceAllInPlace(m_skText, "\t", "    ");
    updateCodePointByteOffsets();
    const size_t prevSelectionB { m_selection[1] };
    m_selection[0] = m_selection[1] = 0;
    addChange(CHText);
    updateDimensions();
    onTextChanged.notify();

    if (prevSelectionB != m_selection[1])
        onSelectionChanged.notify();
    return true;
}

bool AKText::setTextStyle(const skia::textlayout::TextStyle &textStyle) noexcept
{
    if (m_textStyle == textStyle)
        return false;

    m_textStyle = textStyle;
    m_color = textStyle.getColor(); // keep the adaptive-color source in sync with the bulk set
    applyStyleChange(CHTextStyle);
    return true;
}

const skia::textlayout::TextStyle &AKText::textStyle() const noexcept
{
    return m_textStyle;
}

bool AKText::setFontSize(SkScalar fontSize) noexcept
{
    if (m_textStyle.getFontSize() == fontSize)
        return false;

    m_textStyle.setFontSize(fontSize);
    applyStyleChange(CHFontSize);
    return true;
}

bool AKText::setFontFamilies(std::vector<SkString> families) noexcept
{
    if (m_textStyle.getFontFamilies() == families)
        return false;

    m_textStyle.setFontFamilies(std::move(families));
    applyStyleChange(CHFontFamilies);
    return true;
}

bool AKText::setFontStyle(SkFontStyle fontStyle) noexcept
{
    if (m_textStyle.getFontStyle() == fontStyle)
        return false;

    m_textStyle.setFontStyle(fontStyle);
    applyStyleChange(CHFontStyle);
    return true;
}

bool AKText::setTextColor(CZAdaptiveColor color) noexcept
{
    if (m_color == color)
        return false;

    m_color = color;
    applyTextColor(color.resolve(colorScheme()));
    applyStyleChange(CHColor);
    return true;
}

bool AKText::setLetterSpacing(SkScalar letterSpacing) noexcept
{
    if (m_textStyle.getLetterSpacing() == letterSpacing)
        return false;

    m_textStyle.setLetterSpacing(letterSpacing);
    applyStyleChange(CHLetterSpacing);
    return true;
}

bool AKText::setLineHeight(SkScalar lineHeight) noexcept
{
    if (m_textStyle.getHeight() == lineHeight)
        return false;

    m_textStyle.setHeight(lineHeight);
    applyStyleChange(CHLineHeight);
    return true;
}

void AKText::applyStyleChange(Change change) noexcept
{
    addChange(change);

    /* A color never changes the text's size: its width is left alone, it may be one set from outside
     * (e.g. narrower, see setTruncates()) that nobody sets again when the color scheme changes. */
    if (change == CHColor)
    {
        if (!m_text.empty())
        {
            updateParagraph();
            addDamage(AK_IRECT_INF);
        }
        return;
    }

    updateDimensions();
}

void AKText::applyTextColor(SkColor color) noexcept
{
    // A foreground paint overrides TextStyle::setColor() (the theme's DefaultTextStyle sets one), so
    // drive the glyph color through the paint; also mirror it into fColor so getColor() stays right.
    m_textStyle.setColor(color);
    SkPaint paint;
    paint.setColor(color);
    paint.setAntiAlias(true);
    m_textStyle.setForegroundPaint(paint);
}

skia::textlayout::TextStyle AKText::selectedStyle() const noexcept
{
    // The selected run reuses the base style but with a highlight background and white ink.
    skia::textlayout::TextStyle style { m_textStyle };
    SkPaint paint;
    paint.setColor(AKTheme::SystemCyan.resolve(colorScheme()));
    style.setBackgroundPaint(paint);
    paint.setColor(SK_ColorWHITE);
    paint.setAntiAlias(true);
    style.setForegroundColor(paint);
    return style;
}

const std::string &AKText::text() const noexcept
{
    return m_text;
}

const std::string &AKText::skText() const noexcept
{
    return m_skText;
}

void AKText::setSelection(size_t start, size_t count) noexcept
{
    //AKLog::debug("Selection %zu %zu", start, count);

    if (m_codePointByteOffsets.empty() || start >= m_codePointByteOffsets.size())
        start = count = 0;

    if (start + count > m_codePointByteOffsets.size())
        count = m_codePointByteOffsets.size() - start;

    if (m_selection[0] != start || m_selection[1] != count)
    {
        m_selection[0] = start;
        m_selection[1] = count;
        updateParagraph();
        addChange(CHSelection);
        addDamage(AK_IRECT_INF);
        onSelectionChanged.notify();
    }
}

const size_t *AKText::selection() const noexcept
{
    return m_selection;
}

int utf16ToCodePointIndex(const std::u16string& utf16Str, size_t utf16Index) {
    int codePointIndex = 0;

    for (size_t i = 0; i < utf16Index; ++i) {
        char16_t c = utf16Str[i];
        if (c >= 0xD800 && c <= 0xDBFF) {
            // High-surrogate, skip the next code unit
            ++i;
        }
        ++codePointIndex;
    }

    return codePointIndex;
}

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif

size_t AKText::codePointAt(SkScalar x, SkScalar y) const noexcept
{
    if (!m_paragraph)
        return 0;

    // TODO: Replace this (deprecated)
    std::wstring_convert<std::codecvt_utf8_utf16<char16_t>, char16_t> converter;
    std::u16string utf16Str = converter.from_bytes(m_skText);
    return utf16ToCodePointIndex(utf16Str, m_paragraph->getGlyphPositionAtCoordinate(x, y).position);
}

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

SkRect AKText::glyphAtCodePoint(size_t codePoint) const noexcept
{
    if (!m_paragraph)
        return {0.f, 0.f, 0.f, 0.f};

    skia::textlayout::Paragraph::GlyphInfo info;
    auto *par = (skia::textlayout::ParagraphImpl*)m_paragraph.get();
    if (codePoint > 0 && codePoint >= codePointByteOffsets().size())
        codePoint--;

    par->ensureUTF16Mapping();
    m_paragraph->getGlyphInfoAtUTF16Offset(par->getUTF16Index(codePointByteOffset(codePoint)), &info);
    return info.fGraphemeLayoutBounds;
}

size_t AKText::codePointByteOffset(size_t codePoint) const noexcept
{
    if (codePoint >= m_codePointByteOffsets.size())
        return m_skText.size();

    return m_codePointByteOffsets[codePoint];
}

const std::vector<size_t> &AKText::codePointByteOffsets() const noexcept
{
    return m_codePointByteOffsets;
}

void AKText::bakeEvent(const AKBakeEvent &e)
{
    if (e.damage.isEmpty() && !e.changes.testAnyOf(CHText, CHTextStyle, CHParagraphStyle, CHSelection,
        CHFontSize, CHFontFamilies, CHFontStyle, CHColor, CHLetterSpacing, CHLineHeight))
        return;

    // Wrapped: measuring may have laid it out at other widths meanwhile
    if (wraps())
        layoutParagraph();

    auto pass { e.surface->beginPass(RPassCap_SkCanvas) };
    auto *c { pass->getCanvas() };

    c->save();
    c->clipIRect(SkIRect::MakeSize(worldRect().size()));
    c->clear(SK_ColorTRANSPARENT);

    if (m_paragraph)
        m_paragraph->paint(c, 0.f, 0.f);

    c->restore();
}

void AKText::updateDimensions() noexcept
{
    if (m_text.empty())
    {
        layout().setWidthAuto();
        layout().setHeightAuto();
        return;
    }

    updateParagraph();

    // Wrapped: measured by the layout (see Measure())
    if (wraps())
    {
        layout().setWidthAuto();
        layout().setHeightAuto();
        YGNodeMarkDirty(layout().ygNode());
        addDamage(AK_IRECT_INF);
        return;
    }

    // Truncated: never narrower than the text (rounding down would cut it, see layoutParagraph())
    const SkScalar textWidth { m_paragraph->getMaxIntrinsicWidth() };
    SkScalar width { truncates() ? SkScalarCeilToScalar(textWidth) : SkScalarRoundToScalar(textWidth) };

    // Yoga would limit the text, but what it's in would still be as wide as the whole one
    if (const YGValue max { YGNodeStyleGetMaxWidth(layout().ygNode()) }; truncates() && max.unit == YGUnitPoint)
        width = std::min(width, max.value);

    layout().setWidth(width);
    layout().setHeight(SkScalarRoundToScalar(m_paragraph->getHeight()));
    addDamage(AK_IRECT_INF);
}

void AKText::updateCodePointByteOffsets() noexcept
{
    m_codePointByteOffsets.clear();
    m_codePointByteOffsets.reserve(m_skText.size() * 4);
    size_t offset { 0 };

    for (size_t i = 0; i < m_skText.size(); ++i) {
        m_codePointByteOffsets.push_back(offset);

        if ((m_skText[i] & 0x80) == 0) { // 1-byte character (ASCII)
            offset += 1;
        } else if ((m_skText[i] & 0xE0) == 0xC0) { // 2-byte character
            offset += 2;
            i += 1; // Skip the continuation byte
        } else if ((m_skText[i] & 0xF0) == 0xE0) { // 3-byte character
            offset += 3;
            i += 2; // Skip the continuation bytes
        } else if ((m_skText[i] & 0xF8) == 0xF0) { // 4-byte character
            offset += 4;
            i += 3; // Skip the continuation bytes
        }
    }
}

void AKText::updateParagraph() noexcept
{
    m_builder = skia::textlayout::ParagraphBuilderImpl::make(m_paragraphStyle, AKApp::Get()->fontCollection());

    const size_t A { 0 };
    const size_t B { codePointByteOffset(m_selection[0]) };
    const size_t C { codePointByteOffset(m_selection[0] + m_selection[1]) };
    const size_t D { m_skText.size() };

    const std::string start { m_skText.substr(A, B) };
    const std::string middle { m_skText.substr(B, C - B) };
    const std::string end { m_skText.substr(C, D - C + 1) };

    if (!start.empty())
        AKAddText(*m_builder, m_textStyle, start);

    if (!middle.empty())
        AKAddText(*m_builder, selectedStyle(), middle);

    if (!end.empty())
        AKAddText(*m_builder, m_textStyle, end);

    // std::cout << "Text [" << m_selection[0] << "," << m_selection[1] << "](" << A << "," << B << "," << C << "," << D << "): " << start << "_" << middle << "_" << end << std::endl;

    m_paragraph = m_builder->Build();

    // Unbounded first: measures the whole text (its max intrinsic width), then cut if needed
    m_paragraph->layout(3000000);
    layoutParagraph();
}

void AKText::layoutParagraph() noexcept
{
    if (!m_paragraph)
        return;

    // Wrapped: at the node's width (the one Yoga measured it for, see Measure())
    if (wraps())
    {
        const SkScalar width { SkScalar(worldRect().width()) };

        if (width > 0.f && width != m_paragraph->getMaxWidth())
            m_paragraph->layout(width);

        return;
    }

    if (!truncates())
        return;

    /* Cut (ending with the ellipsis) only if the node is really narrower than the whole text,
     * measured by the last layout (the max intrinsic width doesn't depend on the width laid out
     * at). Otherwise the whole text, unbounded. */
    const SkScalar width { SkScalar(worldRect().width()) };
    const SkScalar textWidth { m_paragraph->getMaxIntrinsicWidth() };
    const SkScalar layoutWidth { width > 0.f && width + 0.5f < textWidth ? width : 3000000.f };

    if (layoutWidth != m_paragraph->getMaxWidth())
        m_paragraph->layout(layoutWidth);
}

void AKText::setTruncates(bool truncates) noexcept
{
    if (m_truncates == truncates)
        return;

    m_truncates = truncates;
    updateLineLimit();
}

void AKText::setMaxLines(size_t lines) noexcept
{
    if (m_maxLines == lines)
        return;

    m_maxLines = lines;
    updateLineLimit();
}

void AKText::updateLineLimit() noexcept
{
    const size_t lines { m_truncates ? 1 : m_maxLines };
    m_paragraphStyle.setMaxLines(lines == 0 ? std::numeric_limits<size_t>::max() : lines);
    m_paragraphStyle.setEllipsis(lines == 0 ? u"" : u"…");
    addChange(CHParagraphStyle);
    updateDimensions();
}

void AKText::setWraps(bool wraps) noexcept
{
    if (this->wraps() == wraps)
        return;

    if (wraps)
    {
        setTruncates(false);
        YGNodeSetContext(layout().ygNode(), this);
        YGNodeSetMeasureFunc(layout().ygNode(), &AKText::Measure);
    }
    else
        YGNodeSetMeasureFunc(layout().ygNode(), nullptr);

    addChange(CHParagraphStyle);
    updateDimensions();
}

bool AKText::wraps() const noexcept
{
    return YGNodeHasMeasureFunc(layout().ygNode());
}

YGSize AKText::Measure(YGNodeConstRef node, float width, YGMeasureMode widthMode, float, YGMeasureMode)
{
    auto *text { static_cast<AKText*>(YGNodeGetContext(node)) };

    if (!text || !text->m_paragraph || text->m_text.empty())
        return { 0.f, 0.f };

    auto &paragraph { *text->m_paragraph };
    const float intrinsic { SkScalarCeilToScalar(paragraph.getMaxIntrinsicWidth()) };

    // Undefined: one line per paragraph. Else at most the width offered
    float lineWidth { intrinsic };

    if (widthMode == YGMeasureModeExactly)
        lineWidth = width;
    else if (widthMode == YGMeasureModeAtMost)
        lineWidth = std::min(width, intrinsic);

    lineWidth = std::max(1.f, lineWidth);

    if (lineWidth != paragraph.getMaxWidth())
        paragraph.layout(lineWidth);

    const float measured { widthMode == YGMeasureModeExactly ? width : std::min(lineWidth, SkScalarCeilToScalar(paragraph.getLongestLine())) };
    return { measured, SkScalarCeilToScalar(paragraph.getHeight()) };
}

void AKText::layoutEvent(const CZLayoutEvent &event)
{
    AKBakeable::layoutEvent(event);

    if ((!truncates() && !wraps()) || !event.changes.has(CZLayoutChangeSize) || !m_paragraph)
        return;

    layoutParagraph();
    addChange(CHParagraphStyle);
    addDamage(AK_IRECT_INF);
}
