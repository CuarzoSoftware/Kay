#include <CZ/AK/Web/AKWebPlatform.h>
#include <CZ/AK/Web/AKWebView.h>
#include <CZ/AK/AKApp.h>
#include <CZ/AK/AKClipboard.h>
#include <CZ/Core/CZCore.h>
#include <CZ/Core/CZEventSource.h>
#include <CZ/Core/CZKeymap.h>
#include <CZ/Core/CZTimer.h>
#include <CZ/Ream/RCore.h>
#include <CZ/Ream/RDevice.h>
#include <CZ/Ream/GL/RGLDevice.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <drm_fourcc.h>
#include <map>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <unistd.h>
#include <vector>
#include <xf86drm.h>

using namespace CZ;

/* ----------------------------------------- Clipboard ----------------------------------------- */

struct CZWebClipboard
{
    WPEClipboard parent;
    std::map<std::string, std::string> *data; // Copied by another app: read by FetchClipboard()
};

struct CZWebClipboardClass { WPEClipboardClass parent; };

G_DEFINE_TYPE(CZWebClipboard, cz_web_clipboard, WPE_TYPE_CLIPBOARD)

static CZWebClipboard *AsClipboard(void *object) noexcept { return reinterpret_cast<CZWebClipboard*>(object); }

static GBytes *ClipboardRead(WPEClipboard *clipboard, const char *format)
{
    const auto &data { *AsClipboard(clipboard)->data };
    const auto it { data.find(format) };
    return it == data.end() ? nullptr : g_bytes_new(it->second.data(), it->second.size());
}

static void ClipboardChanged(WPEClipboard *clipboard, GPtrArray *formats, gboolean local, WPEClipboardContent *content)
{
    // Copied in a page: offered to the other apps
    if (local && content && AKApp::Get()->clipboard())
    {
        std::vector<AKClipboard::Format> all;

        for (guint i = 0; formats && i < formats->len; i++)
        {
            const char *format { static_cast<const char*>(g_ptr_array_index(formats, i)) };

            if (!format)
                continue;

            GOutputStream *stream { g_memory_output_stream_new_resizable() };

            if (wpe_clipboard_content_serialize(content, format, stream) && g_output_stream_close(stream, nullptr, nullptr))
            {
                GBytes *bytes { g_memory_output_stream_steal_as_bytes(G_MEMORY_OUTPUT_STREAM(stream)) };
                gsize size;
                const char *data { static_cast<const char*>(g_bytes_get_data(bytes, &size)) };
                all.emplace_back(format, std::string(data ? data : "", size));
                g_bytes_unref(bytes);
            }

            g_object_unref(stream);
        }

        if (!all.empty())
            AKApp::Get()->clipboard()->setData(all, AKApp::Get()->latestInput());
    }

    WPE_CLIPBOARD_CLASS(cz_web_clipboard_parent_class)->changed(clipboard, formats, local, content);
}

static void ClipboardFinalize(GObject *object)
{
    delete AsClipboard(object)->data;
    G_OBJECT_CLASS(cz_web_clipboard_parent_class)->finalize(object);
}

static void cz_web_clipboard_init(CZWebClipboard *clipboard) { clipboard->data = new std::map<std::string, std::string>(); }

static void cz_web_clipboard_class_init(CZWebClipboardClass *klass)
{
    G_OBJECT_CLASS(klass)->finalize = ClipboardFinalize;
    WPE_CLIPBOARD_CLASS(klass)->read = ClipboardRead;
    WPE_CLIPBOARD_CLASS(klass)->changed = ClipboardChanged;
}

/* ------------------------------------------- Screen ------------------------------------------- */

/// Tells WebKit when to start each frame: with each of the window's frame callbacks (see AKWebPlatform::FrameDue()). There's
/// only one after something was drawn, so a timer starts the first ones, or if the window isn't visible.
///
/// With CZ_WEB_SYNC=clock (to compare them): a clock at the screen's rate, only kept in step with the callbacks.
struct CZWebSync
{
    WPEScreenSyncObserver parent;
    std::shared_ptr<CZEventSource> *timer;
    UInt64 nextNs, periodNs;
    bool running;
};

struct CZWebSyncClass { WPEScreenSyncObserverClass parent; };

G_DEFINE_TYPE(CZWebSync, cz_web_sync, WPE_TYPE_SCREEN_SYNC_OBSERVER)

