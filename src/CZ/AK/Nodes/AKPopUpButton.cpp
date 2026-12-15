#include <CZ/AK/Nodes/AKPopUpButton.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <CZ/Core/Events/CZPointerEnterEvent.h>
#include <CZ/Core/Events/CZPointerLeaveEvent.h>
#include <CZ/Core/Events/CZColorSchemeEvent.h>
#include <CZ/Core/CZTime.h>
#include <linux/input-event-codes.h>

using namespace CZ;

// A press this soon after the menu closed is the one that closed it (see pointerButtonEvent())
static constexpr UInt64 MenuDismissGraceMs { 150 };

AKPopUpButton::AKPopUpButton(const std::vector<std::string> &items, AKNode *parent) noexcept :
    AKRoundSolidColor(0, CZBorderRadius::Make(5), parent),
    m_labelColor(AKTheme::Label)
{
    layout().setFlexDirection(YGFlexDirectionRow);
    layout().setAlignItems(YGAlignCenter);
    layout().setHeight(Height);
    layout().setPadding(YGEdgeLeft, 7.f);
    layout().setPadding(YGEdgeRight, 3.f);
    layout().setGap(YGGutterColumn, 2.f);
    layout().setFlexShrink(0.f);
    setCursor(CZCursorShape::Default);

    const SkRegion empty;
    label.setInputRegion(&empty);
    label.setFontSize(FontSize);
    chevron.setInputRegion(&empty);

    setItems(items);
    updateColors();
}

void AKPopUpButton::setItems(const std::vector<std::string> &items, size_t selected) noexcept
{
    m_items = items;
    m_selected = None;
    setSelectedIndex(selected);
}

void AKPopUpButton::setSelectedIndex(size_t index) noexcept
{
    m_selected = index < m_items.size() ? index : None;
    label.setText(selectedText());
}

const std::string &AKPopUpButton::selectedText() const noexcept
{
    static const std::string none;
    return m_selected == None ? none : m_items[m_selected];
}

void AKPopUpButton::select(size_t index) noexcept
{
    if (index >= m_items.size() || index == m_selected)
        return;

    setSelectedIndex(index);
    onSelected.notify(index);
}

void AKPopUpButton::setMenuOpen(bool open) noexcept
{
    if (m_menuOpen && !open)
        m_menuClosedMs = CZTime::Ms();

    m_menuOpen = open;
    updateColors();
}

void AKPopUpButton::setEnabled(bool enabled) noexcept
{
    m_enabled = enabled;
    m_hover = m_pressed = false;
    setOpacity(enabled ? 1.f : 0.4f);
    updateColors();
}

void AKPopUpButton::setLabelColor(CZAdaptiveColor color) noexcept
{
    m_labelColor = color;
    updateColors();
}

void AKPopUpButton::openMenu(const CZPointerButtonEvent &event) noexcept
{
    onMenuRequested.notify(event);
}

void AKPopUpButton::pointerEnterEvent(const CZPointerEnterEvent &e)
{
    AKRoundSolidColor::pointerEnterEvent(e);
    m_hover = m_enabled;
    updateColors();
}

void AKPopUpButton::pointerLeaveEvent(const CZPointerLeaveEvent &e)
{
    AKRoundSolidColor::pointerLeaveEvent(e);
    m_hover = m_pressed = false;
    updateColors();
}

void AKPopUpButton::pointerButtonEvent(const CZPointerButtonEvent &e)
{
    AKRoundSolidColor::pointerButtonEvent(e);

    if (!m_enabled || e.button != BTN_LEFT)
        return;

    // Opened when clicked (released over it): opened on press, the release would land outside the
    // menu and dismiss it right away
    /* Pressed while its menu is open: the press closes the menu (the popup is dismissed by the
     * compositor, often just before the press reaches us). Not opened again on release: the
     * menu would blink. */
    if (e.pressed)
    {
        if (m_menuOpen || CZTime::Ms() - m_menuClosedMs < MenuDismissGraceMs)
        {
            m_pressed = false;
            return;
        }

        m_pressed = true;
    }
    else if (m_pressed)
    {
        // Straight from pressed to open (see setMenuOpen()): no frame with the hover fill between
        m_pressed = false;
        openMenu(e);
        updateColors();
        return;
    }

    updateColors();
}

void AKPopUpButton::colorSchemeEvent(const CZColorSchemeEvent &e)
{
    AKRoundSolidColor::colorSchemeEvent(e);
    updateColors();
}

void AKPopUpButton::updateColors() noexcept
{
    const CZColorScheme scheme { colorScheme() };
    label.setTextColor(m_labelColor);
    chevron.setColor(AKTheme::SecondaryLabel.resolve(scheme));

    if (m_pressed || m_menuOpen)
        setBackgroundColor(AKTheme::ControlPressedFill.resolve(scheme));
    else if (m_hover)
        setBackgroundColor(AKTheme::ControlHoverFill.resolve(scheme));
    else
        setBackgroundColor(SK_ColorTRANSPARENT);
}
