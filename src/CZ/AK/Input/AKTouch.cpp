#include <CZ/AK/Input/AKTouch.h>
#include <CZ/AK/Input/AKTouchScrollable.h>
#include <CZ/AK/Nodes/AKNode.h>
#include <CZ/AK/AKApp.h>
#include <CZ/AK/AKScene.h>
#include <CZ/AK/AKTheme.h>

#include <CZ/Core/CZCore.h>
#include <CZ/Core/CZTimer.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <CZ/Core/Events/CZPointerEnterEvent.h>
#include <CZ/Core/Events/CZPointerLeaveEvent.h>
#include <CZ/Core/Events/CZPointerPinchBeginEvent.h>
#include <CZ/Core/Events/CZPointerPinchUpdateEvent.h>
#include <CZ/Core/Events/CZPointerPinchEndEvent.h>
#include <CZ/Core/Events/CZPointerScrollEvent.h>

#include <algorithm>
#include <cmath>
#include <deque>
#include <functional>

using namespace CZ;

static constexpr SkScalar Slop { 10.f };             // How much a finger moves without meaning to
static constexpr UInt32 PressDelayMs { 50 };         // For a second finger to land before pressing
static constexpr UInt32 PressDelayScrollMs { 150 };  // The same, and to know if it's going to scroll
static constexpr UInt32 HoldMs { 500 };              // Then it's a right click

namespace
{
    // The next step of what's being done, once the nodes got the events of the previous one
    class StepEvent final : public CZEvent
    {
    public:
        static constexpr Type StepType { Type(Int32(Type::User) + 0x4B54) };
        CZ_EVENT_DECLARE_COPY
        StepEvent() noexcept : CZEvent(StepType) {}
    };
}

/* The first fingers of a gesture (from when the first one lands until all of them are lifted) as a pointer.
 *
 * What to do depends on what the nodes do with each event (e.g. grab the pointer when pressed), but the scene
 * posts theirs. So both the input and the events made from it (the steps) are queued: a step only runs once
 * the nodes got the events of the previous one, and the input is only looked at once there are no steps left. */
struct AKTouch::Imp
{
    enum class State
    {
        Idle,
        Pending,    // One finger, still not known what for
        Pressed,    // The left button
        Scroll,     // Moves an AKTouchScrollable, with one or two fingers
        Two,        // Two fingers, still not known what for
        Pinch,
        ScrollEvents, // As from a touchpad, with one or two fingers
        Done        // Nothing else until all fingers are lifted
    };

    struct Input
    {
        enum class Type { Down, Move, Frame, Up, Cancel, PressTimeout, HoldTimeout } type;
        Int32 id { 0 };
        SkPoint pos { 0.f, 0.f };
        CZWeak<AKScene> scene {};
        CZWeak<AKNode> node {};
        std::shared_ptr<CZInputDevice> device {};
        UInt32 serial { 0 }, ms { 0 };
        UInt64 us { 0 };
        UInt32 gesture { 0 };
    };

    struct Finger
    {
        Int32 id { 0 };
        SkPoint pos { 0.f, 0.f }, start { 0.f, 0.f };
    };

    struct Handler
    {
        CZWeak<AKNode> node;
        UInt32 gesture;
    };

    Imp(AKTouch &touch) noexcept : touch(touch)
    {
        pressTimer.setCallback([this](CZTimer *) { push({ .type = Input::Type::PressTimeout, .gesture = gesture }); });
        holdTimer.setCallback([this](CZTimer *) { push({ .type = Input::Type::HoldTimeout, .gesture = gesture }); });
    }

    /* ---------------------------------- Queues ---------------------------------- */

    void push(Input input) noexcept
    {
        inputs.push_back(std::move(input));
        schedule();
    }

    void push(Input::Type type, const CZInputEvent &event, Int32 id, SkPoint pos = { 0.f, 0.f }) noexcept
    {
        push({ .type = type, .id = id, .pos = pos, .device = event.device, .serial = event.serial, .ms = event.ms, .us = event.us });
    }

