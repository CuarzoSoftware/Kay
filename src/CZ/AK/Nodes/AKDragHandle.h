#ifndef CZ_AKDRAGHANDLE_H
#define CZ_AKDRAGHANDLE_H

#include <CZ/AK/Nodes/AKContainer.h>
#include <CZ/Core/CZDoubleClick.h>

/**
 * @brief An invisible strip dragged along an axis, e.g. the edge of a panel or the divider between
 *        two columns.
 *
 * It only tells how far it's being dragged: the app places it, gives it a size and resizes what it
 * has to (see AKResizeHandle for the width of a column). Its cursor is the resize one of its axis.
 *
 * @ingroup AKNodes
 */
class CZ::AKDragHandle : public AKContainer
{
public:
    /** @brief What it's dragged along. */
    enum class Axis
    {
        Horizontal, ///< Left and right (a vertical strip)
        Vertical    ///< Up and down (a horizontal strip)
    };

    AKDragHandle(Axis axis, AKNode *parent = nullptr) noexcept;
    ~AKDragHandle() noexcept;

    static constexpr SkScalar Thickness { 6.f }; ///< A good size across the axis, for a strip over an edge

    Axis axis() const noexcept { return m_axis; }

    /** @brief Whether the user is dragging it right now. */
    bool dragging() const noexcept { return m_dragging; }

    /** @brief Ends the drag (as if it was released). */
    void stop() noexcept;

    /** @brief Pressed: the drag begins. */
    CZSignal<> onBegin;

    /** @brief Dragged: how far the pointer is from where it was pressed, along the axis. */
    CZSignal<SkScalar> onDrag;

    /** @brief Released (or stop()). */
    CZSignal<> onEnd;

    /** @brief A double click, e.g. to go back to the default size. Its second press doesn't begin a drag. */
    CZSignal<> onReset;

protected:
    void pointerButtonEvent(const CZPointerButtonEvent &e) override;
    void pointerMoveEvent(const CZPointerMoveEvent &e) override;

private:
    /// @cond INTERNAL
    SkScalar position() const noexcept;
    Axis m_axis;
    CZDoubleClick m_doubleClick;
    SkScalar m_start { 0.f };
    bool m_dragging { false };
    /// @endcond
};

#endif // CZ_AKDRAGHANDLE_H
