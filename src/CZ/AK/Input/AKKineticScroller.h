#ifndef CZ_AKKINETICSCROLLER_H
#define CZ_AKKINETICSCROLLER_H

#include <CZ/AK/AK.h>
#include <CZ/Core/CZLinearAnimation.h>
#include <CZ/Core/Events/CZPointerScrollEvent.h>
#include <CZ/skia/core/SkRect.h>
#include <functional>

/**
 * @brief Kinetic scrolling for views that scroll themselves (e.g. an AKCanvas drawing a document),
 *        like AKScroll's.
 * @ingroup AKInput
 *
 * Feed it the view's scroll events (scrollEvent()) and it moves a scroll position, like macOS:
 *
 * - Fingers (touchpads) move it 1:1; past an edge it's rubber-banded (if elastic()).
 * - After lifting them it keeps going and slows down exponentially (momentum). If the lift never
 *   comes (e.g. the pointer left the view), 300 ms without finger events count as one.
 * - Past an edge (released there or reached by momentum), a spring brings it back.
 * - A wheel step glides to its target. Other sources (e.g. high resolution wheels) move it right
 *   away.
 *
 * The position is the view's: 0 shows the start of the content, range() its furthest values. The
 * scroller doesn't keep it: it reads it with position() and sets it with setPosition() (which may be
 * outside the range while rubber-banded). The view redraws there. Uses AKTheme's Scroll* constants.
 *
 * Anything else that moves the view (keys, zoom, a resize) should stop() it first.
 *
 * @code
 * MyView::MyView() noexcept : m_kinetic {
 *     [this]{ return m_scroll; },
 *     [this]{ return SkRect::MakeWH(contentWidth() - width(), contentHeight() - height()); },
 *     [this](SkPoint pos){ m_scroll = pos; redraw(); },
 *     [this]{ return size(); } } {}
 *
 * void MyView::pointerScrollEvent(const CZPointerScrollEvent &e) { m_kinetic.scrollEvent(e); }
 * @endcode
 */
class CZ::AKKineticScroller
{
public:
    /**
     * @param position    The current scroll position.
     * @param range       The positions it may rest at (left/top: the smallest, usually 0; right/bottom:
     *                    the largest). An empty axis doesn't scroll.
     * @param setPosition Moves the view (called every frame while animated).
     * @param viewport    The view's size: how far past an edge it may be pulled (up to
     *                    AKTheme::ScrollRubberBandLimit).
     */
    AKKineticScroller(std::function<SkPoint()> position, std::function<SkRect()> range,
                      std::function<void(SkPoint)> setPosition, std::function<SkSize()> viewport) noexcept;

    /// Scrolls by a scroll event (its axes times @p speed, in logical pixels per unit).
    void scrollEvent(const CZPointerScrollEvent &e, SkScalar speed = -1.f) noexcept;

    /// Scrolls by @p delta (logical pixels) as @p source does. A finger source with @p stop is the
    /// fingers being lifted.
    void scrollBy(SkVector delta, CZPointerScrollEvent::Source source, bool stop = false) noexcept;

    /// Stops it where it is (inside the range: an edge pulled past snaps back).
    void stop() noexcept;

    /// Whether it's animating or following fingers.
    bool active() const noexcept;

    /// Whether it can be pulled past the edges (rubber band). On by default.
    void setElastic(bool elastic) noexcept { m_elastic = elastic; }
    bool elastic() const noexcept { return m_elastic; }

private:
    struct Axis
    {
        enum class Phase { Idle, Tracking, Momentum, Spring, Wheel };
        Phase phase { Phase::Idle };
        SkScalar vel { 0.f };          // Logical px per ms
        SkScalar raw { 0.f };          // Tracking: the position without the rubber band
        SkScalar overshoot { 0.f };    // Spring: distance past the edge without the rubber band
        SkScalar edge { 0.f };         // Spring: the edge it springs back to
        SkScalar wheelTarget { 0.f };
        UInt64 lastEventUs { 0 };
    };

    std::function<SkPoint()> m_position;
    std::function<SkRect()> m_range;
    std::function<void(SkPoint)> m_setPosition;
    std::function<SkSize()> m_viewport;
    Axis m_axes[2];
    CZLinearAnimation m_ticker; // Drives the axes not Idle nor Tracking
    UInt64 m_lastTickUs { 0 };
    bool m_elastic { true };

    void range(int axis, SkScalar &min, SkScalar &max) const noexcept;
    SkScalar limit(int axis) const noexcept;
    void set(int axis, SkScalar value) noexcept;
    void scrollAxis(int axis, SkScalar delta, CZPointerScrollEvent::Source source, bool stop) noexcept;
    void tick() noexcept;
};

#endif // CZ_AKKINETICSCROLLER_H