    void schedule() noexcept
    {
        if (scheduled)
            return;

        auto core { CZCore::Get() };

        if (!core)
            return;

        scheduled = true;
        core->postEvent(std::make_shared<StepEvent>(), touch);
    }

    void run() noexcept
    {
        scheduled = false;

        while (steps.empty() && !inputs.empty())
        {
            checkPointer();

            if (!steps.empty())
                break;

            // Moves are looked at together, once per frame
            if (moved && inputs.front().type != Input::Type::Move)
            {
                moved = false;
                handleMove();
                continue;
            }

            const Input input { std::move(inputs.front()) };
            inputs.pop_front();
            handle(input);
        }

        if (steps.empty())
            checkPointer();

        if (!steps.empty())
        {
            const auto step { std::move(steps.front()) };
            steps.pop_front();
            step();
        }

        if (!steps.empty() || !inputs.empty())
            schedule();
    }

    // The scene stopped treating the finger as the pointer (e.g. a pen took its place): what it pressed isn't anymore
    void checkPointer() noexcept
    {
        if (state != State::Pressed || touch.hasPointer())
            return;

        state = State::Done;
        stopTimers();
        steps.push_back([this] { releaseCancelled(scene ? scene->pointerGrab() : nullptr); });
        steps.push_back([this] { dropGrab(); });
    }

    /* ---------------------------------- Input ---------------------------------- */

    void handle(const Input &input) noexcept
    {
        if (input.type != Input::Type::PressTimeout && input.type != Input::Type::HoldTimeout && input.type != Input::Type::Frame)
        {
            ms = input.ms;
            us = input.us;
            serial = input.serial;
        }

        switch (input.type)
        {
        case Input::Type::Down:
            handleDown(input);
            break;
        case Input::Type::Move:
            if (Finger *finger { find(input.id) })
            {
                finger->pos = input.pos;
                moved = true;
            }
            break;
        case Input::Type::Frame:
            break;
        case Input::Type::Up:
        case Input::Type::Cancel:
            if (find(input.id))
                finish(input.type == Input::Type::Up);

            std::erase(active, input.id);

            if (active.empty())
                steps.push_back([this] { reset(); });
            break;
        case Input::Type::PressTimeout:
            if (input.gesture == gesture && state == State::Pending)
                press();
            break;
        case Input::Type::HoldTimeout:
            if (input.gesture == gesture)
                handleHold();
            break;
        }
    }

    void handleDown(const Input &input) noexcept
    {
        active.push_back(input.id);

        if (state == State::Idle)
        {
            first = { input.id, input.pos, input.pos };
            scene = input.scene;
            target = input.node;
            device = input.device;
            downSerial = input.serial;
            begin();
            return;
        }

        if (second || input.scene.get() != scene.get())
            return;

        switch (state)
        {
        case State::Pressed:
            if (dragging)
                return;

            cancelPress();
            break;
        case State::Scroll:
            endScroll(false);
            break;
        case State::Pending:
            break;
        default:
            return;
        }

        stopTimers();
        second = Finger { input.id, input.pos, input.pos };
        first.start = first.pos;
        state = State::Two;
    }

    void begin() noexcept
    {
        gesture = nextGesture;

        // A pen has the pointer
        if (!scene || AKApp::Get()->tablet().focus())
        {
            state = State::Done;
            return;
        }

        scrollables.clear();
        bool scrolls { false };

        for (AKNode *node { target }; node; node = node->parent())
        {
            if (touch.handledBy(*node) || node->userCaps.has(AKNode::UCTouchDrag))
                break;

            if (node->userCaps.has(AKNode::UCTouchScrollEvents))
            {
                scrollables.emplace_back(node);
                scrolls = true;
                continue;
            }

            const auto *scrollable { dynamic_cast<AKTouchScrollable*>(node) };

            if (!scrollable)
                continue;

            scrollables.emplace_back(node);
            scrolls |= scrollable->canTouchScroll({ 0.f, 0.f });

            // Stops it
            if (scrollable->touchScrollMoving())
            {
                beginScroll(node, { 0.f, 0.f });
                return;
            }
        }

        state = State::Pending;
        pressTimer.start(scrolls ? PressDelayScrollMs : PressDelayMs);
        holdTimer.start(HoldMs);
    }

