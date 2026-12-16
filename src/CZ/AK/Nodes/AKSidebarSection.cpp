#include <CZ/AK/Nodes/AKSidebarSection.h>
#include <CZ/AK/Nodes/AKSidebarList.h>
#include <CZ/AK/AKTheme.h>
#include <algorithm>

using namespace CZ;

AKSidebarSection::AKSidebarSection(AKSidebarList &list, const std::string &title, AKNode *parent) noexcept :
    AKContainer(YGFlexDirectionColumn, false, parent),
    m_list(list)
{
    layout().setFlexShrink(0.f);

    titleText.setPassive();
    titleText.setFontSize(TitleFontSize);
    titleText.setFontStyle(SkFontStyle(SkFontStyle::kBold_Weight, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant));
    titleText.setTextColor(AKTheme::TertiaryLabel);

    // Aligned with the rows' icons, at the bottom of its row
    titleText.layout().setMargin(YGEdgeLeft, 8.f);
    titleText.layout().setMargin(YGEdgeTop, TitleHeight - TitleFontSize * 1.3f - 4.f);
    titleText.layout().setMargin(YGEdgeBottom, 4.f);
    setTitle(title);
}

void AKSidebarSection::setTitle(const std::string &title) noexcept
{
    m_title = title;
    titleText.setText(title);
    titleText.setVisible(!title.empty());
}

// In the title's row, from its trailing end: the chevron, the spinner and the warning
void AKSidebarSection::placeButtons() noexcept
{
    SkScalar right { m_chevron ? 22.f : 6.f };
    const auto place { [](AKNode &node, SkScalar right, SkScalar top){
        node.layout().setPositionType(YGPositionTypeAbsolute);
        node.layout().setPosition(YGEdgeRight, right);
        node.layout().setPosition(YGEdgeTop, top);
    } };

    if (m_chevron)
        place(*m_chevron, 2.f, 4.f);

    if (m_spinner)
        place(*m_spinner, right, 7.f);

    if (m_warning)
        place(*m_warning, right + 16.f, 4.f);
}

void AKSidebarSection::setBusy(bool busy) noexcept
{
    if (m_busy == busy)
        return;

    m_busy = busy;

    if (!m_spinner)
    {
        m_spinner = std::make_unique<AKActivityIndicator>(12, this);
        placeButtons();
    }

    m_spinner->setVisible(busy);
    busy ? m_spinner->start() : m_spinner->stop();
}

void AKSidebarSection::setProblem(bool problem) noexcept
{
    if (!m_warning)
    {
        if (!problem)
            return;

        m_warning = std::make_unique<AKIconButton>("error", 18, this);
        m_warning->setIconColor(AKTheme::SystemOrange);
        m_warning->onClick.subscribe(this, [this](const auto &){ onProblemClicked.notify(); });
        placeButtons();
    }

    m_warning->setVisible(problem);
}

void AKSidebarSection::setCollapsible(bool collapsible) noexcept
{
    if (!collapsible)
    {
        m_chevron.reset();
        setCollapsed(false);
        return placeButtons();
    }

    if (m_chevron)
        return;

    m_chevron = std::make_unique<AKIconButton>(m_collapsed ? "chevron_right" : "expand_more", 18, this);
    m_chevron->setIconColor(AKTheme::SecondaryLabel);
    m_chevron->onClick.subscribe(this, [this](const auto &){
        setCollapsed(!m_collapsed);
        onCollapsedChanged.notify(m_collapsed);
    });
    placeButtons();
}

void AKSidebarSection::setCollapsed(bool collapsed) noexcept
{
    if (m_collapsed == collapsed)
        return;

    m_collapsed = collapsed;

    for (auto &item : m_items)
        item->setVisible(!collapsed);

    if (m_chevron)
        m_chevron->icon.setIconFromName(collapsed ? "chevron_right" : "expand_more");
}

AKSidebarItem &AKSidebarSection::addItem(const std::string &text, const std::string &iconName, CZAdaptiveColor tileColor, const std::string &id) noexcept
{
    auto &item { m_items.emplace_back(std::make_unique<AKSidebarItem>(text, iconName, tileColor, this)) };
    item->id = id;
    item->setVisible(!m_collapsed);
    AKSidebarItem *raw { item.get() };
    raw->onClicked.subscribe(&m_list, [list = &m_list, raw]{ list->setSelectedItem(raw); });
    return *raw;
}

void AKSidebarSection::removeItem(AKSidebarItem *item) noexcept
{
    auto it { std::find_if(m_items.begin(), m_items.end(), [item](const auto &i){ return i.get() == item; }) };

    if (it == m_items.end())
        return;

    if (m_list.selectedItem() == item)
        m_list.setSelectedItem(nullptr);

    m_items.erase(it);
}

void AKSidebarSection::clear() noexcept
{
    while (!m_items.empty())
        removeItem(m_items.back().get());
}
