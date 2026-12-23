#ifndef CZ_AKTEXT_H
#define CZ_AKTEXT_H

#include <CZ/AK/Nodes/AKBakeable.h>
#include <CZ/Core/CZAdaptive.h>

#include <CZ/skia/modules/skparagraph/src/ParagraphImpl.h>
#include <CZ/skia/modules/skparagraph/src/ParagraphBuilderImpl.h>

/**
 * @brief Node for displaying text.
 * @ingroup AKNodes
 */
class CZ::AKText : public AKBakeable
{
public:
    /** @brief Property change bits consumed on the next AKScene::render(). */
    enum Changes
    {
        /// The paragraph style changed.
        CHParagraphStyle = AKBakeable::CHLast,

        /// textStyle() changed.
        CHTextStyle,

        /// text() changed.
        CHText,

        /// selection() changed.
        CHSelection,

        /// fontSize() changed.
        CHFontSize,

        /// fontFamilies() changed.
        CHFontFamilies,

        /// fontStyle() changed.
        CHFontStyle,

        /// textColor() changed.
        CHColor,

        /// letterSpacing() changed.
        CHLetterSpacing,

        /// lineHeight() changed.
        CHLineHeight,

        CHLast ///< Marker for subclass chaining.
    };

    /**
     * @brief Constructs the node with the given UTF-8 text.
     *
     * Uses the theme's default text style and AKTheme::Text as glyph color.
     * The input region is empty by default, so the node ignores pointer events.
     */
    AKText(const std::string &text, AKNode *parent = nullptr) noexcept;

    /**
     * @brief Sets the UTF-8 text.
     *
     * Resizes the node to the laid-out paragraph, clears the selection and emits
     * onTextChanged (and onSelectionChanged if a selection was cleared).
     *
     * @return `true` if the text changed, `false` otherwise.
     */
    bool setText(const std::string &text) noexcept;

    /** @brief The UTF-8 text as set with setText(). */
    const std::string &text() const noexcept;

    /** @brief The text actually laid out: text() with each tab expanded to four spaces. */
    const std::string &skText() const noexcept;

    /**
     * @brief Replaces the whole text style at once.
     *
     * Prefer the individual setters below to tweak specific properties. Each of those touches only
     * one field of the single stored style and flags a dedicated change.
     */
    bool setTextStyle(const skia::textlayout::TextStyle &textStyle) noexcept;
    const skia::textlayout::TextStyle &textStyle() const noexcept;

    /** @brief Font size in logical pixels. */
    bool setFontSize(SkScalar fontSize) noexcept;
    SkScalar fontSize() const noexcept { return m_textStyle.getFontSize(); }

    /** @brief Ordered list of font families; the first available one is used. */
    bool setFontFamilies(std::vector<SkString> families) noexcept;
    const std::vector<SkString> &fontFamilies() const noexcept { return m_textStyle.getFontFamilies(); }

    /** @brief Weight, width and slant. */
    bool setFontStyle(SkFontStyle fontStyle) noexcept;
    SkFontStyle fontStyle() const noexcept { return m_textStyle.getFontStyle(); }

    /**
     * @brief Glyph color, as a CZAdaptiveColor (distinct light/dark, resolved for the current
     *        color scheme and re-resolved automatically when it changes).
     *
     * @note Named setTextColor (not setColor) to avoid colliding with the node-level
     *       AKRenderable::setColor(), which — with enableReplaceImageColor — is a separate,
     *       lower-level recoloring of the baked image (e.g. how AKButton tints its label).
     */
    bool setTextColor(CZAdaptiveColor color) noexcept;
    CZAdaptiveColor textColor() const noexcept { return m_color; }

    /** @brief Extra spacing added between letters, in logical pixels. */
    bool setLetterSpacing(SkScalar letterSpacing) noexcept;
    SkScalar letterSpacing() const noexcept { return m_textStyle.getLetterSpacing(); }

    /**
     * @brief Shown in a single line that ends with an ellipsis ("…") when the node is narrower
     *        than its text (e.g. a title in a toolbar, a name in a list's column).
     *
     * Its width is still the text's, so it needs to be allowed to shrink (e.g. a flex shrink in a
     * row) or a max width: the text is cut at the width it's laid out at. A width set on its layout
     * only lasts until the text or its style (but not its color) changes. Off by default.
     */
    void setTruncates(bool truncates) noexcept;
    bool truncates() const noexcept { return m_truncates; }