    void handleMove() noexcept
    {
        const SkVector delta { first.pos - first.start };

        switch (state)
        {
        case State::Pending:
            if (delta.length() <= Slop)
                return;

            if (AKNode *node { findScrollable(delta) })
            {
                beginScroll(node, delta);
                return;
            }

            press();
            drag();
            break;
        case State::Pressed:
            if (!dragging && delta.length() <= Slop)
            {
                // Precisely, e.g. a slider
                if (keepsFinger())
                    move();
                return;
            }

            if (!dragging && !keepsFinger())
                if (AKNode *node { findScrollable(delta) })
                {
                    cancelPress();
                    beginScroll(node, delta);
                    return;
                }

            drag();
            break;
        case State::Scroll:
            // Destroyed meanwhile
            if (auto *scrollable { current() })
                scrollable->touchScrollMove(center(), us);
            else
                state = State::Done;
            break;
        case State::Two:
            handleTwo();
            break;
        case State::Pinch:
            pinch();
            break;
        case State::ScrollEvents:
            scrollEvents();
            break;
        default:
            break;
        }
    }

    void handleTwo() noexcept
    {
        const SkVector delta { center() - (first.start + second->start) * 0.5f };

        if (std::abs(distance() - (second->start - first.start).length()) > Slop)
        {
            stopTimers();
            state = State::Pinch;
            pinchDistance = std::max(distance(), 1.f);
            lastCenter = center();
            lastAngle = angle();
            enter(lastCenter);
            auto e { make<CZPointerPinchBeginEvent>() };
            e.fingers = 2;
            send(e);
        }
        else if (delta.length() > Slop)
        {
            if (AKNode *node { findScrollable(delta) })
            {
                beginScroll(node, delta);
                return;
            }

            state = State::ScrollEvents;
            lastCenter = center();
            enter(lastCenter);
        }
    }

    void handleHold() noexcept
    {
        if ((state != State::Pending && state != State::Pressed) || dragging)
            return;

        if (state == State::Pressed && keepsFinger())
            return;

        for (AKNode *node { target }; node; node = node->parent())
            if (node->userCaps.has(AKNode::UCTouchHold))
                return;

        if (state == State::Pressed)
            cancelPress();

        stopTimers();
        state = State::Done;
        enter(first.start);
        button(BTN_RIGHT, true, downSerial);
        button(BTN_RIGHT, false, downSerial);
        leave();
    }

    // One of the fingers was lifted or cancelled
    void finish(bool lifted) noexcept
    {
        switch (state)
        {
        case State::Pending:
            if (!lifted)
                break;

            press();
            button(BTN_LEFT, false, serial);
            leave();
            break;
        case State::Pressed:
            if (lifted)
            {
                button(BTN_LEFT, false, serial);
                leave();
            }
            else
                cancelPress();
            break;
        case State::Scroll:
            endScroll(lifted);
            break;
        case State::Pinch:
        {
            auto e { make<CZPointerPinchEndEvent>() };
            e.fingers = 2;
            e.cancelled = !lifted;
            send(e);
            leave();
            break;
        }
        case State::ScrollEvents:
        {
            // Lifted: a touchpad tells it with a 0
            auto e { make<CZPointerScrollEvent>() };
            e.source = CZPointerScrollEvent::Finger;
            e.hasX = e.hasY = true;
            send(e);
            leave();
            break;
        }
        default:
            break;
        }

        stopTimers();
        state = State::Done;
    }

    void reset() noexcept
    {
        stopTimers();
        state = State::Idle;
        second.reset();
        scene.reset();
        target.reset();
        scroll.reset();
        device.reset();
        scrollables.clear();
        moved = dragging = false;
        std::erase_if(handlers, [this](const Handler &handler) { return !handler.node || handler.gesture == gesture; });
    }

    /* --------------------------------- Actions --------------------------------- */

