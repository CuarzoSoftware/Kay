#include <CZ/AK/Nodes/AKPopUpButton.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/Core/CZTime.h>

using namespace CZ;

// A press this soon after the menu closed is the one that closed it (see acceptsPress())
static constexpr UInt64 MenuDismissGraceMs { 150 };

AKPopUpButton::AKPopUpButton(const std::vector<std::string> &items, AKNode *parent) noexcept :
    AKPressable(CZBorderRadius::Make(5), parent),
    m_labelColor(AKTheme::Label)
{
    layout().setFlexDirection(YGFlexDirectionRow);
    layout().setAlignItems(YGAlignCenter);
    layout().setHeight(Height);
    layout().setPadding(YGEdgeLeft, 7.f);
    layout().setPadding(YGEdgeRight, 3.f);
    layout().setGap(YGGutterColumn, 2.f);
    layout().setFlexShrink(0.f);

    label.setFontSize(FontSize);
    chevron.setPassive();
    chevron.setColor(AKTheme::SecondaryLabel);
    label.setTextColor(m_labelColor);

    setItems(items);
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
    updateState();
}

void AKPopUpButton::setLabelColor(CZAdaptiveColor color) noexcept
{
    m_labelColor = color;
    label.setTextColor(color);
}

void AKPopUpButton::openMenu(const CZPointerButtonEvent &event) noexcept
{
    onMenuRequested.notify(event);
}

void AKPopUpButton::enabledChanged() noexcept
{
    setOpacity(enabled() ? 1.f : 0.4f);
}

bool AKPopUpButton::acceptsPress(const CZPointerButtonEvent &) noexcept
{
    /* Pressed while its menu is open: the press closes the menu (the popup is dismissed by the
     * compositor, often just before the press reaches us). Not opened again on release: the
     * menu would blink. */
    return !m_menuOpen && CZTime::Ms() - m_menuClosedMs >= MenuDismissGraceMs;
}

void AKPopUpButton::clicked(const CZPointerButtonEvent &event) noexcept
{
    // Opened when clicked (released over it): opened on press, the release would land outside the
    // menu and dismiss it right away
    AKPressable::clicked(event);
    openMenu(event);
}

void AKPopUpButton::updateState() noexcept
{
    AKPressable::updateState();

    if (m_menuOpen)
        setBackgroundColor(AKTheme::ControlPressedFill);
}