static bool FollowsClock() noexcept
{
    static const bool clock { []{ const char *mode { getenv("CZ_WEB_SYNC") }; return mode && !strcmp(mode, "clock"); }() };
    return clock;
}

static CZWebSync *AsSync(void *object) noexcept { return reinterpret_cast<CZWebSync*>(object); }

static UInt64 NowNs() noexcept
{
    timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return UInt64(now.tv_sec) * 1000000000ull + UInt64(now.tv_nsec);
}

/// @param ns When, 0 to stop it.
static void SyncArm(CZWebSync *sync, UInt64 ns) noexcept
{
    itimerspec spec {};
    spec.it_value.tv_sec = time_t(ns / 1000000000ull);
    spec.it_value.tv_nsec = long(ns % 1000000000ull);

    if (sync->timer && *sync->timer)
        timerfd_settime((*sync->timer)->fd(), TFD_TIMER_ABSTIME, &spec, nullptr);
}

static void SyncTick(CZWebSync *sync, UInt64 now) noexcept
{
    if (!FollowsClock())
    {
        // The callback should come before
        sync->nextNs = now + sync->periodNs + sync->periodNs / 2;
        SyncArm(sync, sync->nextNs);
        WPE_SCREEN_SYNC_OBSERVER_GET_CLASS(sync)->sync(WPE_SCREEN_SYNC_OBSERVER(sync));
        return;
    }

    // From when it should have been: being woken up late doesn't add up. Those missed are skipped
    do sync->nextNs += sync->periodNs; while (sync->nextNs <= now);

    SyncArm(sync, sync->nextNs);
    WPE_SCREEN_SYNC_OBSERVER_GET_CLASS(sync)->sync(WPE_SCREEN_SYNC_OBSERVER(sync));
}

static void SyncStart(WPEScreenSyncObserver *observer)
{
    auto *sync { AsSync(observer) };
    const UInt64 now { NowNs() };

    // Still in step if it stopped a moment ago
    if (sync->nextNs <= now)
        sync->nextNs += ((now - sync->nextNs) / sync->periodNs + 1) * sync->periodNs;

    sync->running = true;
    SyncArm(sync, sync->nextNs);
}

static void SyncStop(WPEScreenSyncObserver *observer)
{
    AsSync(observer)->running = false;
    SyncArm(AsSync(observer), 0);
}

static void SyncFinalize(GObject *object)
{
    delete AsSync(object)->timer;
    G_OBJECT_CLASS(cz_web_sync_parent_class)->finalize(object);
}

static void cz_web_sync_init(CZWebSync *sync)
{
    sync->nextNs = NowNs();
    sync->periodNs = 1000000000ull / 60;
    sync->running = false;
    sync->timer = new std::shared_ptr<CZEventSource>(CZEventSource::Make(timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC), EPOLLIN, CZOwn::Own,
        [sync](int fd, UInt32, CZEventSource*){
            UInt64 count;
            if (read(fd, &count, sizeof(count)) == sizeof(count) && sync->running)
                SyncTick(sync, NowNs());
        }));
}

static void cz_web_sync_class_init(CZWebSyncClass *klass)
{
    G_OBJECT_CLASS(klass)->finalize = SyncFinalize;
    WPE_SCREEN_SYNC_OBSERVER_CLASS(klass)->start = SyncStart;
    WPE_SCREEN_SYNC_OBSERVER_CLASS(klass)->stop = SyncStop;
}

struct CZWebScreen
{
    WPEScreen parent;
    CZWebSync *sync;
};

struct CZWebScreenClass { WPEScreenClass parent; };

G_DEFINE_TYPE(CZWebScreen, cz_web_screen, WPE_TYPE_SCREEN)

static WPEScreenSyncObserver *ScreenGetSyncObserver(WPEScreen *screen)
{
    return WPE_SCREEN_SYNC_OBSERVER(reinterpret_cast<CZWebScreen*>(screen)->sync);
}

static void ScreenDispose(GObject *object)
{
    g_clear_object(&reinterpret_cast<CZWebScreen*>(object)->sync);
    G_OBJECT_CLASS(cz_web_screen_parent_class)->dispose(object);
}

static void cz_web_screen_init(CZWebScreen *screen) { screen->sync = AsSync(g_object_new(cz_web_sync_get_type(), nullptr)); }

static void cz_web_screen_class_init(CZWebScreenClass *klass)
{
    G_OBJECT_CLASS(klass)->dispose = ScreenDispose;
    WPE_SCREEN_CLASS(klass)->get_sync_observer = ScreenGetSyncObserver;
}

