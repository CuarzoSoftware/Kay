#include <CZ/AK/Nodes/AKRadioButton.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <CZ/Core/Events/CZPointerLeaveEvent.h>
#include <CZ/Core/Events/CZColorSchemeEvent.h>
#include <linux/input-event-codes.h>

using namespace CZ;

void AKRadioButton::Group::setSelectedIndex(size_t index) noexcept
{
    m_selected = index;

    for (auto &button : m_buttons)
        if (button)
            button->updateColors();
}

AKRadioButton::AKRadioButton(const std::string &labelText, Group &group, AKNode *parent) noexcept :
    AKContainer(YGFlexDirectionRow, false, parent),
    m_group(group),
    m_index(group.m_buttons.size())
{
    group.m_buttons.emplace_back(this);

    layout().setAlignItems(YGAlignCenter);
    layout().setGap(YGGutterColumn, 6.f);
    layout().setFlexShrink(0.f);
    setCursor(CZCursorShape::Default);

    // Clicks land on the container
    circle.setPassive();
    dot.setPassive();
    label.setPassive();

    circle.layout().setWidth(CircleSize);
    circle.layout().setHeight(CircleSize);
    circle.layout().setJustifyContent(YGJustifyCenter);
    circle.layout().setAlignItems(YGAlignCenter);
    dot.layout().setWidth(DotSize);
    dot.layout().setHeight(DotSize);
    label.setFontSize(FontSize);
    setLabel(labelText);
    updateColors();
}

void AKRadioButton::setEnabled(bool enabled) noexcept
{
    m_enabled = enabled;
    m_pressed = false;
    circle.setOpacity(enabled ? 1.f : 0.4f);
    dot.setOpacity(enabled ? 1.f : 0.4f);
    label.setOpacity(enabled ? 1.f : 0.4f);
    updateColors();
}

void AKRadioButton::setLabel(const std::string &text) noexcept
{
    label.setText(text);
    label.setVisible(!text.empty());
}

void AKRadioButton::pointerButtonEvent(const CZPointerButtonEvent &e)
{
    AKContainer::pointerButtonEvent(e);

    if (!m_enabled || e.button != BTN_LEFT)
        return;

    if (e.pressed)
        m_pressed = true;
    else if (m_pressed)
    {
        m_pressed = false;

        // Clicking the selected one does nothing (another one has to be selected instead)
        if (!selected())
        {
            m_group.setSelectedIndex(m_index);
            m_group.onSelected.notify(m_index);
            return;
        }
    }

    updateColors();
}

void AKRadioButton::pointerLeaveEvent(const CZPointerLeaveEvent &e)
{
    AKContainer::pointerLeaveEvent(e);
    m_pressed = false;
    updateColors();
}

void AKRadioButton::colorSchemeEvent(const CZColorSchemeEvent &e)
{
    AKContainer::colorSchemeEvent(e);
    updateColors();
}

void AKRadioButton::updateColors() noexcept
{
    const CZColorScheme scheme { colorScheme() };
    dot.setVisible(selected());
    dot.setBackgroundColor(SK_ColorWHITE);
    label.setTextColor(AKTheme::Label);

    if (selected())
    {
        SkColor fill { AKTheme::ControlAccent.resolve(scheme) };

        if (m_pressed) // Darker while pressed
            fill = SkColorSetRGB(SkColorGetR(fill) * 4 / 5, SkColorGetG(fill) * 4 / 5, SkColorGetB(fill) * 4 / 5);

        circle.setBackgroundColor(fill);
        circle.setStrokeWidth(0);
    }
    else
    {
        circle.setBackgroundColor(m_pressed ? AKTheme::SystemFill.resolve(scheme) : AKTheme::ControlBackground.resolve(scheme));
        circle.setStrokeColor(AKTheme::TertiaryLabel.resolve(scheme));
        circle.setStrokeWidth(1);
    }
}
