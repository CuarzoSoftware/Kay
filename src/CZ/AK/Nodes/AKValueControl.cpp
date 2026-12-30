#include <CZ/AK/Nodes/AKValueControl.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <CZ/Core/Events/CZPointerMoveEvent.h>
#include <linux/input-event-codes.h>
#include <algorithm>

using namespace CZ;

void AKValueControl::setRange(SkScalar min, SkScalar max) noexcept
{
    m_min = min;
    m_max = std::max(min, max);
    setValue(m_value);
}

void AKValueControl::setValue(SkScalar value) noexcept
{
    value = std::clamp(value, m_min, m_max);

    if (m_value == value)
        return;

    m_value = value;
    valueChanged();
}

SkScalar AKValueControl::position() const noexcept
{
    return m_axis == Axis::Horizontal ? pointerPos().x() : -pointerPos().y();
}

void AKValueControl::pointerButtonEvent(const CZPointerButtonEvent &e)
{
    AKCanvas::pointerButtonEvent(e);

    if (e.button != BTN_LEFT)
        return;

    if (e.pressed)
    {
        if (doubleClick() || Alt())
            return onReset.notify();

        m_dragging = true;
        m_dragValue = m_value;
        m_dragPos = position();
        grabPointer(true);
        onTouch.notify(true);
    }
    else if (m_dragging)
    {
        m_dragging = false;
        grabPointer(false);
        onTouch.notify(false);
    }
}

void AKValueControl::pointerMoveEvent(const CZPointerMoveEvent &e)
{
    AKCanvas::pointerMoveEvent(e);

    if (!m_dragging)
        return;

    // Added up step by step, so Shift can come and go without a jump
    const SkScalar pos { position() };
    const SkScalar speed { (m_max - m_min) / std::max(1.f, travel()) / (Shift() ? m_fine : 1.f) };
    m_dragValue = std::clamp(m_dragValue + (pos - m_dragPos) * speed, m_min, m_max);
    m_dragPos = pos;

    const SkScalar value { snapped(m_dragValue) };

    if (value == m_value)
        return;

    setValue(value);
    onValueChanged.notify(m_value);
}
