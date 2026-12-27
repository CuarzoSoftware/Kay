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

`CZInputEvent::pen` has the complete state of the tool: pressure, tilt, etc. `AKApp::tablet()` keeps the current tool, the focused scene and the event history.

There is a **single cursor**: while a tool is over a scene, `AKPointer::pos()`, `AKPointer::focus()`, `AKScene::pointerFocus()` and `AKScene::pointerGrab()` are the tool's too, and pointer events are ignored.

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

Override the tablet handlers to get every change (e.g. of the pressure alone), or to treat a pen differently from the mouse. Don't call the base implementation then: it means "also treat it as a pointer".

> ⚠️ Note: Event filters installed on `AKApp` or on an `AKScene` see the tablet events, not the pointer events made from them. Those installed on a node see both.

### Pads

The buttons, rings, strips and dials of a tablet (`CZTabletPadEvent`) work like keyboard shortcuts: they are sent to `AKApp` and go to the **node with keyboard focus** and its parents, even with the pen away from the tablet. There are no dedicated handlers, nodes and windows handle them in their `event()`:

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

`CZInputDevice::padInfo` of the event's `device` tells how many controls the pad has and how they are grouped. Groups may have **modes**: `CZTabletPadEvent::mode` is the current one, and a `CZTabletPadModeEvent` tells when it changes.

## Keyboard Events

Keyboard events follow the **same focus model** as pointer events. However, a `CZKeymap` is required to fill fields such as the **key symbol** and the UTF-8 character produced via a **compose table**.

`CZCore` (which must be initialized before creating an `AKApp`) provides a default keymap, and you can replace or configure it as needed.

In **Louvre** and **Marco**, key events are already fully populated, so you don’t need to worry. But in other contexts, you should **first feed the raw key event** (key code and pressed state) into `CZKeymap::feed()` to populate the remaining fields before passing the event to `AKApp` or `AKScene`.

Some `AKNode` components, such as `AKTextInput`, rely on that additional key information to function correctly.

`CZKeymap` can also be used to **configure key repeat behavior** (delay and interval settings).

## Touch Events

TODO

## Event Propagation

As explained earlier, `AKScene` is responsible for managing node focus and dispatching events to the appropriate nodes. However, instead of delivering the event solely to the focused node, it propagates the event **up through the node’s parent hierarchy**, all the way to the root node.

## Event History

`AKApp` maintains a history of all received events.
See `AKApp::pointer()`, `AKApp::tablet()` and `AKApp::keyboard()` for more details.
