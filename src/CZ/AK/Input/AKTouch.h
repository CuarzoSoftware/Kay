#ifndef CZ_AKTOUCH_H
#define CZ_AKTOUCH_H

#include <CZ/AK/AKObject.h>
#include <CZ/Core/CZWeak.h>
#include <CZ/Core/Events/CZPointerMoveEvent.h>
#include <CZ/Core/Events/CZTouchDownEvent.h>
#include <CZ/Core/Events/CZTouchMoveEvent.h>
#include <CZ/Core/Events/CZTouchUpEvent.h>
#include <CZ/Core/Events/CZTouchCancelEvent.h>
#include <memory>
#include <optional>
#include <vector>

/**
 * @brief Something touching the screen, e.g. a finger (see AKTouch::points()).
 *
 * @ingroup AKInput
 */
class CZ::AKTouchPoint
{
public:
    /** @brief Identifies it until it's lifted (see CZTouchDownEvent::id). */
    Int32 id() const noexcept { return m_id; }

    /** @brief The latest position, in the coordinates of its scene(). */
    SkPoint pos() const noexcept { return m_pos; }

    /** @brief Where it landed, in the coordinates of its scene(). */
    SkPoint startPos() const noexcept { return m_startPos; }

    /** @brief The scene where it landed, which gets its events until it's lifted. */
    AKScene *scene() const noexcept { return m_scene; }

    /**
     * @brief The node where it landed, which gets its events (and its parents) until it's lifted, or `nullptr` if
     *        there was none or it was destroyed.
     */
    AKNode *node() const noexcept { return m_node; }

private:
    friend class AKTouch;
    Int32 m_id { 0 };
    SkPoint m_pos { 0.f, 0.f }, m_startPos { 0.f, 0.f };
    CZWeak<AKScene> m_scene;
    CZWeak<AKNode> m_node;
};

/**
 * @brief Global state of the touch screen.
 *
 * Owned by AKApp (see AKApp::touch() or the CZ::akTouch() shortcut), it keeps the touch points and the most
 * recent touch events, and lets nodes that only know about pointers work with fingers.
 *
 * Each touch point has a focus of its own: the node where it landed gets all its events in its touch handlers
 * (e.g. AKNode::touchDownEvent()).
 *
 * Unless the node handles them itself, the first finger also acts as a pointer:
 *
 * - A tap is a click.
 * - Dragging it scrolls, if what's under it can be scrolled in that direction (see AKTouchScrollable).
 *   Otherwise it's like dragging with the left button. A node that grabs the pointer when it's pressed (see
 *   AKNode::grabPointer()) keeps the finger, unless it has @ref AKNode::UCTouchScroll.
 * - Holding it still is a right click (see @ref AKNode::UCTouchHold).
 * - With a second finger, pinching sends the pinch events of a touchpad (e.g. CZPointerPinchUpdateEvent) and
 *   moving both scrolls.
 *
 * The press isn't immediate: first it has to be clear that the finger isn't going to scroll.
 *
 * Meanwhile AKPointer::pos() and AKPointer::focus() are those of the finger and the events of the mouse are
 * ignored, but AKPointer::history() only has those of the mouse. The pointer leaves the node when the finger is
 * lifted, so nothing is left hovered.
 *
 * @ingroup AKInput
 */
class CZ::AKTouch : public AKObject
{
public:

    /**
     *  @brief Most recent touch events handled by Kay.
     */
    struct EventHistory
    {
        /// The most recent down event dispatched to an AKScene.
        CZTouchDownEvent down;

        /// The most recent move event dispatched to AKApp.
        CZTouchMoveEvent move;

        /// The most recent up event dispatched to AKApp.
        CZTouchUpEvent up;

        /// The most recent cancel event dispatched to AKApp.
        CZTouchCancelEvent cancel;
    };

    /** @brief Destructor. */
    ~AKTouch() noexcept;

    /**
     *  @brief Most recent touch event history.
     */
    const EventHistory &history() const noexcept { return m_history; }

    /**
     * @brief The current touch points, from the first to the last that landed.
     */
    const std::vector<AKTouchPoint> &points() const noexcept { return m_points; }

    /**
     * @brief The current touch point with the given id, or `nullptr` if none.
     */
    const AKTouchPoint *point(Int32 id) const noexcept;

    /**
     * @brief Whether a finger is acting as the pointer now.
     *
     * The pointer events made from it have CZInputEvent::touchId.
     */
    bool hasPointer() const noexcept { return m_pointerId.has_value(); }

protected:
    AKTouch() noexcept;

    /// @cond INTERNAL
    bool event(const CZEvent &event) noexcept override;
    /// @endcond

private:
    friend class AKApp;
    friend class AKNode;
    friend class AKScene;
    struct Imp; // Decides what the fingers do as a pointer

    void downEvent(const CZTouchDownEvent &event, AKScene &scene) noexcept;
    void inputEvent(const CZEvent &event) noexcept; // Any other
    void remove(Int32 id, const CZInputEvent &event) noexcept;
    const AKTouchPoint *pointOf(const CZEvent &event) const noexcept;

    // Nodes that handle the fingers of the current gesture themselves
    void setHandledBy(AKNode &node, bool handled) noexcept;
    bool handledBy(const AKNode &node) const noexcept;

    void pointerLost() noexcept; // The scene isn't treating the finger as the pointer anymore

    std::vector<AKTouchPoint> m_points;
    std::optional<Int32> m_pointerId;
    CZPointerMoveEvent m_pointerMove; // The latest one made from the finger
    bool m_everUsed { false };
    EventHistory m_history {};
    std::unique_ptr<Imp> m_imp;
};

#endif // CZ_AKTOUCH_H
