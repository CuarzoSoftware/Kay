#include <CZ/AK/Nodes/AKIconButton.h>
#include <CZ/AK/AKTheme.h>

using namespace CZ;

AKIconButton::AKIconButton(const std::string &iconName, Int32 size, AKNode *parent) noexcept :
    AKPressable(CZBorderRadius::Make(size / 2), parent),
    m_iconColor(AKTheme::SecondaryLabel)
{
    layout().setWidth(size);
    layout().setHeight(size);
    layout().setFlexShrink(0.f);
    layout().setJustifyContent(YGJustifyCenter);
    layout().setAlignItems(YGAlignCenter);

    icon.setPassive();
    icon.setIconFromName(iconName);
    icon.setSize(UInt32(std::max(1, Int32(size * 0.72f))));
    updateColors();
}

void AKIconButton::setOutlined(bool outlined) noexcept
{
    m_outlined = outlined;

    // The icon shrinks inside the ring
    const Int32 size { Int32(layout().width().value) };
    icon.setSize(UInt32(std::max(1, Int32(size * (outlined ? 0.6f : 0.72f)))));
    updateColors();
}

void AKIconButton::setIconColor(CZAdaptiveColor color) noexcept
{
    m_iconColor = color;
    updateColors();
}

void AKIconButton::enabledChanged() noexcept
{
    setOpacity(enabled() ? 1.f : 0.4f);
    icon.setOpacity(enabled() ? 1.f : 0.4f);
}

void AKIconButton::updateColors() noexcept
{
    icon.setColor(m_iconColor);
    setStrokeWidth(m_outlined ? 1 : 0);
    setStrokeColor(m_outlined ? m_iconColor : CZAdaptiveColor(SK_ColorTRANSPARENT));
}
