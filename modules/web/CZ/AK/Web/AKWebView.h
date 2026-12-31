#ifndef CZ_AKWEBVIEW_H
#define CZ_AKWEBVIEW_H

#include <CZ/AK/Nodes/AKRenderable.h>
#include <CZ/AK/AKTextInputClient.h>
#include <CZ/Core/CZSignal.h>
#include <CZ/Core/CZTimer.h>
#include <CZ/skia/core/SkPoint.h>
#include <CZ/skia/core/SkRect.h>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <wpe/webkit.h>
#include <wpe/wpe-platform.h>

namespace CZ
{
    /// An item of a menu asked for by a page.
    struct AKWebMenuItem
    {
        enum Kind { Action, Divider, Header };
        Kind kind { Action };
        std::string text {};
        bool enabled { true };
        bool checked { false };
        std::function<void()> run {};
        std::vector<AKWebMenuItem> children {}; ///< Not empty: a submenu
        WebKitContextMenuAction action { WEBKIT_CONTEXT_MENU_ACTION_NO_ACTION }; ///< What it does, in a context menu
    };

    /// A menu asked for by a page: the context menu, or the options of a @c select.
    struct AKWebMenu
    {
        std::vector<AKWebMenuItem> items;
        SkIRect anchor {};       ///< In the node. Empty (only a position) for a context menu
        bool options { false };  ///< The options of a @c select
        std::function<void()> closed {}; ///< To be called once it's closed, whether an item was chosen or not

        // What was under the pointer, in a context menu. Empty if there wasn't any
        std::string linkURI {};
        std::string imageURI {};
    };

    /// What's dragged, by its MIME type.
    using AKWebDragData = std::vector<std::pair<std::string, std::string>>;

    /// Something of a page being dragged: an image, a link, the selection, or what the page made draggable.
    struct AKWebDrag
    {
        enum Operation : UInt32 { Copy = 1, Move = 2, Link = 4 };
        AKWebDragData data {};
        UInt32 operations { 0 };          ///< The ones the page allows
        std::shared_ptr<RImage> image {}; ///< To be shown under the pointer, nullptr if there isn't any (links)
        SkISize size {};                  ///< Of the image, in the node's units
        SkIPoint hotspot {};              ///< Of the pointer, in the image

        /// The data of a type, nullptr if there isn't any.
        const std::string *find(const std::string &type) const noexcept
        {
            for (const auto &item : data)
                if (item.first == type)
                    return &item.second;
            return nullptr;
        }
    };

    class AKWebView;
    class AKWebInput;
}

/**
 * @brief A web page (WebKit).
 * @ingroup AKNodes
 *
 * In a library of its own, @c cz-kay-webview, only built if WPE WebKit is found (Kay's @c webview build option).
 *
 * The page is drawn by WebKit's own process with the same GPU as Kay, and the node draws its buffers as they are
 * (never copied), waiting for them on the GPU and only where they changed.
 *
 * It lays out the page to the size of the node, and gives it the pointer, touch and keyboard events (it takes the
 * keyboard focus when clicked). What needs a window (menus, dialogs, new pages) is asked for through its signals and
 * functions, so it doesn't depend on Marco. Pinching with a touchpad zooms the page around the pointer, unless the page
 * uses it for something else (e.g. a map). The rest of the WebKit API is available with webView().
 */
class CZ::AKWebView : public AKRenderable, public AKTextInputClient
{
public:
    /// @param related A view opened by that one's page (see createView), nullptr for a new one.
    AKWebView(AKNode *parent = nullptr, AKWebView *related = nullptr) noexcept;
    ~AKWebView() noexcept;

    /// The session (cookies, cache, storage) of the views made from now on. nullptr: WebKit's default one.
    static void SetSession(WebKitNetworkSession *session) noexcept;

    /// WebKit's view, nullptr if it couldn't be made.
    WebKitWebView *webView() const noexcept { return m_web; }

    void load(const std::string &uri) noexcept;
    std::string uri() const noexcept;
    std::string title() const noexcept;
    bool loading() const noexcept;

