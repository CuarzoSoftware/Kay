#include <CZ/AK/Nodes/AKToolbarButton.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <CZ/Core/Events/CZPointerEnterEvent.h>
#include <CZ/Core/Events/CZPointerLeaveEvent.h>
#include <CZ/Core/Events/CZColorSchemeEvent.h>
#include <linux/input-event-codes.h>

using namespace CZ;

AKToolbarButton::AKToolbarButton(const std::string &iconName, AKNode *parent) noexcept :
    AKRoundSolidColor(0, CZBorderRadius::Make(6), parent)
{
    layout().setFlexDirection(YGFlexDirectionRow);
    layout().setWidth(Width);
    layout().setHeight(Height);
    layout().setFlexShrink(0.f);
    layout().setJustifyContent(YGJustifyCenter);
    layout().setAlignItems(YGAlignCenter);
    setCursor(CZCursorShape::Default);

    const SkRegion empty;
    icon.setInputRegion(&empty);
    icon.setIconFromName(iconName);
    chevron.setInputRegion(&empty);
    chevron.layout().setMargin(YGEdgeLeft, -2.f);
    chevron.setVisible(false);
    updateColors();
}

void AKToolbarButton::setIconName(const std::string &iconName) noexcept
{
    icon.setIconFromName(iconName);
}

void AKToolbarButton::setEnabled(bool enabled) noexcept
{
    if (m_enabled == enabled)
        return;

    m_enabled = enabled;
    m_pressed = false;

    // Enabled under the pointer (e.g. forward after going back): hovered right away
    m_hover = enabled && isPointerOver();
    updateColors();
}

void AKToolbarButton::setChecked(bool checked) noexcept
{
    if (m_checked == checked)
        return;

    m_checked = checked;
    updateColors();
}

void AKToolbarButton::setMenuIndicator(bool shown) noexcept
{
    if (m_menuIndicator == shown)
        return;

    m_menuIndicator = shown;
    chevron.setVisible(shown);
    layout().setWidth(shown ? Width + 10.f : Width);
}

void AKToolbarButton::setIconColor(std::optional<CZAdaptiveColor> color) noexcept
{
    m_iconColor = color;
    updateColors();
}

void AKToolbarButton::pointerEnterEvent(const CZPointerEnterEvent &e)
{
    AKRoundSolidColor::pointerEnterEvent(e);
    m_hover = m_enabled;
    updateColors();
}

void AKToolbarButton::pointerLeaveEvent(const CZPointerLeaveEvent &e)
{
    AKRoundSolidColor::pointerLeaveEvent(e);
    m_hover = m_pressed = false;
    updateColors();
}

void AKToolbarButton::pointerButtonEvent(const CZPointerButtonEvent &e)
{
    AKRoundSolidColor::pointerButtonEvent(e);

    if (!m_enabled || e.button != BTN_LEFT)
        return;

    if (e.pressed)
        m_pressed = true;
    else if (m_pressed)
    {
        m_pressed = false;
        updateColors();
        onClick.notify(e); // May disable it (e.g. no more history that way)
        return;
    }

    updateColors();
}

void AKToolbarButton::colorSchemeEvent(const CZColorSchemeEvent &e)
{
    AKRoundSolidColor::colorSchemeEvent(e);
    updateColors();
}

void AKToolbarButton::updateColors() noexcept
{
    const CZColorScheme scheme { colorScheme() };
    const CZAdaptiveColor iconColor { m_enabled ? m_iconColor.value_or(AKTheme::SecondaryLabel) : AKTheme::TertiaryLabel };
    icon.setColor(iconColor.resolve(scheme));
    chevron.setColor((m_enabled ? AKTheme::SecondaryLabel : AKTheme::TertiaryLabel).resolve(scheme));

    if (m_enabled && (m_pressed || m_checked))
        setBackgroundColor(AKTheme::ControlPressedFill.resolve(scheme));
    else if (m_enabled && m_hover)
        setBackgroundColor(AKTheme::ControlHoverFill.resolve(scheme));
    else
        setBackgroundColor(SK_ColorTRANSPARENT);
}