    /**
     * @brief Breaks the text into lines to fit the width the layout gives it (e.g. a description
     *        in a form row), as tall as its lines.
     *
     * Its size is measured by the layout (a Yoga measure function): never wider than the text, and
     * as narrow as its container (e.g. stretched in a column, or shrunk in a row). Its width and
     * height can't be set meanwhile. Off by default; turning it on turns truncation off.
     */
    void setWraps(bool wraps) noexcept;
    bool wraps() const noexcept;

    /**
     * @brief Shows at most @p lines lines, the last one ending with an ellipsis ("…") if there's
     *        more text (0: all of them, the default).
     *
     * For texts broken into lines (see setWraps()), e.g. the start of a message in a notification.
     */
    void setMaxLines(size_t lines) noexcept;
    /** @brief The maximum number of lines, 0 if there's none (see setMaxLines()). */
    size_t maxLines() const noexcept { return m_maxLines; }

    /** @brief Line height (as a multiple of the font size; only applied when height override is on). */
    bool setLineHeight(SkScalar lineHeight) noexcept;
    SkScalar lineHeight() const noexcept { return m_textStyle.getHeight(); }

    /**
     * @brief Selects `count` code points starting at `start`.
     *
     * Out-of-range values are clamped (an out-of-range start clears the selection).
     * The selected run is highlighted (see AKTheme::SystemCyan) and onSelectionChanged
     * is emitted when the selection actually changes. Pass count = 0 to clear.
     */
    void setSelection(size_t start, size_t count) noexcept;

    /** @brief The current selection as a {start, count} pair of code point indices ({0, 0} when empty). */
    const size_t *selection() const noexcept;

    /** @brief Index of the code point at the given position, in logical coordinates relative to the node. */
    size_t codePointAt(SkScalar x, SkScalar y) const noexcept;

    /** @brief Layout bounds of the grapheme at the given code point index, relative to the node. */
    SkRect glyphAtCodePoint(size_t codePoint) const noexcept;

    /**
     * @brief Gets the byte offsets of each code point in the UTF-8 string.
     *
     * @note For bounds safety, use codePointByteOffset().
     */
    const std::vector<size_t> &codePointByteOffsets() const noexcept;

    /**
     * @brief Gets the byte offset of a specific code point in the UTF-8 string.
     *
     * @param codePoint The index of the code point.
     * @return The byte offset in the UTF-8 string.
     *         If codePoint >= codePointByteOffsets.size()
     *         it returns the length of the string.
     */
    size_t codePointByteOffset(size_t codePoint) const noexcept;

    /** @brief Emitted when the selection changes (see setSelection()). */
    CZSignal<> onSelectionChanged;

    /** @brief Emitted when the text changes (see setText()). */
    CZSignal<> onTextChanged;

protected:
    /** @brief Paints the laid-out paragraph into the node's surface with Skia. */
    void bakeEvent(const AKBakeEvent &event) override;
    /** @brief Truncated (see setTruncates()): the text is cut at the new width. */
    void layoutEvent(const CZLayoutEvent &event) override;
    void updateDimensions() noexcept;
    void updateCodePointByteOffsets() noexcept;
    void updateParagraph() noexcept;
    // Truncated (see setTruncates()): lays the paragraph out at the node's width if it's narrower
    // than the text, else unbounded. Called after every unbounded layout and when the size changes.
    void layoutParagraph() noexcept;
    // Wrapped (see setWraps()): the size of the text laid out within the width Yoga offers
    static YGSize Measure(YGNodeConstRef node, float width, YGMeasureMode widthMode, float height, YGMeasureMode heightMode);
    // Flags the change, re-lays out the paragraph and re-bakes. Called by every style setter.
    void applyStyleChange(Change change) noexcept;
    // Applies a resolved glyph color via the foreground paint (which overrides TextStyle::setColor),
    // keeping fColor in sync so getColor() reflects it.
    void applyTextColor(SkColor color) noexcept;
    // The style used for the selected run, derived from m_textStyle for the current color scheme.
    skia::textlayout::TextStyle selectedStyle() const noexcept;
    std::string m_text, m_skText;
    std::vector<size_t> m_codePointByteOffsets;
    // The single "to-apply" style. m_color is the adaptive source resolved into its glyph color.
    skia::textlayout::TextStyle m_textStyle;
    CZAdaptiveColor m_color;
    skia::textlayout::ParagraphStyle m_paragraphStyle;
    std::unique_ptr<skia::textlayout::ParagraphBuilder> m_builder;
    std::unique_ptr<skia::textlayout::Paragraph> m_paragraph;
    size_t m_selection[2] { 0, 0 };
    size_t m_maxLines { 0 };
    bool m_truncates { false };
    void updateLineLimit() noexcept; // See setTruncates() and setMaxLines()
};

#endif // CZ_AKTEXT_H
