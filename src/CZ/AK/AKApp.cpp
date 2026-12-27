#include <CZ/Core/Events/CZEvent.h>
#include <CZ/AK/AKApp.h>
#include <CZ/AK/AKScene.h>
#include <CZ/AK/AKLog.h>

#include <CZ/Ream/RCore.h>
#include <CZ/Core/CZCore.h>
#include <CZ/Core/CZKeymap.h>

#include <CZ/skia/ports/SkFontMgr_fontconfig.h>
#include <CZ/AssetBroker/ABGenerators.h>

#include <algorithm>

using namespace CZ;

static std::weak_ptr<AKApp> s_app;

AKApp::AKApp(std::shared_ptr<CZCore> cuarzo, std::shared_ptr<RCore> ream) noexcept : m_cuarzo(cuarzo), m_ream(ream)
{
    m_fontManager = SkFontMgr_New_FontConfig(nullptr);
    assert("Failed to create the font manager" && m_fontManager);
    m_fontCollection = sk_make_sp<skia::textlayout::FontCollection>();
    m_fontCollection->setDefaultFontManager(m_fontManager);
    m_fontCollection->enableFontFallback();

    // In-process glyphs (AKIconFont through the AssetBroker) use the same fonts
    ABGenerators::SetFontCollection(m_fontCollection);
}

std::shared_ptr<AKApp> AKApp::GetOrMake() noexcept
{
    if (auto app = s_app.lock())
        return app;

    auto cuarzo { CZCore::Get() };

    if (!cuarzo)
    {
        AKLog(CZFatal, CZLN, "Failed to create AKApp (missing CZCore)");
        return {};
    }

    auto ream { RCore::Get() };

    if (!ream)
    {
        AKLog(CZFatal, CZLN, "Failed to create AKApp (missing RCore)");
        return {};
    }

    auto app { std::shared_ptr<AKApp>(new AKApp(cuarzo, ream)) };
    s_app = app;
    setTheme(nullptr);
    return app;
}

std::shared_ptr<CZ::AKApp> AKApp::Get() noexcept
{
    return s_app.lock();
}

sk_sp<SkFontMgr> AKApp::fontManager() const noexcept
{
    return m_fontManager;
}

sk_sp<skia::textlayout::FontCollection> AKApp::fontCollection() const noexcept
{
    return m_fontCollection;
}

AKKeyboard &AKApp::keyboard() noexcept
{
    if (!m_keyboard)
        m_keyboard.reset(new AKKeyboard());

    return *m_keyboard.get();
}

void AKApp::pointerEvent(const CZEvent &event) noexcept
{
    // Made from a finger (see AKTouch): the history and the pressed buttons are those of the mouse
    if (static_cast<const CZInputEvent&>(event).touchId)
    {
        if (!touch().hasPointer())
            return;

        if (event.type() == CZEvent::Type::PointerMove)
        {
            touch().m_pointerMove = static_cast<const CZPointerMoveEvent&>(event);
            pointer().m_pos = touch().m_pointerMove.pos;
        }

        if (pointer().focus() && event.type() != CZEvent::Type::PointerEnter)
            core()->sendEvent(event, *pointer().focus());
        return;
    }

    // A tablet tool or a finger is the pointer: only what was pressed before it came gets its release
    if ((tablet().focus() || touch().hasPointer()) && (event.type() != CZEvent::Type::PointerButton ||
        static_cast<const CZPointerButtonEvent&>(event).pressed ||
        !pointer().m_pressed.contains(static_cast<const CZPointerButtonEvent&>(event).button)))
        return;

    switch (event.type())
    {
    case CZEvent::Type::PointerButton:
        pointer().m_history.button = static_cast<const CZPointerButtonEvent&>(event);

        if (!pointer().m_history.button.pressed)
            pointer().m_pressed.erase(pointer().m_history.button.button);
        else if (pointer().focus())
            pointer().m_pressed.insert(pointer().m_history.button.button);
        break;
    case CZEvent::Type::PointerMove:
        pointer().m_history.move = static_cast<const CZPointerMoveEvent&>(event);
        pointer().m_pos = pointer().m_history.move.pos;
        break;
    case CZEvent::Type::PointerLeave:
        pointer().m_history.leave = static_cast<const CZPointerLeaveEvent&>(event);
        break;
    case CZEvent::Type::PointerScroll:
        pointer().m_history.scroll = static_cast<const CZPointerScrollEvent&>(event);
        break;
    default:
        break;
    }

    if (pointer().focus() && event.type() != CZEvent::Type::PointerEnter)
        core()->sendEvent(event, *pointer().focus());
}