    template <class T>
    T make() const noexcept
    {
        T event {};
        event.touchId = first.id;
        event.device = device;
        event.serial = downSerial; // E.g. to move the window
        event.ms = ms;
        event.us = us;
        return event;
    }

    template <class T>
    void send(const T &event) noexcept
    {
        steps.push_back([event] { CZCore::Get()->sendEvent(event, *AKApp::Get()); });
    }

    void enter(SkPoint pos) noexcept
    {
        auto e { make<CZPointerEnterEvent>() };
        e.pos = pos;
        steps.push_back([this, e] {
            if (scene)
                CZCore::Get()->sendEvent(e, *scene);
        });
    }

    void leave() noexcept
    {
        send(make<CZPointerLeaveEvent>());
    }

    void button(UInt32 button, bool pressed, UInt32 serial) noexcept
    {
        auto e { make<CZPointerButtonEvent>() };
        e.button = button;
        e.pressed = pressed;
        e.serial = serial;
        send(e);
    }

    void press() noexcept
    {
        pressTimer.stop();
        state = State::Pressed;
        dragging = false;
        enter(first.start);
        button(BTN_LEFT, true, downSerial);
    }

    void move() noexcept
    {
        auto e { make<CZPointerMoveEvent>() };
        e.pos = first.pos;
        send(e);
    }

    void drag() noexcept
    {
        holdTimer.stop();
        dragging = true;
        move();
    }

    // Not a click: the pointer leaves first, so what's only clicked with the pointer over it isn't
    void cancelPress() noexcept
    {
        steps.push_back([this] {
            AKNode *node { scene ? scene->pointerGrab() : nullptr };

            if (!node && scene)
                node = scene->pointerFocus();

            CZCore::Get()->sendEvent(make<CZPointerLeaveEvent>(), *AKApp::Get());
            releaseCancelled(node);
        });
        steps.push_back([this] { dropGrab(); });
    }

    void releaseCancelled(AKNode *node) noexcept
    {
        released.reset(node);
        auto e { std::make_shared<CZPointerButtonEvent>(make<CZPointerButtonEvent>()) };
        e->button = BTN_LEFT;
        e->pressed = false;
        e->cancelled = true;

        for (; node; node = node->parent())
            CZCore::Get()->postEvent(e, *node);
    }

    // In case it didn't on the release
    void dropGrab() noexcept
    {
        if (released && released->scene() && released->scene()->pointerGrab() == released)
            released->scene()->setPointerGrab(nullptr);
    }

    // Grabbed by a node that uses the finger for itself
    bool keepsFinger() const noexcept
    {
        const AKNode *grab { scene ? scene->pointerGrab() : nullptr };
        return grab && !grab->userCaps.has(AKNode::UCTouchScroll);
    }

    AKNode *findScrollable(SkVector direction) const noexcept
    {
        for (const auto &node : scrollables)
            if (node && node->scene() && (node->userCaps.has(AKNode::UCTouchScrollEvents) ||
                dynamic_cast<AKTouchScrollable*>(node.get())->canTouchScroll(direction)))
                return node;

        return nullptr;
    }

    AKTouchScrollable *current() const noexcept
    {
        return scroll && scroll->scene() ? dynamic_cast<AKTouchScrollable*>(scroll.get()) : nullptr;
    }

    void beginScroll(AKNode *node, SkVector direction) noexcept
    {
        stopTimers();

        if (node->userCaps.has(AKNode::UCTouchScrollEvents))
        {
            state = State::ScrollEvents;
            lastCenter = center();
            enter(first.start);
            return;
        }

        state = State::Scroll;
        scroll.reset(node);
        steps.push_back([this, pos = center(), us = us, direction] {
            if (auto *scrollable { current() })
                scrollable->touchScrollBegin(pos, us, direction);
        });
    }

    void endScroll(bool momentum) noexcept
    {
        steps.push_back([this, momentum, us = us] {
            if (auto *scrollable { current() })
                scrollable->touchScrollEnd(momentum, us);
        });
    }

