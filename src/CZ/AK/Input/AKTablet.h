#ifndef CZ_AKTABLET_H
#define CZ_AKTABLET_H

#include <CZ/AK/AKObject.h>
#include <CZ/Core/CZWeak.h>
#include <CZ/Core/CZTabletTool.h>
#include <CZ/Core/Events/CZTabletToolProximityEvent.h>
#include <CZ/Core/Events/CZTabletToolEnterEvent.h>
#include <CZ/Core/Events/CZTabletToolLeaveEvent.h>
#include <CZ/Core/Events/CZTabletToolMoveEvent.h>
#include <CZ/Core/Events/CZTabletToolTipEvent.h>
#include <CZ/Core/Events/CZTabletToolButtonEvent.h>
#include <CZ/Core/Events/CZTabletPadButtonEvent.h>
#include <CZ/Core/Events/CZTabletPadRingEvent.h>
#include <CZ/Core/Events/CZTabletPadStripEvent.h>
#include <CZ/Core/Events/CZTabletPadDialEvent.h>
#include <CZ/Core/Events/CZTabletPadModeEvent.h>
#include <memory>
#include <vector>

/**
 * @brief Global state of the graphics tablet.
 *
 * Owned by AKApp (see AKApp::tablet() or the CZ::akTablet() shortcut), it's to the tools of a
 * tablet (e.g. a pen) what AKPointer is to the mouse.
 *
 * There is a single cursor: while a tool is over a scene, AKPointer::pos() and AKPointer::focus()
 * are the tool's too, and the events of the mouse are ignored. AKPointer::history() only has those of
 * the mouse.
 *
 * Nodes get the tool's events in their tablet handlers (e.g. AKNode::tabletMoveEvent()), which treat
 * it as a pointer by default.
 *
 * The events of its pad (its buttons, rings, strips and dials) work like those of the keyboard: they go to
 * AKScene::keyboardFocus() of the scene with keyboard focus and to its parents, which handle them in
 * their event().
 *
 * @ingroup AKInput
 */
class CZ::AKTablet : public AKObject
{
public:

    /**
     *  @brief Most recent tablet events handled by Kay.
     *
     *  CZInputEvent::pen is `nullptr` in those of tools that never happened, and CZInputEvent::device in
     *  those of pads.
     */
    struct EventHistory
    {
        /// The most recent event of a tool that came near the tablet or was moved away from it.
        CZTabletToolProximityEvent proximity;

        /// The most recent enter event dispatched to an AKScene.
        CZTabletToolEnterEvent enter;

        /// The most recent leave event dispatched to AKApp.
        CZTabletToolLeaveEvent leave;

        /// The most recent move event dispatched to AKApp.
        CZTabletToolMoveEvent move;

        /// The most recent tip event dispatched to AKApp.
        CZTabletToolTipEvent tip;

        /// The most recent button event dispatched to AKApp.
        CZTabletToolButtonEvent button;

        /// The most recent pad button event dispatched to AKApp.
        CZTabletPadButtonEvent padButton;

        /// The most recent pad ring event dispatched to AKApp.
        CZTabletPadRingEvent padRing;

        /// The most recent pad strip event dispatched to AKApp.
        CZTabletPadStripEvent padStrip;

        /// The most recent pad dial event dispatched to AKApp.
        CZTabletPadDialEvent padDial;

        /// The most recent pad mode event dispatched to AKApp.
        CZTabletPadModeEvent padMode;
    };

    /**
     *  @brief Most recent tablet event history.
     */
    const EventHistory &history() const noexcept { return m_history; }

    /**
     * @brief The tool near the tablet, or `nullptr` if none.
     *
     * An application only knows about it while it's over one of its windows.
     *
     * @see onToolChanged
     */
    std::shared_ptr<CZTabletTool> tool() const noexcept { return m_tool; }

    /**
     * @brief The latest position of the tool in world coordinates.
     */
    SkPoint pos() const noexcept { return m_pos; }

    /**
     * @brief The scene under the tool, or `nullptr` if none.
     *
     * The last one that received a CZTabletToolEnterEvent. The node under the tool is its
     * AKScene::pointerFocus().
     *
     * @see onFocusChanged
     */
    AKScene *focus() const noexcept { return m_focus; }

    /**
     * @brief Whether the tip of the tool is touching the tablet, over a scene.
     */
    bool isDown() const noexcept { return m_isDown; }

    /** @brief Emitted when the scene under the tool changes (see focus()). */
    CZSignal<> onFocusChanged;

    /**
     * @brief Emitted when tool() changes: one came near the tablet, was moved away or was replaced by
     *        another (e.g. to switch to the eraser before it touches).
     */
    CZSignal<> onToolChanged;

protected:
    AKTablet() = default;

private:
    friend class AKApp;
    friend class AKScene;
    void setTool(std::shared_ptr<CZTabletTool> tool) noexcept
    {
        if (m_tool == tool)
            return;

        m_tool = std::move(tool);
        onToolChanged.notify();
    }

    // A control of a pad being pressed or touched: what got it also gets its release
    struct PadHold
    {
        std::shared_ptr<CZInputDevice> device;
        CZEvent::Type type;
        UInt32 index;
        CZWeak<AKScene> scene;
        CZWeak<AKNode> node;
    };

    std::vector<PadHold> m_padHolds;
    CZWeak<AKNode> m_padTarget; // Of the event being dispatched
    CZWeak<AKScene> m_focus;
    std::shared_ptr<CZTabletTool> m_tool;
    SkPoint m_pos { 0.f, 0.f };
    bool m_isDown { false };
    EventHistory m_history {};
};

#endif // CZ_AKTABLET_H
