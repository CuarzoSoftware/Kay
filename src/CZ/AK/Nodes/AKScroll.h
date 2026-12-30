#ifndef CZ_AKSCROLL_H
#define CZ_AKSCROLL_H

#include <CZ/AK/Input/AKTouchScrollable.h>
#include <CZ/AK/Nodes/AKContainer.h>
#include <CZ/Core/CZSignal.h>
#include <CZ/AK/Nodes/AKScrollBar.h>
#include <CZ/Core/CZLinearAnimation.h>
#include <CZ/Core/Events/CZPointerScrollEvent.h>
#include <optional>
#include <vector>

/**
 * @brief Scrollable container.
 * @ingroup AKNodes
 *
 * Children are redirected to an internal content slot that is moved around to
 * scroll (see setOffset()). Pointer scroll events pan the content: finger input
 * gets kinetic inertia with elastic overscroll at the edges, other sources
 * scroll directly. Dragging with the middle button (of a mouse or a pen) also pans it, whatever is under
 * the pointer: the content follows it, and keeps its momentum when released. A child that uses the middle
 * button itself keeps it by grabbing the pointer on the press (see AKNode::grabPointer()), and with nested
 * scrolls the innermost one with something to scroll moves. So does dragging a finger (see AKTouch).
 * Arrow keys also scroll (via an event filter installed on the
 * scene) and a pair of auto-hiding overlay AKScrollBar nodes reflects and
 * controls the position.
 */
class CZ::AKScroll : public AKContainer, public AKTouchScrollable
{
public:
    /** @brief Constructs an empty scroll container. */
    AKScroll(AKNode *parent = nullptr) noexcept;

    /** @brief The content's horizontal offset in logical pixels (<= 0 while scrolled right). */
    SkScalar offsetX() const noexcept;

    /** @brief The content's vertical offset in logical pixels (<= 0 while scrolled down). */
    SkScalar offsetY() const noexcept;

    /** @brief Sets both offsets at once, clamped to the content bounds. */
    void setOffset(SkScalar x, SkScalar y) noexcept;

    /** @brief Sets the horizontal offset, clamped to the content bounds. */
    void setOffsetX(Int32 x) noexcept;

    /** @brief Sets the vertical offset, clamped to the content bounds. */
    void setOffsetY(Int32 y) noexcept;

    /** @brief Sets the horizontal offset proportionally to the content width (input clamped to [0, 100]). */
    void setOffsetXPercent(SkScalar x) noexcept;

    /** @brief Sets the vertical offset proportionally to the content height (input clamped to [0, 100]). */
    void setOffsetYPercent(SkScalar y) noexcept;

    /**
     * @brief Scrolls just enough to show @p rect, in content coordinates (from its top-left
     *        corner, scrolled or not), with at least @p marginX and @p marginY around it.
     *
     * If it doesn't fit, its top-left corner is shown. Nothing changes if it's already in view.
     */
    void reveal(const SkRect &rect, SkScalar marginX = 0.f, SkScalar marginY = 0.f) noexcept;

    /**
     * @brief Scrolls just enough to show @p node, one of the content's (e.g. the row just
     *        selected), with @p marginY above and below. It must be laid out already.
     */
    void reveal(const AKNode &node, SkScalar marginY = 0.f) noexcept;

    /**
     * @brief Scrolls to an offset gliding, like a wheel step does (see setOffset() to do it at once).
     *
     * It's clamped to the content as it grows or shrinks meanwhile.
     */
    void glideTo(SkScalar x, SkScalar y) noexcept;

    /**
     * @brief The axes the user can scroll, with the pointer. Both by default.
     *
     * Turn off the one a scroll isn't for when it's inside of another one that scrolls along it (or has
     * one inside), e.g. vertical lists side by side in a horizontal scroll: each one takes its own axis.
     */
    void setScrollAxes(bool horizontal, bool vertical) noexcept { m_scrollAxes[0] = horizontal; m_scrollAxes[1] = vertical; }

    /** @brief The bottom-edge scroll bar. */
    AKScrollBar &horizontalBar() noexcept
    {
        return m_hBar;
    }
    const AKScrollBar &horizontalBar() const noexcept
    {
        return m_hBar;
    }

    /** @brief The right-edge scroll bar. */
    AKScrollBar &verticalBar() noexcept
    {
        return m_vBar;
    }
    const AKScrollBar &verticalBar() const noexcept
    {
        return m_vBar;
    }

    /**
     * @brief Emitted after offsetX() or offsetY() change: scrolled by the user, set with
     *        setOffset() or corrected after the content or the view changed size.
     *
     * E.g. to show a toolbar's shadow while the content is scrolled (see
     * AKEdgeShadow::showWhileScrolled()).
     */
    CZSignal<> onOffsetChanged;

    /** @brief Emitted after the content's measured bounds change (it grew, shrank...). */
    CZSignal<> onContentBoundsChanged;

    /**
     * @brief Whether part of the content is out of view beyond @p edge of the view (scrolled
     *        under it), e.g. CZEdgeTop once scrolled down, CZEdgeBottom while there's more below.
     */
    bool contentHidden(CZEdge edge) const noexcept;