    void pinch() noexcept
    {
        auto e { make<CZPointerPinchUpdateEvent>() };
        e.fingers = 2;
        e.delta = e.deltaUnaccelerated = center() - lastCenter;
        e.scale = distance() / pinchDistance;
        e.rotation = std::remainder(angle() - lastAngle, 360.f);
        lastCenter = center();
        lastAngle = angle();
        send(e);
    }

    void scrollEvents() noexcept
    {
        const SkVector delta { center() - lastCenter };
        lastCenter = center();

        // Like a touchpad, but as much as the fingers moved
        auto e { make<CZPointerScrollEvent>() };
        e.source = CZPointerScrollEvent::Finger;
        e.hasX = delta.x() != 0.f;
        e.hasY = delta.y() != 0.f;
        e.axes = delta * (-1.f / AKTheme::ScrollKineticSpeed);

        if (e.hasX || e.hasY)
            send(e);
    }

    /* --------------------------------- Fingers --------------------------------- */

    Finger *find(Int32 id) noexcept
    {
        if (state == State::Idle)
            return nullptr;

        if (first.id == id)
            return &first;

        return second && second->id == id ? &*second : nullptr;
    }

    SkPoint center() const noexcept { return second ? (first.pos + second->pos) * 0.5f : first.pos; }
    SkScalar distance() const noexcept { return (second->pos - first.pos).length(); }
    SkScalar angle() const noexcept
    {
        const SkVector v { second->pos - first.pos };
        return SkRadiansToDegrees(std::atan2(v.y(), v.x()));
    }

    void stopTimers() noexcept
    {
        pressTimer.stop();
        holdTimer.stop();
    }

    AKTouch &touch;
    State state { State::Idle };
    std::deque<Input> inputs;
    std::deque<std::function<void()>> steps;
    bool scheduled { false };

    std::vector<Int32> active;    // Lifted ones are removed
    Finger first;
    std::optional<Finger> second;
    bool moved { false };         // Since handleMove()
    bool dragging { false };      // Pressed and moved past the slop
    CZWeak<AKScene> scene;
    CZWeak<AKNode> target;        // Under the first one
    CZWeak<AKNode> released;
    CZWeak<AKNode> scroll;        // The one being scrolled
    std::vector<CZWeak<AKNode>> scrollables; // Under the first finger, from the innermost one
    std::shared_ptr<CZInputDevice> device;

    // Of the latest input
    UInt32 downSerial { 0 }, serial { 0 }, ms { 0 };
    UInt64 us { 0 };

    SkPoint lastCenter { 0.f, 0.f };
    SkScalar pinchDistance { 1.f }, lastAngle { 0.f };

    UInt32 nextGesture { 0 };     // The one of the fingers on the screen
    UInt32 gesture { 0 };         // The one being handled, which may be behind
    std::vector<Handler> handlers;
    CZTimer pressTimer, holdTimer;
};

AKTouch::AKTouch() noexcept : m_imp(std::make_unique<Imp>(*this)) {}
AKTouch::~AKTouch() noexcept { notifyDestruction(); }

const AKTouchPoint *AKTouch::point(Int32 id) const noexcept
{
    const auto it { std::find_if(m_points.begin(), m_points.end(), [id](const auto &point) { return point.id() == id; }) };
    return it == m_points.end() ? nullptr : &*it;
}

const AKTouchPoint *AKTouch::pointOf(const CZEvent &event) const noexcept
{
    switch (event.type())
    {
    case CZEvent::Type::TouchDown:
        return point(static_cast<const CZTouchDownEvent&>(event).id);
    case CZEvent::Type::TouchMove:
        return point(static_cast<const CZTouchMoveEvent&>(event).id);
    case CZEvent::Type::TouchUp:
        return point(static_cast<const CZTouchUpEvent&>(event).id);
    case CZEvent::Type::TouchCancel:
        return point(static_cast<const CZTouchCancelEvent&>(event).id);
    default:
        return nullptr;
    }
}

