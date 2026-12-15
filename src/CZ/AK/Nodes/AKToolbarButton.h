#ifndef CZ_AKTOOLBARBUTTON_H
#define CZ_AKTOOLBARBUTTON_H

#include <CZ/AK/Nodes/AKRoundSolidColor.h>
#include <CZ/AK/Nodes/AKFontIcon.h>
#include <CZ/Core/CZSignal.h>

/**
 * @brief A borderless icon button of a window's toolbar, like those of macOS's toolbars (Finder's
 *        back and forward, Preview's zoom and markup tools).
 * @ingroup AKNodes
 *
 * It shows an icon of the theme's icon font. Hovered it shows a rounded background
 * (AKTheme::ControlHoverFill, darker pressed). Disabled (e.g. back with nothing to go back to)
 * its icon is dimmed and it shows nothing when hovered.
 *
 * As a tool of a set (e.g. Preview's markup tools: Sketch, Draw, Shapes...) it can be checked:
 * it then keeps a darker fill (setChecked()). It can also show a small chevron after its icon
 * (setMenuIndicator()), saying a click opens a menu (e.g. the shapes, or the colors).
 *
 * @code
 * AKToolbarButton zoomIn { "zoom_in", &toolbar };
 * zoomIn.onClick.subscribe(&zoomIn, [](const CZPointerButtonEvent &){ ... });
 * @endcode
 */
class CZ::AKToolbarButton : public AKRoundSolidColor
{
public:
    /** @brief Creates the button with the icon @p iconName (of the theme's icon font). */
    AKToolbarButton(const std::string &iconName, AKNode *parent = nullptr) noexcept;

    static constexpr SkScalar Width    { 28.f }; ///< Without the menu indicator
    static constexpr SkScalar Height   { 24.f };
    static constexpr UInt32   IconSize { 22 };

    /** @brief Replaces the icon (of the theme's icon font). */
    void setIconName(const std::string &iconName) noexcept;

    /** @brief Disabled, its icon is dimmed and it isn't clickable. */
    void setEnabled(bool enabled) noexcept;
    bool enabled() const noexcept { return m_enabled; }

    /** @brief Checked, it keeps a darker fill (e.g. the tool in use). False by default. */
    void setChecked(bool checked) noexcept;
    bool checked() const noexcept { return m_checked; }

    /** @brief Shows a small chevron after the icon: a click opens a menu (the button is wider). */
    void setMenuIndicator(bool shown) noexcept;
    bool menuIndicator() const noexcept { return m_menuIndicator; }

    /**
     * @brief The icon's color while enabled (std::nullopt: AKTheme::SecondaryLabel).
     *
     * E.g. the current color of a "border color" button.
     */
    void setIconColor(std::optional<CZAdaptiveColor> color) noexcept;

    /** @brief Clicked (released over it): the release event (e.g. to grab a menu with it). */
    CZSignal<const CZPointerButtonEvent&> onClick;

    /** @brief The icon. */
    AKFontIcon icon { "", IconSize, this };

    /** @brief The menu indicator (see setMenuIndicator()), hidden by default. */
    AKFontIcon chevron { "expand_more", 12, this };

protected:
    void pointerEnterEvent(const CZPointerEnterEvent &e) override;
    void pointerLeaveEvent(const CZPointerLeaveEvent &e) override;
    void pointerButtonEvent(const CZPointerButtonEvent &e) override;
    void colorSchemeEvent(const CZColorSchemeEvent &e) override;

private:
    /// @cond INTERNAL
    void updateColors() noexcept;
    std::optional<CZAdaptiveColor> m_iconColor;
    bool m_enabled { true }, m_checked { false }, m_menuIndicator { false }, m_hover { false }, m_pressed { false };
    /// @endcond
};

#endif // CZ_AKTOOLBARBUTTON_H