/// The only one: where the browser's windows are.
static WPEScreen *Screen() noexcept
{
    static WPEScreen *screen { []{
        auto *made { WPE_SCREEN(g_object_new(cz_web_screen_get_type(), "id", 1u, nullptr)) };
        wpe_screen_set_refresh_rate(made, 60000);

        // Never unset: they're -1, and pages would see a screen of that size
        wpe_screen_set_position(made, 0, 0);
        wpe_screen_set_size(made, 1920, 1080);
        wpe_screen_set_physical_size(made, 508, 286);
        return made;
    }() };
    return screen;
}

/* ------------------------------------------ Toplevel ------------------------------------------ */

struct CZWebToplevel { WPEToplevel parent; };
struct CZWebToplevelClass { WPEToplevelClass parent; };

G_DEFINE_TYPE(CZWebToplevel, cz_web_toplevel, WPE_TYPE_TOPLEVEL)

static AKWebView *NodeOf(WPEView *view) noexcept;

static AKWebView *NodeOf(WPEToplevel *toplevel) noexcept
{
    AKWebView *node { nullptr };
    wpe_toplevel_foreach_view(toplevel, [](WPEToplevel*, WPEView *view, gpointer data) -> gboolean {
        *static_cast<AKWebView**>(data) = NodeOf(view);
        return TRUE;
    }, &node);
    return node;
}

static gboolean ToplevelResize(WPEToplevel *toplevel, int width, int height)
{
    wpe_toplevel_resized(toplevel, width, height);

    SkISize size { width, height };
    wpe_toplevel_foreach_view(toplevel, [](WPEToplevel*, WPEView *view, gpointer data) -> gboolean {
        const auto &size { *static_cast<SkISize*>(data) };
        wpe_view_resized(view, size.width(), size.height());
        return FALSE;
    }, &size);
    return TRUE;
}

static gboolean ToplevelSetFullscreen(WPEToplevel *toplevel, gboolean fullscreen)
{
    AKWebView *node { NodeOf(toplevel) };

    if (!node)
        return FALSE;

    const int state { wpe_toplevel_get_state(toplevel) };
    wpe_toplevel_state_changed(toplevel, WPEToplevelState(fullscreen ? state | WPE_TOPLEVEL_STATE_FULLSCREEN
                                                                     : state & ~WPE_TOPLEVEL_STATE_FULLSCREEN));
    node->onFullscreenRequest.notify(bool(fullscreen));
    return TRUE;
}

static WPEScreen *ToplevelGetScreen(WPEToplevel*) { return Screen(); }

static void cz_web_toplevel_init(CZWebToplevel*) {}

static void cz_web_toplevel_class_init(CZWebToplevelClass *klass)
{
    WPE_TOPLEVEL_CLASS(klass)->resize = ToplevelResize;
    WPE_TOPLEVEL_CLASS(klass)->get_screen = ToplevelGetScreen;
    WPE_TOPLEVEL_CLASS(klass)->set_fullscreen = ToplevelSetFullscreen;
}

/* -------------------------------------------- View -------------------------------------------- */

struct CZWebWPEView
{
    WPEView parent;
    AKWebView *node;
};

struct CZWebWPEViewClass { WPEViewClass parent; };

G_DEFINE_TYPE(CZWebWPEView, cz_web_wpe_view, WPE_TYPE_VIEW)

static AKWebView *NodeOf(WPEView *view) noexcept { return reinterpret_cast<CZWebWPEView*>(view)->node; }

static gboolean ViewRenderBuffer(WPEView *view, WPEBuffer *buffer, const WPERectangle *damage, guint count, GError **error)
{
    AKWebView *node { NodeOf(view) };

    if (node && node->submit(buffer, damage, count))
        return TRUE;

    g_set_error_literal(error, WPE_VIEW_ERROR, WPE_VIEW_ERROR_RENDER_FAILED,
                        node ? "The buffer can't be imported" : "The view isn't shown by any node");
    return FALSE;
}

static void ViewSetCursorFromName(WPEView *view, const char *name)
{
    if (AKWebView *node { NodeOf(view) })
        node->setCursorName(name ? name : "default");
}

static void ViewSetCursorFromBytes(WPEView *view, GBytes*, guint, guint, guint, guint, guint)
{
    // Kay's cursors are shapes: a page's own image is shown as the arrow
    ViewSetCursorFromName(view, "default");
}

static void cz_web_wpe_view_init(CZWebWPEView *view) { view->node = nullptr; }

