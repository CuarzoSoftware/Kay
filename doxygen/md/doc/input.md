# Event System {#events_page}

The **Cuarzo Framework** event system (including **Kay**) is heavily inspired by **Qt**.

**CZObjects** or more specifically in this context, **AKNode** (a subclass of **AKObject**) react to events through **virtual methods**. The base class `CZObject` defines a **protected virtual** method named `event()`, which handles all incoming events. Events (`CZEvent`) can be dispatched to an object either **directly** via this method, or preferably through helper functions like `CZCore::sendEvent()`, `CZCore::postEvent()`, or `CZSafeEventQueue`.

A typical `event()` implementation uses a `switch`/`case` structure to delegate events to more specific handlers.
For example, sending a `CZKeyboardKeyEvent` to an `AKNode` will route it through `event()`, which will then invoke `AKNode::keyboardKeyEvent()`.

Although it's technically possible to call `event()` directly, it is **not recommended**. Much like in Qt, objects can **install event filters** on other objects. When an event is sent to a target, it is first passed to the event filter via `eventFilter()`. The filter has the option to inspect the event and even **stop its propagation** but this mechanism only works if `event()` isn't called directly.

- `CZCore::sendEvent()` is lightweight and delivers the event **immediately** to the target object. However, it's potentially **dangerous** if the event leads to object destruction, specially when iterating a node tree.
- `CZCore::postEvent()` safely queues events to be dispatched later by `CZCore::dispatch()`. If a target object is destroyed before dispatch, the event is simply discarded, making it safe.
- `CZSafeEventQueue` behaves similarly, queuing events with **weak references** to target objects, but events are manually dispatched using `CZSafeEventQueue::dispatch()`.
  (Internally, `CZCore::postEvent()` uses this safe queue.)

## Input Events

Kay does not include input backends and expects instead to be fed with them. An exception to this is when using Marco, since Marco handles this itself.
If you are using Kay with Louvre, SRM, or in other context you need feed events manually.

Events are typically sent to AKApp, which then dispatches it to the apropiate AKScene and the AKScene to one or more AKNodes, however each event types have specific handling which are described below.

## Pointer Events

In **Kay**, an `AKScene` can be thought of as a window, and as such, it can be **focused**. To focus a scene, you must send a `CZPointerEnterEvent` to the desired `AKScene`. This will assign the scene to `AKApp::pointer().focus()`. Only one scene can be focused at a time.

Once a scene is focused, all subsequent pointer events should be sent to `AKApp`, which will internally dispatch them to the focused scene.
To remove focus, or to change focus to another scene, you should first send a `CZPointerLeaveEvent` to `AKApp`.

Both `CZPointerEnterEvent` and `CZPointerMoveEvent` have a `pos` attribute, which should represent the pointer's position in **world coordinates**. This allows the `AKScene` to correctly route the event to the appropriate `AKNode`.

Each scene manages and exposes information about its currently focused nodes.

> ⚠️ Note: Events received by `AKNodes` might not directly match the ones originally sent. For example, `AKScene` may synthesize its own enter/leave events for nodes internally.

## Tablet Events

The tools of a graphics tablet (e.g. a pen) follow the **same focus model** as the pointer: send a `CZTabletToolEnterEvent` to an `AKScene` to focus it, and then the rest (`CZTabletToolMoveEvent`, `CZTabletToolTipEvent`, `CZTabletToolButtonEvent` and `CZTabletToolLeaveEvent`) to `AKApp`. A `CZTabletToolProximityEvent`, also sent to `AKApp`, tells that a tool came near the tablet or was moved away. In **Marco** all of this is already done.

`AKApp::tablet()` (see `AKTablet`) keeps the current tool, whether its tip is down, the focused scene and the event history.

There is a **single cursor**: while a tool is over a scene, `AKPointer::pos()`, `AKPointer::focus()`, `AKScene::pointerFocus()` and `AKScene::pointerGrab()` are the tool's too, and pointer events are ignored. So `AKNode::grabPointer()` also works for drags with a pen, and `AKNode::setCursor()` sets its cursor.

