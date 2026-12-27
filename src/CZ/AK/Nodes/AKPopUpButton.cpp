#include <CZ/AK/Nodes/AKPopUpButton.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/Core/CZTime.h>
#include <algorithm>

using namespace CZ;

// A press this soon after the menu closed is the one that closed it (see acceptsPress())
static constexpr UInt64 MenuDismissGraceMs { 150 };

static constexpr CZAdaptiveColor BorderedFill { 0x14000000, 0x26FFFFFF }, BorderedHoverFill { 0x1F000000, 0x33FFFFFF };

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

    icon.setPassive();
    icon.setVisible(false);
    icon.layout().setWidth(16.f);
    icon.layout().setHeight(16.f);
    icon.layout().setMargin(YGEdgeRight, 3.f);
    icon.layout().setFlexShrink(0.f);
    label.setFontSize(FontSize);
    chevron.setPassive();
    chevron.setColor(AKTheme::SecondaryLabel);
    label.setTextColor(m_labelColor);

    m_tile.setPassive();
    m_tile.setVisible(false);
    m_tile.setBackgroundColor(AKTheme::ControlAccent);
    m_tile.layout().setPositionType(YGPositionTypeAbsolute);
    m_tile.layout().setPosition(YGEdgeRight, 3.f);
    m_tile.layout().setPosition(YGEdgeTop, 3.f);
    m_tile.layout().setPosition(YGEdgeBottom, 3.f);
    m_tile.layout().setWidth(16.f);
    m_tile.insertBefore(&chevron);

    setItems(items);
}

void AKPopUpButton::setItems(const std::vector<std::string> &items, size_t selected) noexcept
{
    m_items = items;
    m_icons.clear();
    m_asyncIcons.clear();
    m_groups.clear();
    m_disabledItems.clear();
    m_selected = None;
    setSelectedIndex(selected);
}

void AKPopUpButton::setItemIcons(std::vector<AKImageFrame::ImageProvider> icons) noexcept
{
    m_icons = std::move(icons);
    m_asyncIcons.clear();
    setSelectedIndex(m_selected);
}

void AKPopUpButton::setItemIcons(std::vector<AKImageFrame::AsyncImageProvider> icons) noexcept
{
    m_asyncIcons = std::move(icons);
    m_icons.clear();
    setSelectedIndex(m_selected);
}

const AKImageFrame::AsyncImageProvider &AKPopUpButton::itemAsyncIcon(size_t index) const noexcept
{
    static const AKImageFrame::AsyncImageProvider none;
    return index < m_asyncIcons.size() ? m_asyncIcons[index] : none;
}

const AKImageFrame::ImageProvider &AKPopUpButton::itemIcon(size_t index) const noexcept
{
    static const AKImageFrame::ImageProvider none;
    return index < m_icons.size() ? m_icons[index] : none;
}

void AKPopUpButton::startGroup(size_t index, const std::string &title) noexcept
{
    const auto it { std::lower_bound(m_groups.begin(), m_groups.end(), index, [](const Group &g, size_t i){ return g.index < i; }) };

    if (it != m_groups.end() && it->index == index)
        it->title = title;
    else
        m_groups.insert(it, { index, title });
}

void AKPopUpButton::setItemEnabled(size_t index, bool enabled) noexcept
{
    if (enabled)
        m_disabledItems.erase(index);
    else
        m_disabledItems.insert(index);
}

void AKPopUpButton::setBordered(bool bordered) noexcept
{
    m_bordered = bordered;
    chevron.setColor(bordered ? AKTheme::AlternateSelectedControlText : AKTheme::SecondaryLabel);
    m_tile.setVisible(bordered);
    layout().setPadding(YGEdgeRight, bordered ? 4.f : 3.f);
    layout().setGap(YGGutterColumn, bordered ? 8.f : 2.f);

    // A fixed width, if it has one: the chevron at its end
    layout().setJustifyContent(bordered ? YGJustifySpaceBetween : YGJustifyFlexStart);
    label.setTruncates(bordered);
    label.layout().setFlexShrink(bordered ? 1.f : 0.f);
    updateState();
}

void AKPopUpButton::setSelectedIndex(size_t index) noexcept
{
    m_selected = index < m_items.size() ? index : None;
    label.setText(selectedText());

    if (const auto &provider { itemIcon(m_selected) })
    {
        icon.setImageProvider(provider);
        icon.setVisible(true);
    }
    else if (const auto &asyncProvider { itemAsyncIcon(m_selected) })
    {
        icon.setAsyncImageProvider(asyncProvider);
        icon.setVisible(true);
    }
    else
    {
        icon.setImage(nullptr);
        icon.setVisible(false);
    }
}

const std::string &AKPopUpButton::selectedText() const noexcept
{
    static const std::string none;
    return m_selected == None ? none : m_items[m_selected];
}

void AKPopUpButton::select(size_t index) noexcept
{
    if (index >= m_items.size() || index == m_selected || !itemEnabled(index))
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
    else if (m_bordered && !pressed())
        setBackgroundColor(hovered() ? BorderedHoverFill : BorderedFill);
}