    /// Shows or hides it. The page of a hidden view isn't drawn, and it knows it's hidden.
    void setShown(bool shown) noexcept;
    bool shown() const noexcept { return m_shown; }

    /**
     * @brief The sides of the node covered by something else (e.g. a translucent toolbar over the page).
     *
     * The page is still drawn there when it's scrolled, but it's laid out as if they weren't: it starts below the top
     * one, its fixed elements and scroll bars stay out of them, and so does what it scrolls to. 0 by default.
     */
    void setObscuredInsets(Int32 top, Int32 right = 0, Int32 bottom = 0, Int32 left = 0) noexcept;

    /// What's under a page that doesn't choose its background, and where there's no page yet. It may be translucent.
    /// By default white, or a dark gray if the color scheme is dark.
    void setBackgroundColor(SkColor color) noexcept;

    /// The icon of the page's site, nullptr if it has none (yet). Only if the session keeps them (see
    /// webkit_website_data_manager_set_favicons_enabled()).
    std::shared_ptr<RImage> icon() const noexcept;

    /// Gives a picture of the part of the page being shown (nullptr if it couldn't be made), later. Not if the
    /// node is destroyed before. If @p maxWidth isn't 0, wider ones are scaled down to it, in pixels.
    void snapshot(std::function<void(std::shared_ptr<RImage> image)> done, Int32 maxWidth = 0) noexcept;

    /// An image of WebKit's (e.g. an icon), as one of Kay's. nullptr if it couldn't be made. For @p maxWidth see snapshot().
    static std::shared_ptr<RImage> ImageFrom(WebKitImage *image, Int32 maxWidth = 0) noexcept;

    /// The largest of a list, nullptr if it's empty.
    static std::shared_ptr<RImage> ImageFrom(WebKitImageList *images) noexcept;

    /// Asked first for each key pressed: returns true to keep it from the page (e.g. it's a shortcut of the app).
    std::function<bool(const CZKeyboardKeyEvent &e)> keyFilter;

    /// A page opens another one (@c window.open or a @c target): returns the view for it, made with @c related, or nullptr.
    std::function<AKWebView*(AKWebView &related)> createView;

    /// Something of the page starts being dragged with the pointer: returns whether the app carries it out, and then
    /// dragEnd() must be called. Otherwise it's only dragged inside the page, without its image.
    std::function<bool(const AKWebDrag &drag)> startDrag;

    /** @name Drags over the page
     *
     * Positions are in the scene. The data is nullptr for the drag started by this view. Dropping another app's data
     * lets the page read the files in its @c text/uri-list. */
    ///@{
    void dragMove(const AKWebDragData *data, SkPoint pos, UInt32 operations) noexcept; ///< Also when it enters
    void dragLeave() noexcept;                                                         ///< Without being dropped
    void dragDrop(const AKWebDragData *data, SkPoint pos, UInt32 operations) noexcept;
    UInt32 dragOperation() const noexcept; ///< What the page would do with it (AKWebDrag::Operation), 0: it doesn't take it
    CZSignal<> onDragOperationChanged;
    ///@}

    /// The drag of startDrag ended: what was done with it, 0 if it was cancelled.
    void dragEnd(UInt32 operation) noexcept;

    CZSignal<> onTitleChanged;
    CZSignal<> onURIChanged;
    CZSignal<> onLoadingChanged; ///< Started, finished, or its progress
    CZSignal<> onIconChanged;
    CZSignal<const AKWebMenu&> onMenu;
    CZSignal<bool> onFullscreenRequest;
    CZSignal<> onCloseRequest;   ///< The page closed itself

    /** @name Input methods
     *
     * For the field of the page being edited, see AKTextInputClient. */
    ///@{
    bool editing() const noexcept override;
    bool multiline() const noexcept override { return false; } ///< WebKit doesn't tell
    bool passwordMode() const noexcept override;
    InputPurpose inputPurpose() const noexcept override;
    InputContext inputContext(size_t maxSize) const noexcept override;
    bool changedByInput() const noexcept override;
    void applyInput(const InputEdit &edit) noexcept override;
    UInt32 compositionsEnded() const noexcept override;
    void endComposition() noexcept override;
    SkRect caretWorldRect() const noexcept override;
    ///@}