void AKApp::tabletEvent(const CZEvent &event) noexcept
{
    switch (event.type())
    {
    case CZEvent::Type::TabletToolProximity:
    {
        const auto &e { static_cast<const CZTabletToolProximityEvent&>(event) };
        tablet().m_history.proximity = e;

        if (e.in)
            tablet().setTool(e.pen ? e.pen->tool : nullptr);
        else if (!e.pen || e.pen->tool == tablet().tool())
            tablet().setTool(nullptr);
        return; // It's about the tablet, not about what's under the tool
    }
    case CZEvent::Type::TabletToolMove:
        tablet().m_history.move = static_cast<const CZTabletToolMoveEvent&>(event);
        tablet().m_pos = tablet().m_history.move.pos;

        if (tablet().focus())
            pointer().m_pos = tablet().m_pos;
        break;
    case CZEvent::Type::TabletToolTip:
        tablet().m_history.tip = static_cast<const CZTabletToolTipEvent&>(event);
        tablet().m_isDown = tablet().m_history.tip.down && tablet().focus();
        break;
    case CZEvent::Type::TabletToolButton:
        tablet().m_history.button = static_cast<const CZTabletToolButtonEvent&>(event);
        break;
    case CZEvent::Type::TabletToolLeave:
        tablet().m_history.leave = static_cast<const CZTabletToolLeaveEvent&>(event);
        break;
    case CZEvent::Type::TabletPadButton:
    case CZEvent::Type::TabletPadRing:
    case CZEvent::Type::TabletPadStrip:
    case CZEvent::Type::TabletPadDial:
    case CZEvent::Type::TabletPadMode:
        padEvent(static_cast<const CZTabletPadEvent&>(event));
        return;
    default:
        return;
    }

    if (tablet().focus())
        core()->sendEvent(event, *tablet().focus());
}

void AKApp::padEvent(const CZTabletPadEvent &event) noexcept
{
    auto &history { tablet().m_history };
    UInt32 index { 0 };
    bool begins { false }, ends { false };

    switch (event.type())
    {
    case CZEvent::Type::TabletPadButton:
        history.padButton = static_cast<const CZTabletPadButtonEvent&>(event);
        index = history.padButton.button;
        begins = history.padButton.pressed;
        ends = !begins;
        break;
    case CZEvent::Type::TabletPadRing:
        history.padRing = static_cast<const CZTabletPadRingEvent&>(event);
        index = history.padRing.ring;
        ends = history.padRing.stopped;
        begins = !ends && history.padRing.source == CZTabletPadEvent::Finger; // Others can't be lifted
        break;
    case CZEvent::Type::TabletPadStrip:
        history.padStrip = static_cast<const CZTabletPadStripEvent&>(event);
        index = history.padStrip.strip;
        ends = history.padStrip.stopped;
        begins = !ends && history.padStrip.source == CZTabletPadEvent::Finger;
        break;
    case CZEvent::Type::TabletPadDial:
        history.padDial = static_cast<const CZTabletPadDialEvent&>(event);
        break;
    default:
        history.padMode = static_cast<const CZTabletPadModeEvent&>(event);
        break;
    }

    auto &holds { tablet().m_padHolds };
    const auto it { std::find_if(holds.begin(), holds.end(), [&event, index](const auto &hold) {
        return hold.type == event.type() && hold.index == index && hold.device == event.device;
    }) };

    CZWeak<AKScene> scene;

    if (it != holds.end() && (begins || ends))
    {
        scene = it->scene;
        tablet().m_padTarget = it->node;

        if (ends)
            holds.erase(it);
    }
    // Released, but nothing got the press
    else if (ends)
        return;
    else
    {
        scene = keyboard().m_focus;
        tablet().m_padTarget.reset(scene ? scene->keyboardFocus() : nullptr);

        if (begins)
            holds.push_back({ event.device, event.type(), index, scene, tablet().m_padTarget });
    }

    if (scene)
        core()->sendEvent(event, *scene);

    tablet().m_padTarget.reset();
}

bool AKApp::event(const CZEvent &event) noexcept
{
    if (event.isPointerEvent())
        pointerEvent(event);
    else if (event.isTabletEvent())
        tabletEvent(event);
    else if (event.isTouchEvent())
        touch().inputEvent(event);
    else if (event.isKeyboardEvent())
    {
        switch (event.type())
        {
        case CZEvent::Type::KeyboardKey:
            keyboard().m_history.key = (CZKeyboardKeyEvent&)event;
            break;
        case CZEvent::Type::KeyboardModifiers:
            keyboard().m_history.modifiers = (CZKeyboardModifiersEvent&)event;
            CZCore::Get()->keymap()->updateModifiers(
                keyboard().m_history.modifiers.modifiers.depressed,
                keyboard().m_history.modifiers.modifiers.latched,
                keyboard().m_history.modifiers.modifiers.locked,
                keyboard().m_history.modifiers.modifiers.group);
            break;
        case CZEvent::Type::KeyboardLeave:
            keyboard().m_history.leave = (CZKeyboardLeaveEvent&)event;
            break;
        default:
            break;
        }

        if (keyboard().focus() && event.type() != CZEvent::Type::KeyboardEnter)
            core()->sendEvent(event, *keyboard().focus());
    }

    return AKObject::event(event);
}

void AKApp::setKeyboard(AKKeyboard *keyboard) noexcept
{
    if (m_keyboard.get() == keyboard)
        return;

    m_keyboard.reset(keyboard);
}

const CZInputEvent &AKApp::latestInput() noexcept
{
    const CZInputEvent *latest { &pointer().history().button };

    // Serials grow with each event (and wrap around)
    const auto consider { [&latest](const CZInputEvent &event) {
        if (Int32(UInt32(event.serial) - UInt32(latest->serial)) > 0)
            latest = &event;
    } };

    consider(keyboard().history().key);

    if (tablet().history().tip.pen)
        consider(tablet().history().tip);

    if (tablet().history().button.pen)
        consider(tablet().history().button);

    if (touch().m_everUsed)
    {
        consider(touch().history().down);
        consider(touch().history().up);
    }

    return *latest;
}