    /**
     * @brief Whether the arrow keys scroll the content, whatever node has the keyboard focus.
     *        True by default.
     *
     * Turn it off if the window uses them for something else, e.g. to move the selection of a list
     * or a text field's caret.
     */
    void setKeyboardScrolling(bool enabled) noexcept { m_keyboardScrolling = enabled; }
    bool keyboardScrolling() const noexcept { return m_keyboardScrolling; }

    /**
     * @name Touch
     * Scrolling with a finger, see AKTouchScrollable. If it starts clearly in one direction, only that axis moves.
     * @{
     */
    bool canTouchScroll(SkVector direction) const noexcept override;
    bool touchScrollMoving() const noexcept override;
    void touchScrollBegin(SkPoint pos, UInt64 us, SkVector direction) noexcept override;
    void touchScrollMove(SkPoint pos, UInt64 us) noexcept override;
    void touchScrollEnd(bool momentum, UInt64 us) noexcept override;
    /** @} */

protected:
    void calculateContentBounds() noexcept;
    void applyConstraints() noexcept;

    /** @brief Pans the content; finger input drives the kinetic/elastic animations. */
    void pointerScrollEvent(const CZPointerScrollEvent &e) override;

    /** @brief Starts and ends panning with the middle button, grabbing the scene's pointer meanwhile. */
    void pointerButtonEvent(const CZPointerButtonEvent &e) override;

    /** @brief While panning, the content follows the pointer. */
    void pointerMoveEvent(const CZPointerMoveEvent &e) override;

    /** @brief Ends panning if the pointer leaves the window. */
    void pointerLeaveEvent(const CZPointerLeaveEvent &e) override;

    /** @brief Moves the arrow-key event filter from the old scene to the new one. */
    void sceneChangedEvent(const AKSceneChangedEvent &e) override;

    /** @brief Re-clamps the offset and updates the bars when the node is resized. */
    void layoutEvent(const CZLayoutEvent &e) override;

    /** @brief Scrolls by 128 logical pixels on arrow key presses delivered to the scene (see setKeyboardScrolling()). */
    bool eventFilter(const CZEvent &event, CZObject &target) noexcept override;

    // reveal: shows the bars (the user scrolled), see AKScrollBar::setPosPercent()
    void updateBarXPrivate(bool reveal = true) noexcept;
    void updateBarYPrivate(bool reveal = true) noexcept;
    void moveXPrivate(SkScalar dx) noexcept;
    void moveYPrivate(SkScalar dy) noexcept;
    void notifyOffset() noexcept; // Emits onOffsetChanged if the offset changed
    SkPoint m_notifiedOffset { 0.f, 0.f };
    bool m_keyboardScrolling { true };
    bool m_scrollAxes[2] { true, true };

    AKContainer m_slot;
    SkIRect m_contentBounds { 0, 0, 0, 0 };
    AKScrollBar m_hBar { this, CZEdgeBottom, this };
    AKScrollBar m_vBar { this, CZEdgeRight, this };

    /// @cond INTERNAL
    /*
     * Kinetic scrolling, per axis (0 = X, 1 = Y), like macOS:
     *
     * - Tracking: the fingers move the content 1:1; past an edge it's rubber-banded.
     * - Momentum: after lifting them, it keeps going and slows down exponentially.
     * - Spring: past an edge (released there or reached by momentum), a critically damped spring
     *   brings it back. Its overshoot is rubber-banded too (never past the limit).
     * - Wheel: a discrete wheel step glides to its target.
     */
    struct Axis
    {
        enum class Phase { Idle, Tracking, Momentum, Spring, Wheel };
        Phase phase { Phase::Idle };
        SkScalar vel { 0.f };          // Logical px per ms
        SkScalar raw { 0.f };          // Tracking: the offset without the rubber band
        SkScalar overshoot { 0.f };    // Spring: distance past the edge without the rubber band
        SkScalar edge { 0.f };         // Spring: the edge it springs back to
        SkScalar wheelTarget { 0.f };
        UInt64 lastEventUs { 0 };
    };

    Axis m_axes[2];
    CZLinearAnimation m_ticker;        // Drives the axes not Idle nor Tracking
    UInt64 m_lastTickUs { 0 };

    SkScalar offset(int axis) const noexcept { return axis == 0 ? offsetX() : offsetY(); }
    void setOffsetPrivate(int axis, SkScalar offset) noexcept;
    void scrollRange(int axis, SkScalar &min, SkScalar &max) const noexcept;
    SkScalar viewportSize(int axis) const noexcept;
    void scrollAxis(int axis, SkScalar delta, CZPointerScrollEvent::Source source, bool stop) noexcept;
    void tick() noexcept;
    void stopKinetic() noexcept;

    // Panning with the middle button or a finger
    struct Pan
    {
        struct Sample { SkPoint pos; UInt64 us; };
        bool axes[2] {};             // Those with something to scroll when it started
        bool touch { false };        // With a finger
        SkPoint last {};
        std::vector<Sample> samples; // The latest ones, for the momentum
    };
    std::optional<Pan> m_pan;
    void beginPan(Pan pan, SkPoint pos, UInt64 us) noexcept;
    void movePan(SkPoint pos, UInt64 us) noexcept;
    void endPan(bool momentum, UInt64 us = 0) noexcept;
    /// @endcond
};

#endif // CZ_AKSCROLL_H
