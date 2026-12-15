#include <CZ/AK/Nodes/AKResizeHandle.h>
#include <CZ/AK/AKApp.h>
#include <CZ/AK/AKScene.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <CZ/Core/Events/CZPointerMoveEvent.h>
#include <linux/input-event-codes.h>
#include <algorithm>

using namespace CZ;

AKResizeHandle::AKResizeHandle(AKNode &column, AKNode *parent) noexcept :
    AKContainer(YGFlexDirectionColumn, false, parent ? parent : &column),
    m_column(column)
{
    layout().setPositionType(YGPositionTypeAbsolute);
    layout().setPosition(!parent || parent == &column ? YGEdgeRight : YGEdgeLeft, 0.f);
    layout().setPosition(YGEdgeTop, 0.f);
    layout().setWidth(Width);
    layout().setHeightPercent(100.f);
    setCursor(CZCursorShape::ResizeColumn);
}

void AKResizeHandle::setRange(SkScalar minWidth, SkScalar maxWidth) noexcept
{
    m_min = std::max(0.f, minWidth);
    m_max = std::max(m_min, maxWidth);
}

SkScalar AKResizeHandle::availableMax() const noexcept
{
    AKNode *p { m_column.parent() };

    if (!p)
        return m_max;

    // What the row has, minus what the siblings need at least.
    SkScalar free { p->layout().calculatedWidth()
        - p->layout().calculatedPadding(YGEdgeLeft)
        - p->layout().calculatedPadding(YGEdgeRight) };

    for (AKNode *sibling : p->children())
    {
        if (sibling == &m_column || !sibling->visible() || sibling->layout().positionType() == YGPositionTypeAbsolute)
            continue;

        if (const YGValue min { sibling->layout().minWidth() }; min.unit == YGUnitPoint)
            free -= min.value;
    }

    return std::clamp(free, m_min, m_max);
}

void AKResizeHandle::pointerButtonEvent(const CZPointerButtonEvent &e)
{
    AKContainer::pointerButtonEvent(e);

    if (e.button != BTN_LEFT)
        return;

    if (!e.pressed)
        return stop();

    m_resizing = true;
    m_startWidth = m_column.layout().calculatedWidth();
    m_startX = AKApp::Get()->pointer().pos().x();

    // Keep getting the motion while the pointer is over other nodes (or outside the window).
    if (scene())
        scene()->setPointerGrab(this);
}

void AKResizeHandle::pointerMoveEvent(const CZPointerMoveEvent &e)
{
    AKContainer::pointerMoveEvent(e);

    if (m_resizing)
        onResized.notify(std::clamp(m_startWidth + AKApp::Get()->pointer().pos().x() - m_startX, m_min, availableMax()));
}

void AKResizeHandle::stop() noexcept
{
    m_resizing = false;

    if (scene() && scene()->pointerGrab() == this)
        scene()->setPointerGrab(nullptr);
}