### State of the Tool

All of these events, and the pointer events made from them, have the complete state of the tool in `CZInputEvent::pen` (a `CZTabletToolSample`, `nullptr` in the events of a mouse):

| Member | Value |
|---|---|
| `tool` | The physical tool, a `CZTabletTool` |
| `changedAxes` | What changed since the previous event |
| `tipDown` | Whether the tip is touching the tablet |
| `pressure` | From 0 to 1 |
| `distance` | From the tablet, from 0 to 1 (no physical unit) |
| `tilt` | In degrees along each axis, positive towards the right and the bottom |
| `rotation` | Around its own axis, in degrees clockwise |
| `slider` | From -1 to 1, e.g. the one of an airbrush |
| `wheelDegrees`, `wheelClicks` | How much its wheel turned since the previous event |

Every value is the current one, also those that didn't change. Few tools have all of them: `CZTabletTool::caps` tells which ones, and the rest keep their default. E.g. a tool without `CZTabletTool::Pressure` always has a pressure of 0, also while it draws.

`CZTabletTool::type` tells what it is. Each end of a pen is a **tool of its own**, so turning it around to erase changes `AKTablet::tool()` to one of type `CZTabletTool::Eraser`, usually before it touches (see `AKTablet::onToolChanged`). The same object is used each time a tool comes back, so it can be the key to remember something for each one, e.g. its brush.

### Handlers

Nodes get tablet events in their own handlers, whose default implementation **treats the tool as a pointer**, so nodes that only handle pointer events work with a pen too:

| Handler | Default |
|---|---|
| `AKNode::tabletEnterEvent()` | `AKNode::pointerEnterEvent()` |
| `AKNode::tabletMoveEvent()` | `AKNode::pointerMoveEvent()` if it moved, `AKNode::pointerScrollEvent()` if its wheel turned |
| `AKNode::tabletTipEvent()` | `AKNode::pointerButtonEvent()` with the left button |
| `AKNode::tabletButtonEvent()` | `AKNode::pointerButtonEvent()` with the right or middle button |
| `AKNode::tabletLeaveEvent()` | `AKNode::pointerLeaveEvent()` |

Those pointer events keep `pen`, so a simple canvas needs a single handler:

```cpp
void Canvas::pointerMoveEvent(const CZPointerMoveEvent &e)
{
    stroke(e.pos, e.pen ? e.pen->pressure : 1.f);
}
```

The node doesn't get the changes of pressure alone this way, with the pen still. Override the tablet handlers to get every change, or to treat a pen differently from the mouse:

```cpp
void Canvas::tabletTipEvent(const CZTabletToolTipEvent &e)
{
    if (e.down)
        beginStroke(e.pen->tool->type == CZTabletTool::Eraser);
    else
        endStroke();

    grabPointer(e.down); // The stroke goes on outside of the node
}

void Canvas::tabletMoveEvent(const CZTabletToolMoveEvent &e)
{
    if (!e.pen->tipDown)
        return;

    const SkPoint pos { e.pos - SkPoint::Make(worldRect().x(), worldRect().y()) };
    const bool hasPressure { e.pen->tool->caps.has(CZTabletTool::Pressure) };
    addPoint(pos, hasPressure ? e.pen->pressure : 1.f, e.pen->tilt);
}

void Canvas::tabletButtonEvent(const CZTabletToolButtonEvent &e)
{
    if (e.pressed && e.button == BTN_STYLUS)
        showBrushes();
}
```

- Don't call the base implementation: it means "also treat it as a pointer", and a canvas that handles both would draw each stroke twice.
- Override the move, tip and button handlers together, otherwise the presses of one kind are mixed with the moves of the other. Enter and leave can usually stay as they are, which keeps the hover looks.
- Take the position from the event, in world coordinates like the pointer's. `AKNode::pointerPos()` is the latest one, so a fast stroke would lose points.
- The parents of the node get the events too and convert their own: handling them in a node doesn't change what its parents get.

To know which event caused something without caring about the device (e.g. for the serial of a popup) use `AKApp::latestInput()`.

