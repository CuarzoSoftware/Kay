#ifndef CZ_AKFORMROW_H
#define CZ_AKFORMROW_H

#include <CZ/AK/Nodes/AKPressable.h>
#include <CZ/AK/Nodes/AKSolidColor.h>
#include <CZ/AK/Nodes/AKContainer.h>
#include <CZ/AK/Nodes/AKText.h>

/**
 * @brief A row of an AKFormSection: [leading][title / subtitle][trailing].
 * @ingroup AKNodes
 *
 * Like the rows of macOS's settings. leading and trailing are rows for anything (an icon, a check
 * mark, a switch, buttons...), the texts column holds the title and an optional subtitle (and can
 * hold more lines). Rows after the first one of their section draw a separator above them.
 *
 * Clickable rows (setClickable()) highlight while hovered and emit onClick.
 */
class CZ::AKFormRow : public AKPressable
{
public:
    /** @brief Creates the row with @p title. */
    AKFormRow(const std::string &title = "", AKNode *parent = nullptr) noexcept;

    static constexpr SkScalar MinHeight { 40.f };
    static constexpr SkScalar Padding   { 10.f }; ///< Horizontal padding (the separator is inset by it too)

    /** @brief Sets the subtitle (empty: hidden). */
    void setSubtitle(const std::string &subtitle) noexcept;

    /** @brief Highlights while hovered and emits onClick when clicked (it's enabled()). False by default. */
    void setClickable(bool clickable) noexcept { setEnabled(clickable); }
    bool clickable() const noexcept { return enabled(); }

    AKSolidColor separator { 0, this };                         ///< At the top (see AKFormSection)
    AKContainer leading { YGFlexDirectionRow, false, this };    ///< Before the texts
    AKContainer texts { YGFlexDirectionColumn, false, this };   ///< The title and subtitle (flex: 1, they wrap: see AKText::setWraps())
    AKText title { "", &texts };
    AKText subtitle { "", &texts };
    AKContainer trailing { YGFlexDirectionRow, false, this };   ///< After the texts
};

#endif // CZ_AKFORMROW_H