void AKTouch::downEvent(const CZTouchDownEvent &event, AKScene &scene) noexcept
{
    m_history.down = event;
    m_everUsed = true;

    // Those that will never be lifted: their scene is gone, or their id is being used again
    for (size_t i = 0; i < m_points.size();)
    {
        if (!m_points[i].scene() || m_points[i].id() == event.id)
            remove(m_points[i].id(), event);
        else
            i++;
    }

    if (m_points.empty())
        m_imp->nextGesture++;

    AKTouchPoint point;
    point.m_id = event.id;
    point.m_pos = point.m_startPos = event.localPos;
    point.m_scene.reset(&scene);
    point.m_node.reset(scene.nodeAt(event.localPos));
    m_points.push_back(point);

    m_imp->push({
        .type = Imp::Input::Type::Down, .id = event.id, .pos = event.localPos, .scene = point.m_scene, .node = point.m_node,
        .device = event.device, .serial = event.serial, .ms = event.ms, .us = event.us });
}

void AKTouch::inputEvent(const CZEvent &event) noexcept
{
    switch (event.type())
    {
    case CZEvent::Type::TouchMove:
    {
        const auto &e { static_cast<const CZTouchMoveEvent&>(event) };
        const auto it { std::find_if(m_points.begin(), m_points.end(), [&e](const auto &point) { return point.id() == e.id; }) };

        if (it == m_points.end())
            return;

        m_history.move = e;
        it->m_pos = e.localPos;
        m_imp->push(Imp::Input::Type::Move, e, e.id, e.localPos);

        if (AKScene *scene { it->scene() })
            CZCore::Get()->sendEvent(e, *scene);
        break;
    }
    case CZEvent::Type::TouchUp:
    {
        const auto &e { static_cast<const CZTouchUpEvent&>(event) };
        const AKTouchPoint *point { this->point(e.id) };

        if (!point)
            return;

        m_history.up = e;
        m_imp->push(Imp::Input::Type::Up, e, e.id);

        if (AKScene *scene { point->scene() })
            CZCore::Get()->sendEvent(e, *scene);

        std::erase_if(m_points, [&e](const auto &point) { return point.id() == e.id; });
        break;
    }
    case CZEvent::Type::TouchCancel:
    {
        const auto &e { static_cast<const CZTouchCancelEvent&>(event) };
        m_history.cancel = e;

        if (e.id >= 0)
            remove(e.id, e);
        else
            while (!m_points.empty())
                remove(m_points.front().id(), e);
        break;
    }
    case CZEvent::Type::TouchFrame:
        m_imp->push(Imp::Input::Type::Frame, static_cast<const CZInputEvent&>(event), 0);
        break;
    default:
        break;
    }
}

void AKTouch::remove(Int32 id, const CZInputEvent &event) noexcept
{
    const AKTouchPoint *point { this->point(id) };

    if (!point)
        return;

    CZTouchCancelEvent e {};
    e.id = id;
    e.device = event.device;
    e.ms = event.ms;
    e.us = event.us;
    m_imp->push(Imp::Input::Type::Cancel, e, id);

    if (AKScene *scene { point->scene() })
        CZCore::Get()->sendEvent(e, *scene);

    std::erase_if(m_points, [id](const auto &point) { return point.id() == id; });
}

void AKTouch::setHandledBy(AKNode &node, bool handled) noexcept
{
    auto &handlers { m_imp->handlers };
    std::erase_if(handlers, [&node](const auto &handler) { return handler.node.get() == &node; });

    if (handled)
        handlers.push_back({ CZWeak<AKNode>(&node), m_imp->nextGesture });
}

bool AKTouch::handledBy(const AKNode &node) const noexcept
{
    return std::any_of(m_imp->handlers.begin(), m_imp->handlers.end(), [&node](const auto &handler) { return handler.node.get() == &node; });
}

void AKTouch::pointerLost() noexcept
{
    m_pointerId.reset();
    m_imp->schedule();
}

bool AKTouch::event(const CZEvent &event) noexcept
{
    if (event.type() != StepEvent::StepType)
        return AKObject::event(event);

    m_imp->run();
    return true;
}