> ⚠️ Note: Event filters installed on `AKApp` or on an `AKScene` see the tablet events, not the pointer events made from them. Those installed on a node see both.

### Pads

The buttons, rings, strips and dials of a tablet work like keyboard shortcuts: they are sent to `AKApp` and go to the **node with keyboard focus** and its parents, even with the pen away from the tablet. All of them are `CZTabletPadEvent`s:

| Event | What it tells |
|---|---|
| `CZTabletPadButtonEvent` | `button` (its index, from 0) was `pressed` or released |
| `CZTabletPadRingEvent` | Position on a ring in `degrees`, clockwise from the top, or `stopped` when the finger is lifted |
| `CZTabletPadStripEvent` | Position on a strip (`pos`, from 0 to 1), or `stopped` when the finger is lifted |
| `CZTabletPadDialEvent` | How much a dial turned: `delta120`, 120 per step |
| `CZTabletPadModeEvent` | The `mode` of a `group` changed |

There are no dedicated handlers, nodes and windows handle them in their `event()`:

```cpp
bool Canvas::event(const CZEvent &e) noexcept
{
    if (e.type() == CZEvent::Type::TabletPadRing)
    {
        const auto &ring { static_cast<const CZTabletPadRingEvent&>(e) };

        if (!ring.stopped)
            setBrushAngle(ring.degrees);

        return true;
    }

    return AKNode::event(e);
}
```

If no node has keyboard focus only the scene gets them, so use an event filter on it (or on `AKApp`) for app-wide shortcuts. The release of a button always goes to the node that got its press, also if the focus changed meanwhile.

`CZInputDevice::padInfo` of the event's `device` tells how many controls the pad has and how they are grouped. Groups may have **modes**: `CZTabletPadEvent::mode` is the current one, so a single ring can e.g. zoom in one mode and scroll in another.

> ⚠️ Note: The compositor may keep some controls for itself. E.g. in **Crystals** the user can choose what each button does, and apps only get those left as "Set by the App".

In **Marco**, `MApp::tabletDevices()` lists the tablets and pads that are connected.

## Keyboard Events

Keyboard events follow the **same focus model** as pointer events. However, a `CZKeymap` is required to fill fields such as the **key symbol** and the UTF-8 character produced via a **compose table**.

`CZCore` (which must be initialized before creating an `AKApp`) provides a default keymap, and you can replace or configure it as needed.

In **Louvre** and **Marco**, key events are already fully populated, so you don’t need to worry. But in other contexts, you should **first feed the raw key event** (key code and pressed state) into `CZKeymap::feed()` to populate the remaining fields before passing the event to `AKApp` or `AKScene`.

Some `AKNode` components, such as `AKTextInput`, rely on that additional key information to function correctly.

`CZKeymap` can also be used to **configure key repeat behavior** (delay and interval settings).

## Touch Events

Each finger on a touch screen is a **touch point** with a focus of its own: the node where it lands gets all its events until it's lifted, wherever it goes. Send the `CZTouchDownEvent` to the `AKScene` under the finger and the rest (`CZTouchMoveEvent`, `CZTouchUpEvent`, `CZTouchCancelEvent` and `CZTouchFrameEvent`) to `AKApp`. In **Marco** all of this is already done.

The `localPos` of the down and move events must be the position in **world coordinates**, like that of the pointer. A `CZTouchFrameEvent` is needed after each group of events: what the fingers do together is decided then.

`AKApp::touch()` (see `AKTouch`) keeps the current touch points (`AKTouchPoint`: their id, position, scene and node) and the event history.

### Fingers as a Pointer

Unless a node handles touch events itself, `AKTouch` treats the first finger as a pointer, so nodes that only handle pointer events work with fingers too:

