#include <CZ/AK/Nodes/AKPressable.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <CZ/Core/Events/CZPointerEnterEvent.h>
#include <CZ/Core/Events/CZPointerLeaveEvent.h>
#include <linux/input-event-codes.h>

using namespace CZ;

AKPressable::AKPressable(CZBorderRadius borderRadius, AKNode *parent) noexcept :
    AKRoundSolidColor(SK_ColorTRANSPARENT, borderRadius, parent)
{
    setCursor(CZCursorShape::Default);
}

void AKPressable::setEnabled(bool enabled) noexcept
{
    if (m_enabled == enabled)
        return;

    m_enabled = enabled;
    m_pressed = false;

    // Enabled under the pointer (e.g. forward after going back): hovered right away
    m_hovered = enabled && isPointerOver();
    enabledChanged();
    updateState();
}

void AKPressable::updateState() noexcept
{
    setBackgroundColor(m_pressed ? AKTheme::ControlPressedFill :
                       m_hovered ? AKTheme::ControlHoverFill : CZAdaptiveColor(SK_ColorTRANSPARENT));
}

bool AKPressable::acceptsPress(const CZPointerButtonEvent &) noexcept
{
    return true;
}

void AKPressable::clicked(const CZPointerButtonEvent &event) noexcept
{
    onClick.notify(event);
}

void AKPressable::pointerEnterEvent(const CZPointerEnterEvent &e)
{
    AKRoundSolidColor::pointerEnterEvent(e);
    m_hovered = m_enabled;
    updateState();
}

void AKPressable::pointerLeaveEvent(const CZPointerLeaveEvent &e)
{
    AKRoundSolidColor::pointerLeaveEvent(e);
    m_hovered = m_pressed = false;
    updateState();
}

void AKPressable::pointerButtonEvent(const CZPointerButtonEvent &e)
{
    AKRoundSolidColor::pointerButtonEvent(e);

    if (!m_enabled || e.button != BTN_LEFT)
        return;

    const bool click { !e.pressed && m_pressed };
    m_pressed = e.pressed && acceptsPress(e);
    updateState();

    // Last: it may disable it or destroy it
    if (click)
        clicked(e);
}
