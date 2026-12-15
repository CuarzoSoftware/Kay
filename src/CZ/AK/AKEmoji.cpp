#include <CZ/AK/AKEmoji.h>
#include <CZ/AK/AKApp.h>
#include <CZ/skia/core/SkFontMgr.h>
#include <CZ/skia/core/SkTypeface.h>
#include <CZ/skia/modules/skparagraph/include/ParagraphBuilder.h>
#include <CZ/skia/src/base/SkUTF.h>

using namespace CZ;
using namespace skia::textlayout;

static constexpr SkUnichar Joiner { 0x200D };
static constexpr std::string_view EmojiSelector { "\xEF\xB8\x8F" }; // U+FE0F

static bool IsRegional(SkUnichar c) noexcept { return c >= 0x1F1E6 && c <= 0x1F1FF; } // Flags: two of these

/// Goes with the character before it: joiners, variations, key caps, skin tones, tags (flags).
static bool IsExtender(SkUnichar c) noexcept
{
    return c == Joiner || (c >= 0xFE00 && c <= 0xFE0F) || c == 0x20E3 || (c >= 0x1F3FB && c <= 0x1F3FF) || (c >= 0xE0020 && c <= 0xE007F);
}

size_t CZ::AKNextCharacter(std::string_view text, size_t pos, int32_t *codePoint) noexcept
{
    if (pos >= text.size())
        return text.size();

    const char *p { text.data() + pos };
    const char *const end { text.data() + text.size() };
    const SkUnichar first { SkUTF::NextUTF8(&p, end) };

    if (codePoint)
        *codePoint = first;

    if (first < 0)
        return pos + 1; // Not valid: a byte

    SkUnichar last { first };
    bool alone { true };

    while (p < end)
    {
        const char *next { p };
        const SkUnichar c { SkUTF::NextUTF8(&next, end) };

        if (c < 0 || !(IsExtender(c) || last == Joiner || (alone && IsRegional(first) && IsRegional(c))))
            break;

        alone = false;
        last = c;
        p = next;
    }

    return size_t(p - text.data());
}

const SkString &CZ::AKEmojiFamily() noexcept
{
    static const SkString family { []{
        SkString name;
        const char *emoji { "und-Zsye" };
        auto app { AKApp::Get() };

        if (app && app->fontManager())
            if (const auto face { app->fontManager()->matchFamilyStyleCharacter(nullptr, {}, &emoji, 1, 0x1F600) })
                face->getFamilyName(&name);

        return name;
    }() };
    return family;
}

void CZ::AKAddText(ParagraphBuilder &builder, const TextStyle &style, std::string_view text) noexcept
{
    const auto add { [&builder](const TextStyle &style, std::string_view part){
        if (part.empty())
            return;

        builder.pushStyle(style);
        builder.addText(part.data(), part.size());
        builder.pop();
    } };

    // Most texts: none
    if (text.find(EmojiSelector) == std::string_view::npos || AKEmojiFamily().isEmpty())
        return add(style, text);

    TextStyle emojiStyle { style };
    std::vector<SkString> families { AKEmojiFamily() };
    families.insert(families.end(), style.getFontFamilies().begin(), style.getFontFamilies().end());
    emojiStyle.setFontFamilies(std::move(families));

    size_t start { 0 };

    for (size_t pos = 0; pos < text.size(); )
    {
        const size_t next { AKNextCharacter(text, pos) };

        if (text.substr(pos, next - pos).find(EmojiSelector) != std::string_view::npos)
        {
            add(style, text.substr(start, pos - start));
            add(emojiStyle, text.substr(pos, next - pos));
            start = next;
        }

        pos = next;
    }

    add(style, text.substr(start));
}
