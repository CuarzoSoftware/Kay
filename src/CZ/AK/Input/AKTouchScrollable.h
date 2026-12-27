#ifndef CZ_AKTOUCHSCROLLABLE_H
#define CZ_AKTOUCHSCROLLABLE_H

#include <CZ/AK/AK.h>
#include <CZ/skia/core/SkPoint.h>

/**
 * @brief Interface of the nodes that can be scrolled by dragging a finger on them.
 *
 * AKScroll (and everything based on it) already implements it. A node that scrolls its content on its own
 * must also inherit this class so that AKTouch finds it when a finger lands on it or on any of its children.
 *
 * Without it, a node can still be scrolled with two fingers: it gets CZPointerScrollEvent, the same as from a
 * touchpad.
 *
 * All positions are in the scene, like AKTouchPoint::pos().
 *
 * @ingroup AKInput
 */
class CZ::AKTouchScrollable
{
public:
    /** @brief Destructor. */
    virtual ~AKTouchScrollable() noexcept = default;

    /**
     * @brief Whether there's something to scroll in the direction in which the finger moved.
     *
     * If there isn't, the node's parents are asked, and if none can either the finger drags like a pointer.
     *
     * @param direction How much the finger moved. Zero means in any direction.
     */
    virtual bool canTouchScroll(SkVector direction) const noexcept = 0;

    /**
     * @brief Whether the content is still moving after a previous scroll.
     *
     * Touching it then stops it (with touchScrollBegin()), instead of clicking what's under the finger.
     */
    virtual bool touchScrollMoving() const noexcept = 0;

    /**
     * @brief The finger starts scrolling.
     *
     * @param pos Position of the finger. The content must follow it from here.
     * @param us Timestamp in microseconds.
     * @param direction How much the finger moved until now, zero if it stopped a scroll (see touchScrollMoving()).
     */
    virtual void touchScrollBegin(SkPoint pos, UInt64 us, SkVector direction) noexcept = 0;

    /** @brief The finger moved. */
    virtual void touchScrollMove(SkPoint pos, UInt64 us) noexcept = 0;

    /**
     * @brief The finger was lifted.
     *
     * @param momentum Whether the content keeps moving at the speed of the finger. It's false if the finger
     *                 was taken away or something else is done with it.
     * @param us Timestamp in microseconds.
     */
    virtual void touchScrollEnd(bool momentum, UInt64 us) noexcept = 0;
};

#endif // CZ_AKTOUCHSCROLLABLE_H