| Gesture | What the nodes get |
|---|---|
| Tap | Enter, left button pressed and released, leave |
| Drag, over something that scrolls in that direction | Nothing, it scrolls (see `AKTouchScrollable`) |
| Drag, anywhere else | Moves with the left button pressed |
| Hold still | Right button pressed and released |
| Pinch with two fingers | `CZPointerPinchBeginEvent`, `CZPointerPinchUpdateEvent` and `CZPointerPinchEndEvent`, as from a touchpad |
| Drag two fingers | It scrolls, or `CZPointerScrollEvent` as from a touchpad if there's no `AKTouchScrollable` |

All those pointer events have `CZInputEvent::touchId`, which is empty in those of a mouse or a pen. Meanwhile `AKPointer::pos()` and `AKPointer::focus()` are the finger's, and the events of the mouse are ignored. The pointer leaves when the finger is lifted: nothing is left hovered.

The left button isn't pressed right when the finger lands, but once it's clear that it isn't going to scroll: a moment later, when it's lifted or when it moves in a direction that doesn't scroll. If the finger starts scrolling after that, the node gets a leave event and a release with `CZPointerButtonEvent::cancelled`, which must not count as a click:

```cpp
void Item::pointerButtonEvent(const CZPointerButtonEvent &e)
{
    if (e.button != BTN_LEFT)
        return;

    const bool clicked { m_pressed && !e.pressed && !e.cancelled };
    m_pressed = e.pressed;

    if (clicked)
        onClick.notify();
}
```

Nodes that already forget the press in `AKNode::pointerLeaveEvent()`, or check `AKNode::isPointerOver()` on the release, don't need to check it.

### Scrolling or Dragging

`AKScroll`, and everything based on it, scrolls with a finger. A node that **grabs the pointer** when it's pressed (see `AKNode::grabPointer()`) keeps the finger instead, e.g. a slider. `AKNode::userCaps` changes what happens:

| Capability | Effect |
|---|---|
| `AKNode::UCTouchScroll` | Dragging it scrolls, even if it grabbed the pointer (e.g. `AKButton`) |
| `AKNode::UCTouchDrag` | Dragging it never scrolls, not even right after touching it (e.g. `AKScrollBar`) |
| `AKNode::UCTouchHold` | Holding it isn't a right click, it stays pressed (e.g. a menu) |
| `AKNode::UCTouchScrollEvents` | Dragging it sends it `CZPointerScrollEvent` as from a touchpad |

A node that scrolls its content on its own in `AKNode::pointerScrollEvent()` only needs `AKNode::UCTouchScrollEvents` to do it with one finger too. If it also grabs the pointer when it's pressed (e.g. to select text), it keeps the finger when it's held a moment before moving it. For full control, it can inherit `AKTouchScrollable` instead.

### Handlers

Override the touch handlers to use the fingers directly, e.g. all of them at once:

```cpp
void Piano::touchDownEvent(const CZTouchDownEvent &e)
{
    m_notes[e.id] = noteAt(e.localPos);
    play(m_notes[e.id]);
}

void Piano::touchUpEvent(const CZTouchUpEvent &e)
{
    stop(m_notes[e.id]);
    m_notes.erase(e.id);
}

void Piano::touchCancelEvent(const CZTouchCancelEvent &e)
{
    stop(m_notes[e.id]);
    m_notes.erase(e.id);
}
```

- Don't call the base implementation of `AKNode::touchDownEvent()`: it means "also treat it as a pointer". Without it, the node gets no pointer events made from a finger, and dragging it doesn't scroll what it's in.
- Handle `AKNode::touchCancelEvent()` too: it replaces the up event when the finger is taken away, e.g. by the compositor. Nodes always get it for a single touch point, with its id.
- The parents of the node get the events too.

> ⚠️ Note: Event filters installed on `AKApp` see the touch events, and the pointer events made from them except the enter event, which is sent to the `AKScene`.

## Event Propagation

As explained earlier, `AKScene` is responsible for managing node focus and dispatching events to the appropriate nodes. However, instead of delivering the event solely to the focused node, it propagates the event **up through the node’s parent hierarchy**, all the way to the root node.

## Event History

`AKApp` maintains a history of all received events.
See `AKApp::pointer()`, `AKApp::tablet()`, `AKApp::touch()` and `AKApp::keyboard()` for more details.