static void cz_web_wpe_view_class_init(CZWebWPEViewClass *klass)
{
    WPE_VIEW_CLASS(klass)->render_buffer = ViewRenderBuffer;
    WPE_VIEW_CLASS(klass)->set_cursor_from_name = ViewSetCursorFromName;
    WPE_VIEW_CLASS(klass)->set_cursor_from_bytes = ViewSetCursorFromBytes;
}

/* ------------------------------------------ Display ------------------------------------------ */

struct CZWebDisplay
{
    WPEDisplay parent;
    WPEClipboard *clipboard;
    WPEKeymap *keymap;
    WPEDRMDevice *drm;
};

struct CZWebDisplayClass { WPEDisplayClass parent; };

G_DEFINE_TYPE(CZWebDisplay, cz_web_display, WPE_TYPE_DISPLAY)

static CZWebDisplay *AsDisplay(void *object) noexcept { return reinterpret_cast<CZWebDisplay*>(object); }

/// The GPU Kay draws with: WebKit draws with the same one, so its buffers can be used as they are.
static RDevice *Device() noexcept
{
    const auto core { RCore::Get() };
    return core ? core->mainDevice() : nullptr;
}

static gboolean DisplayConnect(WPEDisplay *display, GError **error)
{
    RDevice *device { Device() };

    if (!device)
    {
        g_set_error_literal(error, WPE_DISPLAY_ERROR, WPE_DISPLAY_ERROR_CONNECTION_FAILED, "Ream isn't initialized");
        return FALSE;
    }

    // Both nodes of the GPU
    struct stat info {};
    drmDevicePtr drm { nullptr };

    if (stat(device->drmNode().c_str(), &info) == 0 && drmGetDeviceFromDevId(info.st_rdev, 0, &drm) == 0)
    {
        const auto node { [drm](int type){ return drm->available_nodes & (1 << type) ? drm->nodes[type] : nullptr; } };

        if (node(DRM_NODE_PRIMARY))
            AsDisplay(display)->drm = wpe_drm_device_new(node(DRM_NODE_PRIMARY), node(DRM_NODE_RENDER));

        drmFreeDevice(&drm);
    }

    return TRUE;
}

static WPEView *DisplayCreateView(WPEDisplay *display)
{
    return WPE_VIEW(g_object_new(cz_web_wpe_view_get_type(), "display", display, nullptr));
}

static WPEToplevel *DisplayCreateToplevel(WPEDisplay *display, guint maxViews)
{
    return WPE_TOPLEVEL(g_object_new(cz_web_toplevel_get_type(), "display", display, "max-views", maxViews, nullptr));
}

static gpointer DisplayGetEGLDisplay(WPEDisplay*, GError **error)
{
    RDevice *device { Device() };

    if (RGLDevice *gl { device ? device->asGL() : nullptr })
        return gl->eglDisplay();

    g_set_error_literal(error, WPE_DISPLAY_ERROR, WPE_DISPLAY_ERROR_NOT_SUPPORTED, "Ream isn't using OpenGL ES");
    return nullptr;
}

static WPEKeymap *DisplayGetKeymap(WPEDisplay *display) { return AsDisplay(display)->keymap; }

static WPEClipboard *DisplayGetClipboard(WPEDisplay *display)
{
    auto *self { AsDisplay(display) };

    if (!self->clipboard)
        self->clipboard = WPE_CLIPBOARD(g_object_new(cz_web_clipboard_get_type(), "display", display, nullptr));

    return self->clipboard;
}

static WPEDRMDevice *DisplayGetDRMDevice(WPEDisplay *display) { return AsDisplay(display)->drm; }

static WPEBufferFormats *DisplayGetFormats(WPEDisplay *display)
{
    RDevice *device { Device() };

    if (!device)
        return nullptr;

    // What Ream can sample from
    WPEDRMDevice *drm { AsDisplay(display)->drm };
    auto *builder { wpe_buffer_formats_builder_new(drm) };
    wpe_buffer_formats_builder_append_group(builder, drm, WPE_BUFFER_FORMAT_USAGE_RENDERING);

    for (const auto &format : device->dmaTextureFormats().formats())
        if (format.format() == DRM_FORMAT_ARGB8888 || format.format() == DRM_FORMAT_XRGB8888)
            for (RModifier modifier : format.modifiers())
                wpe_buffer_formats_builder_append_format(builder, format.format(), modifier);

    return wpe_buffer_formats_builder_end(builder);
}

