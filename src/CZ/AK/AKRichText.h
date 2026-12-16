#ifndef CZ_AKRICHTEXT_H
#define CZ_AKRICHTEXT_H

#include <CZ/Core/Cuarzo.h>
#include <CZ/skia/core/SkColor.h>
#include <CZ/skia/core/SkImage.h>
#include <CZ/skia/core/SkSize.h>
#include <memory>
#include <string>
#include <vector>

namespace CZ
{
    /**
     * @brief A picture inside a text: it takes the place of one character (AKRichText::Object).
     * @ingroup AKCore
     */
    struct AKTextPicture
    {
        sk_sp<SkImage> image;
        SkSize size {};     ///< In points. Shown smaller if the text is narrower.
        std::string id;     ///< For the app (Kay doesn't use it).
    };

    /**
     * @brief The style of some characters. By default, all as in the rest of the editor.
     * @ingroup AKCore
     */
    struct AKCharStyle
    {
        bool bold { false }, italic { false }, underline { false }, strikethrough { false };
        std::string family;                             ///< Empty: the editor's font. May be several, separated by commas: the first one there is
        SkScalar size { 0.f };                          ///< 0: the editor's
        SkColor color { SK_ColorTRANSPARENT };          ///< Transparent: the editor's, which follows the color scheme
        std::string link;                               ///< Where it goes: shown as a link if not empty
        std::shared_ptr<const AKTextPicture> picture;   ///< Only in AKRichText::Object characters

        bool operator==(const AKCharStyle &) const noexcept = default;
    };

    /**
     * @brief How a line (up to its `\n`) is laid out.
     * @ingroup AKCore
     */
    struct AKLineStyle
    {
        enum class Align : UInt8 { Left, Center, Right, Justify };
        enum class List : UInt8 { None, Bullets, Numbers };
        static constexpr UInt8 MaxLevel { 8 };

        Align align { Align::Left };
        List list { List::None };
        UInt8 indent { 0 };     ///< Levels, also of its list
        UInt8 quote { 0 };      ///< Levels: quoted lines have a bar each, and their color

        bool operator==(const AKLineStyle &) const noexcept = default;
    };

    /**
     * @brief A text with styles, see AKCoreTextEditor::setRich().
     * @ingroup AKCore
     */
    struct AKRichText
    {
        /// The character (U+FFFC) pictures take the place of.
        static constexpr const char *Object { "\xEF\xBF\xBC" };

        struct Run
        {
            size_t length { 0 };    ///< Bytes
            AKCharStyle style;
            bool operator==(const Run &) const noexcept = default;
        };

        std::string text;               ///< UTF-8
        std::vector<Run> runs;          ///< One after the other, up to the end of the text
        std::vector<AKLineStyle> lines; ///< One per line: as many as `\n` there are, plus one

        /// Adds @p what with @p style, in the last line (line breaks start others like it).
        void add(std::string_view what, const AKCharStyle &style = {}) noexcept;

        /// Makes runs and lines fit the text (what's missing, with the default style).
        void normalize() noexcept;

        bool operator==(const AKRichText &) const noexcept = default;
    };
}

#endif // CZ_AKRICHTEXT_H
