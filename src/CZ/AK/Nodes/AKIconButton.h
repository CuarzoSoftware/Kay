#ifndef CZ_AKICONBUTTON_H
#define CZ_AKICONBUTTON_H

#include <CZ/AK/Nodes/AKPressable.h>
#include <CZ/AK/Nodes/AKFontIcon.h>
#include <CZ/Core/CZAdaptive.h>

/**
 * @brief A round, borderless button showing an icon of the theme's icon font.
 * @ingroup AKNodes
 *
 * E.g. the "…" (more_horiz) buttons that open a row's menu in macOS's settings. Hovering it shows
 * a circle behind the icon (AKTheme::ControlHoverFill), pressing it a darker one. setOutlined() draws a ring around the
 * icon (like SF Symbols' "ellipsis.circle"). It's dimmed while disabled.
 */
class CZ::AKIconButton : public AKPressable
{
public:
    /** @brief Creates a @p size units button showing @p iconName. */
    AKIconButton(const std::string &iconName, Int32 size = 22, AKNode *parent = nullptr) noexcept;

    /** @brief Draws a ring around the icon. */
    void setOutlined(bool outlined) noexcept;
    bool outlined() const noexcept { return m_outlined; }

    /** @brief Color of the icon (and ring). AKTheme::SecondaryLabel by default. */
    void setIconColor(CZAdaptiveColor color) noexcept;

    AKFontIcon icon { "", 16, this };

protected:
    void enabledChanged() noexcept override;
    /// @cond INTERNAL
    void updateColors() noexcept;
    CZAdaptiveColor m_iconColor;
    bool m_outlined { false };
    /// @endcond
};

#endif // CZ_AKICONBUTTON_H
