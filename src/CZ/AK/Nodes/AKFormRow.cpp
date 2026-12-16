#include <CZ/AK/Nodes/AKFormRow.h>
#include <CZ/AK/AKTheme.h>

using namespace CZ;

AKFormRow::AKFormRow(const std::string &titleText, AKNode *parent) noexcept :
    AKPressable(CZBorderRadius::Make(6), parent)
{
    layout().setFlexDirection(YGFlexDirectionRow);
    layout().setAlignItems(YGAlignCenter);
    layout().setMinHeight(MinHeight);
    layout().setPadding(YGEdgeHorizontal, Padding);
    layout().setPadding(YGEdgeVertical, 8.f);
    layout().setGap(YGGutterColumn, 10.f);
    layout().setFlexShrink(0.f);

    for (AKNode *n : std::initializer_list<AKNode*>{ &separator, &texts, &title, &subtitle })
        n->setPassive();

    separator.layout().setPositionType(YGPositionTypeAbsolute);
    separator.layout().setPosition(YGEdgeTop, 0.f);
    separator.layout().setPosition(YGEdgeLeft, Padding);
    separator.layout().setPosition(YGEdgeRight, Padding);
    separator.layout().setHeight(1.f);
    separator.setVisible(false);

    leading.layout().setAlignItems(YGAlignCenter);
    leading.layout().setGap(YGGutterColumn, 8.f);
    leading.layout().setFlexShrink(0.f);

    texts.layout().setFlex(1.f);
    texts.layout().setGap(YGGutterRow, 2.f);

    // Both break into lines when the row is narrower than them (the trailing controls keep their size)
    title.setFontSize(13.f);
    title.setText(titleText);
    title.setWraps(true);
    subtitle.setFontSize(11.f);
    subtitle.setWraps(true);
    subtitle.setVisible(false);

    trailing.layout().setAlignItems(YGAlignCenter);
    trailing.layout().setGap(YGGutterColumn, 10.f);
    trailing.layout().setFlexShrink(0.f);

    separator.setColor(AKTheme::Separator);
    title.setTextColor(AKTheme::Label);
    subtitle.setTextColor(AKTheme::SecondaryLabel);
    setClickable(false);
}

void AKFormRow::setSubtitle(const std::string &text) noexcept
{
    subtitle.setText(text);
    subtitle.setVisible(!text.empty());
}
