#ifndef CZ_AKEMOJI_H
#define CZ_AKEMOJI_H

#include <CZ/skia/core/SkString.h>
#include <cstdint>
#include <string_view>

namespace skia::textlayout
{
    class ParagraphBuilder;
    class TextStyle;
}

namespace CZ
{
    /**
     * @brief Adds @p text to @p builder with @p style, its emojis with the emoji font.
     * @ingroup AKCore
     *
     * Characters missing in the style's fonts already come from others that have them. But text
     * fonts have some emojis too (Inter has a black ❤), and those would be used: this shows the
     * ones asked for as emojis (followed by U+FE0F, as keyboards write them) in color.
     *
     * AKText and AKCoreTextEditor (so every component with text) use it. Use it as well in
     * paragraphs built directly, instead of pushStyle(), addText() and pop().
     */
    void AKAddText(skia::textlayout::ParagraphBuilder &builder, const skia::textlayout::TextStyle &style, std::string_view text) noexcept;

    /**
     * @brief Where the character (as the user sees it) starting at @p pos of the UTF-8 @p text ends.
     * @ingroup AKCore
     *
     * Emojis may be several code points: skin tones, flags, key caps, families...
     *
     * @param codePoint If not nullptr, set to its first code point (negative if it's not valid UTF-8).
     */
    size_t AKNextCharacter(std::string_view text, size_t pos, int32_t *codePoint = nullptr) noexcept;

    /**
     * @brief The family of the system's color emoji font, empty if there's none.
     * @ingroup AKCore
     */
    const SkString &AKEmojiFamily() noexcept;
}

#endif // CZ_AKEMOJI_H
