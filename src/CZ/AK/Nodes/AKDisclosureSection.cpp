#include <CZ/AK/Nodes/AKDisclosureSection.h>
#include <CZ/AK/AKTheme.h>

using namespace CZ;

AKDisclosureSection::AKDisclosureSection(const std::string &title, bool expanded, AKNode *parent) noexcept :
    AKContainer(YGFlexDirectionColumn, false, parent)
{
    layout().setFlexShrink(0.f);

    separator.setPassive();
    separator.setColor(AKTheme::Separator);
    separator.layout().setHeight(1.f);
    separator.layout().setFlexShrink(0.f);

    // Clicks land on the header
    arrow.setPassive();
    arrow.setColor(AKTheme::SecondaryLabel);
    titleText.setTextColor(AKTheme::Label);
    titleText.setFontSize(TitleFontSize);
    titleText.setFontStyle(SkFontStyle(SkFontStyle::kBold_Weight, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant));
    titleText.setText(title);

    content.layout().setFlexShrink(0.f);
    content.layout().setPadding(YGEdgeHorizontal, ContentPadding);
    content.layout().setPadding(YGEdgeTop, 2.f);
    content.layout().setPadding(YGEdgeBottom, 10.f);

    setExpanded(expanded);
}

void AKDisclosureSection::setExpanded(bool expanded) noexcept
{
    m_expanded = expanded;
    content.setVisible(expanded);
    arrow.setIconFromName(expanded ? "arrow_drop_down" : "arrow_right");
}

AKDisclosureSection::Header::Header(AKDisclosureSection &section) noexcept :
    AKPressable(CZBorderRadius::Make(5), &section),
    m_section(section)
{
    layout().setFlexDirection(YGFlexDirectionRow);
    layout().setAlignItems(YGAlignCenter);
    layout().setHeight(HeaderHeight);
    layout().setFlexShrink(0.f);
    layout().setMargin(YGEdgeHorizontal, HeaderInset);
    layout().setMargin(YGEdgeVertical, 2.f);
    layout().setPadding(YGEdgeLeft, 2.f);
    layout().setGap(YGGutterColumn, 1.f);
}

void AKDisclosureSection::Header::clicked(const CZPointerButtonEvent &event) noexcept
{
    AKPressable::clicked(event);
    m_section.setExpanded(!m_section.expanded());
    m_section.onToggled.notify(m_section.expanded());
}
