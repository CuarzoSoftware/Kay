#include <CZ/AK/Nodes/AKDragHandle.h>
#include <CZ/AK/AKApp.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <CZ/Core/Events/CZPointerMoveEvent.h>
#include <linux/input-event-codes.h>

using namespace CZ;

AKDragHandle::AKDragHandle(Axis axis, AKNode *parent) noexcept :
    AKContainer(YGFlexDirectionColumn, false, parent), m_axis(axis)
{
    userCaps.add(UCTouchDrag);
    setCursor(axis == Axis::Horizontal ? CZCursorShape::ResizeColumn : CZCursorShape::ResizeRow);
}

AKDragHandle::~AKDragHandle() noexcept
{
    if (m_dragging)
        grabPointer(false);
}

SkScalar AKDragHandle::position() const noexcept
{
    // The app's, not the node's: it moves as it's dragged
    const SkPoint p { AKApp::Get()->pointer().pos() };
    return m_axis == Axis::Horizontal ? p.x() : p.y();
}

void AKDragHandle::pointerButtonEvent(const CZPointerButtonEvent &e)
{
    AKContainer::pointerButtonEvent(e);

    if (e.button != BTN_LEFT)
        return;

    if (!e.pressed)
        return stop();

    if (m_doubleClick.press())
        return onReset.notify();

    m_dragging = true;
    m_start = position();
    grabPointer(true); // The motion keeps coming while the pointer is over other nodes, or outside the window
    onBegin.notify();
}

void AKDragHandle::pointerMoveEvent(const CZPointerMoveEvent &e)
{
    AKContainer::pointerMoveEvent(e);

    if (m_dragging)
        onDrag.notify(position() - m_start);
}

void AKDragHandle::stop() noexcept
{
    if (!m_dragging)
        return;

    m_dragging = false;
    grabPointer(false);
    onEnd.notify();
}