static guint DisplayGetNScreens(WPEDisplay*) { return 1; }
static WPEScreen *DisplayGetScreen(WPEDisplay*, guint index) { return index == 0 ? Screen() : nullptr; }

static gboolean DisplayUseExplicitSync(WPEDisplay*) { return TRUE; }

static void DisplayDispose(GObject *object)
{
    auto *self { AsDisplay(object) };
    g_clear_object(&self->clipboard);
    g_clear_object(&self->keymap);
    g_clear_pointer(&self->drm, wpe_drm_device_unref);
    G_OBJECT_CLASS(cz_web_display_parent_class)->dispose(object);
}

static void cz_web_display_init(CZWebDisplay *self)
{
    self->clipboard = nullptr;
    self->keymap = wpe_keymap_xkb_new();
    self->drm = nullptr;
}

static void cz_web_display_class_init(CZWebDisplayClass *klass)
{
    G_OBJECT_CLASS(klass)->dispose = DisplayDispose;

    auto *display { WPE_DISPLAY_CLASS(klass) };
    display->connect = DisplayConnect;
    display->create_view = DisplayCreateView;
    display->create_toplevel = DisplayCreateToplevel;
    display->get_egl_display = DisplayGetEGLDisplay;
    display->get_keymap = DisplayGetKeymap;
    display->get_clipboard = DisplayGetClipboard;
    display->get_drm_device = DisplayGetDRMDevice;
    display->get_preferred_buffer_formats = DisplayGetFormats;
    display->get_n_screens = DisplayGetNScreens;
    display->get_screen = DisplayGetScreen;
    display->use_explicit_sync = DisplayUseExplicitSync;
}

/* ------------------------------------------- Public ------------------------------------------- */

WPEDisplay *AKWebPlatform::Display() noexcept
{
    static WPEDisplay *display { []() -> WPEDisplay* {
        auto *made { WPE_DISPLAY(g_object_new(cz_web_display_get_type(), nullptr)) };
        GError *error { nullptr };

        if (!wpe_display_connect(made, &error))
        {
            g_warning("AKWebView: %s", error ? error->message : "WebKit can't use the display");
            g_clear_error(&error);
            g_object_unref(made);
            return nullptr;
        }

        wpe_display_screen_added(made, Screen());
        wpe_display_set_primary(made); // The clipboard's is taken from it
        wpe_display_set_available_input_devices(made, WPEAvailableInputDevices(WPE_AVAILABLE_INPUT_DEVICE_MOUSE |
                                                                               WPE_AVAILABLE_INPUT_DEVICE_KEYBOARD));
        return made;
    }() };

    return display;
}

void AKWebPlatform::SetNode(WPEView *view, AKWebView *node) noexcept
{
    reinterpret_cast<CZWebWPEView*>(view)->node = node;
}

void AKWebPlatform::FrameDue() noexcept
{
    if (!Display())
        return;

    CZWebSync *sync { reinterpret_cast<CZWebScreen*>(Screen())->sync };

    if (!sync->running)
        return;

    if (!FollowsClock())
        return SyncTick(sync, NowNs());

    // How far the callback is from the closest tick, before (negative) or after it: corrected little by little
    const Int64 period { Int64(sync->periodNs) };
    Int64 off { (Int64(NowNs()) - Int64(sync->nextNs)) % period };

    if (off > period / 2)
        off -= period;
    else if (off < -period / 2)
        off += period;

    sync->nextNs = UInt64(Int64(sync->nextNs) + off / 8);
    SyncArm(sync, sync->nextNs);
}

void AKWebPlatform::SetRefreshRate(Int32 mHz) noexcept
{
    if (mHz < 1000 || !Display() || wpe_screen_get_refresh_rate(Screen()) == mHz)
        return;

    wpe_screen_set_refresh_rate(Screen(), mHz);
    reinterpret_cast<CZWebScreen*>(Screen())->sync->periodNs = 1000000000000ull / UInt64(mHz);
}