    /// Frames of the page drawn since it was made, and the area of their damage in buffer pixels (for tests).
    /// Late: drawn more than one and a half frames (at 60 Hz) after the previous one.
    struct Stats { UInt64 submitted {}, drawn {}, imported {}, fences {}, shm {}, damagedPx {}, totalPx {}, lastDrawnUs {}, late {}, longestGapUs {}; };
    const Stats &stats() const noexcept { return m_stats; }
    void resetGaps() noexcept { m_stats.late = m_stats.longestGapUs = 0; }

    /* For AKWebPlatform */

    bool submit(WPEBuffer *buffer, const WPERectangle *damage, UInt32 count) noexcept;
    void setCursorName(const std::string &name) noexcept;

protected:
    void onSceneBegin() override;
    void renderEvent(const AKRenderEvent &e) override;
    void layoutEvent(const CZLayoutEvent &e) override;
    void windowStateEvent(const CZWindowStateEvent &e) override;
    void colorSchemeEvent(const CZColorSchemeEvent &e) override;

    void pointerEnterEvent(const CZPointerEnterEvent &e) override;
    void pointerMoveEvent(const CZPointerMoveEvent &e) override;
    void pointerLeaveEvent(const CZPointerLeaveEvent &e) override;
    void pointerButtonEvent(const CZPointerButtonEvent &e) override;
    void pointerScrollEvent(const CZPointerScrollEvent &e) override;
    bool event(const CZEvent &e) noexcept override; // Pinches

    void touchDownEvent(const CZTouchDownEvent &e) override;
    void touchMoveEvent(const CZTouchMoveEvent &e) override;
    void touchUpEvent(const CZTouchUpEvent &e) override;
    void touchCancelEvent(const CZTouchCancelEvent &e) override;

    void keyboardEnterEvent(const CZKeyboardEnterEvent &e) override;
    void keyboardKeyEvent(const CZKeyboardKeyEvent &e) override;
    void keyboardLeaveEvent(const CZKeyboardLeaveEvent &e) override;

private:
    void connectSignals() noexcept;
    void syncSize() noexcept;
    bool dragStarted(WPEClipboardContent *content, WebKitImage *image, SkIPoint hotspot, UInt32 operations) noexcept;
    void sendEvent(WPEEvent *event) noexcept;
    void sendPointer(WPEEventType type, SkPoint pos, UInt32 ms) noexcept;
    void sendTouch(WPEEventType type, Int32 id, SkPoint pos, UInt32 ms) noexcept;
    void sendKey(const CZKeyboardKeyEvent &e) noexcept;
    WPEModifiers modifiers() const noexcept;
    SkPoint toLocal(SkPoint pos) const noexcept;
    std::shared_ptr<RImage> imageOf(WPEBuffer *buffer) noexcept;
    void frameDone() noexcept;
    void releaseBuffer() noexcept;
    std::vector<AKWebMenuItem> menuItems(WebKitContextMenu *menu) noexcept;

    WebKitWebView *m_web { nullptr };
    WPEView *m_view { nullptr };
    std::unique_ptr<AKWebInput> m_input;

    WPEBuffer *m_buffer { nullptr }; // The one shown: WebKit doesn't draw on it until it's released
    std::shared_ptr<RImage> m_image; // Its image
    std::optional<SkColor> m_background;
    bool m_frameDue { false };       // WebKit waits until it's drawn to make the next one
    CZTimer m_frameTimer;            // In case it isn't (e.g. covered)

    std::deque<CZKeyboardKeyEvent> m_heldKeys; // Until the clipboard is read (see keyboardKeyEvent())
    bool m_holdingKeys { false };

    std::vector<std::pair<Int32, SkPoint>> m_touches;
    std::shared_ptr<int> m_alive { std::make_shared<int>(0) }; // Expired once destroyed
    SkPoint m_lastPos { 0.f, 0.f };
    UInt32 m_buttons { 0 };          // Pressed, as WPE's modifiers
    Stats m_stats;
    bool m_shown { true };
};

#endif // CZ_AKWEBVIEW_H
