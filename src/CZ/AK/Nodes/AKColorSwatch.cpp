#include <CZ/AK/Nodes/AKColorSwatch.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <CZ/Core/Events/CZPointerLeaveEvent.h>
#include <linux/input-event-codes.h>

using namespace CZ;

AKColorSwatch::AKColorSwatch(SkColor color, AKNode *parent) noexcept :
    AKRoundSolidColor(color == SK_ColorTRANSPARENT ? SK_ColorWHITE : SkColorSetA(color, 0xFF), CZBorderRadius::Make(Int32(Size / 2.f)), parent),
    m_color(color)
{
    layout().setWidth(Size);
    layout().setHeight(Size);
    layout().setFlexShrink(0.f);
    layout().setJustifyContent(YGJustifyCenter);
    layout().setAlignItems(YGAlignCenter);
    none.setPassive();
    none.setColor(0xFFFF3B30);
    none.setVisible(color == SK_ColorTRANSPARENT);
    setSelected(false);
}

void AKColorSwatch::setSelected(bool selected) noexcept
{
    setStrokeColor(selected ? 0xFF0A84FF : 0x33000000);
    setStrokeWidth(selected ? 3 : 1);
}

void AKColorSwatch::pointerButtonEvent(const CZPointerButtonEvent &e)
{
    AKRoundSolidColor::pointerButtonEvent(e);

    if (e.button != BTN_LEFT)
        return;

    const bool clicked { !e.pressed && m_pressed };
    m_pressed = e.pressed;

    if (clicked && onClick)
        onClick(m_color);
}

void AKColorSwatch::pointerLeaveEvent(const CZPointerLeaveEvent &e)
{
    AKRoundSolidColor::pointerLeaveEvent(e);
    m_pressed = false;
}