void AKWebPlatform::SetScreen(const SkIRect &rect, SkISize millimeters, Int32 scale) noexcept
{
    WPEDisplay *display { Display() };

    if (!display || rect.isEmpty())
        return;

    WPEScreen *screen { Screen() };
    scale = std::max(scale, 1);

    if (millimeters.isEmpty())
        millimeters = { wpe_screen_get_physical_width(screen), wpe_screen_get_physical_height(screen) };

    if (rect == SkIRect::MakeXYWH(wpe_screen_get_x(screen), wpe_screen_get_y(screen), wpe_screen_get_width(screen), wpe_screen_get_height(screen)) &&
        millimeters == SkISize::Make(wpe_screen_get_physical_width(screen), wpe_screen_get_physical_height(screen)) &&
        wpe_screen_get_scale(screen) == double(scale))
        return;

    wpe_screen_set_position(screen, rect.x(), rect.y());
    wpe_screen_set_size(screen, rect.width(), rect.height());
    wpe_screen_set_physical_size(screen, millimeters.width(), millimeters.height());
    wpe_screen_set_scale(screen, scale);

    // WebKit only tells the pages about it when a screen comes or goes. Only the signal: wpe_display_screen_removed()
    // would also invalidate it
    g_signal_emit_by_name(display, "screen-removed", screen);
    g_signal_emit_by_name(display, "screen-added", screen);
}

void AKWebPlatform::UpdateKeymap() noexcept
{
    static std::weak_ptr<CZKeymap> current;
    const auto core { CZCore::Get() };
    const auto keymap { core ? core->keymap() : nullptr };

    if (!keymap || !Display() || keymap->fd() < 0 || current.lock() == keymap)
        return;

    current = keymap;
    wpe_keymap_xkb_update(WPE_KEYMAP_XKB(AsDisplay(Display())->keymap), XKB_KEYMAP_FORMAT_TEXT_V1, keymap->fd(), guint(keymap->size()));
}

void AKWebPlatform::SetDark(bool dark) noexcept
{
    if (Display())
        wpe_settings_set_value(wpe_display_get_settings(Display()), WPE_SETTING_DARK_MODE, g_variant_new_boolean(dark),
                               WPE_SETTINGS_SOURCE_APPLICATION, nullptr);
}

void AKWebPlatform::FetchClipboard(std::function<void()> done) noexcept
{
    struct Fetch
    {
        std::vector<std::string> pending;
        std::map<std::string, std::string> data;
        std::function<void()> done;
    };

    AKClipboard *clipboard { AKApp::Get()->clipboard() };

    if (!clipboard || !Display())
        return done();

    auto fetch { std::make_shared<Fetch>() };
    fetch->done = std::move(done);

    const auto offered { clipboard->mimeTypes() };

    // In reverse: taken from the back
    for (const char *type : { "text/uri-list", "image/png", "text/html", "text/plain", "text/plain;charset=utf-8" })
        if (std::find(offered.begin(), offered.end(), type) != offered.end())
            fetch->pending.emplace_back(type);

    // One after the other (the function holds itself while it goes on)
    auto next { std::make_shared<std::function<void()>>() };
    *next = [fetch, next]{
        if (!fetch->pending.empty())
        {
            const std::string type { fetch->pending.back() };
            fetch->pending.pop_back();
            AKApp::Get()->clipboard()->requestData({ type }, [fetch, next, type](std::optional<AKClipboard::Format> data){
                if (data)
                    fetch->data[type] = std::move(data->second);
                (*next)();
            });
            return;
        }

        WPEClipboard *target { wpe_display_get_clipboard(Display()) };
        const auto text { fetch->data.find("text/plain;charset=utf-8") };
        const WPEClipboardContent *own { wpe_clipboard_get_content(target) };
        const char *ownText { own ? wpe_clipboard_content_get_text(const_cast<WPEClipboardContent*>(own)) : nullptr };

        // Still what was copied in a page: WebKit has it whole (also the formats only it understands)
        if (!(ownText && text != fetch->data.end() && text->second == ownText))
        {
            if (text != fetch->data.end())
                fetch->data["text/plain"] = text->second;
            else if (const auto plain { fetch->data.find("text/plain") }; plain != fetch->data.end())
                fetch->data["text/plain;charset=utf-8"] = plain->second;

            GPtrArray *formats { g_ptr_array_new_null_terminated(4, nullptr, TRUE) };

            for (const auto &[type, value] : fetch->data)
                g_ptr_array_add(formats, const_cast<char*>(g_intern_string(type.c_str())));

            *AsClipboard(target)->data = std::move(fetch->data);
            WPE_CLIPBOARD_GET_CLASS(target)->changed(target, formats, FALSE, nullptr);
            g_ptr_array_unref(formats);
        }

        const auto finished { std::move(fetch->done) };
        CZTimer::OneShot(0, [next](CZTimer*){ *next = nullptr; }); // Not while it's running
        finished();
    };
    (*next)();
}
