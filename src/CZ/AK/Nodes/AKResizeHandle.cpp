#include <CZ/AK/Nodes/AKResizeHandle.h>
#include <algorithm>

using namespace CZ;

AKResizeHandle::AKResizeHandle(AKNode &column, AKNode *parent) noexcept :
    AKDragHandle(Axis::Horizontal, parent ? parent : &column),
    m_column(column)
{
    layout().setPositionType(YGPositionTypeAbsolute);
    layout().setPosition(!parent || parent == &column ? YGEdgeRight : YGEdgeLeft, 0.f);
    layout().setPosition(YGEdgeTop, 0.f);
    layout().setWidth(Width);
    layout().setHeightPercent(100.f);

    onBegin.subscribe(this, [this]{ m_startWidth = m_column.layout().calculatedWidth(); });
    onDrag.subscribe(this, [this](SkScalar distance){ onResized.notify(std::clamp(m_startWidth + distance, m_min, availableMax())); });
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
