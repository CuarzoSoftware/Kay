#include <CZ/AK/Nodes/AKToolbarButton.h>
#include <CZ/AK/AKTheme.h>

using namespace CZ;

AKToolbarButton::AKToolbarButton(const std::string &iconName, AKNode *parent) noexcept :
    AKPressable(CZBorderRadius::Make(6), parent)
{
    layout().setFlexDirection(YGFlexDirectionRow);
    layout().setWidth(Width);
    layout().setHeight(Height);
    layout().setFlexShrink(0.f);
    layout().setJustifyContent(YGJustifyCenter);
    layout().setAlignItems(YGAlignCenter);

    icon.setPassive();
    icon.setIconFromName(iconName);
    chevron.setPassive();
    chevron.layout().setMargin(YGEdgeLeft, -2.f);
    chevron.setVisible(false);
    updateState();
}

void AKToolbarButton::setIconName(const std::string &iconName) noexcept
{
    icon.setIconFromName(iconName);
}

void AKToolbarButton::setChecked(bool checked) noexcept
{
    if (m_checked == checked)
        return;

    m_checked = checked;
    updateState();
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
    updateState();
}

void AKToolbarButton::updateState() noexcept
{
    icon.setColor(enabled() ? m_iconColor.value_or(AKTheme::SecondaryLabel) : AKTheme::TertiaryLabel);
    chevron.setColor(enabled() ? AKTheme::SecondaryLabel : AKTheme::TertiaryLabel);
    AKPressable::updateState();

    if (enabled() && m_checked)
        setBackgroundColor(AKTheme::ControlPressedFill);
}
