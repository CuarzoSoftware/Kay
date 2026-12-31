#include <CZ/AK/Web/AKWebView.h>
#include <CZ/AK/Web/AKGLibLoop.h>
#include <CZ/AK/Web/AKWebInput.h>
#include <CZ/AK/Web/AKWebPlatform.h>
#include <CZ/AK/AKApp.h>
#include <CZ/AK/AKLog.h>
#include <CZ/AK/Events/AKRenderEvent.h>
#include <CZ/Core/CZCore.h>
#include <CZ/Core/CZKeymap.h>
#include <CZ/Core/CZTime.h>
#include <CZ/Core/Events/CZKeyboardEnterEvent.h>
#include <CZ/Core/Events/CZKeyboardKeyEvent.h>
#include <CZ/Core/Events/CZKeyboardLeaveEvent.h>
#include <CZ/Core/Events/CZLayoutEvent.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <CZ/Core/Events/CZPointerEnterEvent.h>
#include <CZ/Core/Events/CZPointerLeaveEvent.h>
#include <CZ/Core/Events/CZPointerMoveEvent.h>
#include <CZ/Core/Events/CZPointerPinchUpdateEvent.h>
#include <CZ/Core/Events/CZPointerScrollEvent.h>
#include <CZ/Core/Events/CZTouchCancelEvent.h>
#include <CZ/Core/Events/CZTouchDownEvent.h>
#include <CZ/Core/Events/CZTouchMoveEvent.h>
#include <CZ/Core/Events/CZTouchUpEvent.h>
#include <CZ/Core/Events/CZWindowStateEvent.h>
#include <CZ/Ream/RImage.h>
#include <CZ/skia/core/SkBitmap.h>
#include <CZ/skia/core/SkPixmap.h>
#include <CZ/Ream/RPainter.h>
#include <CZ/Ream/RPass.h>
#include <CZ/Ream/RSync.h>
#include <algorithm>
#include <cmath>
#include <drm_fourcc.h>
#include <unordered_map>

using namespace CZ;
using AKWebPlatform::Callback;

/// If the page's frame isn't drawn by then (it's covered, or the window isn't on screen), it goes on at this pace.
static constexpr UInt32 HiddenFrameMs { 250 };

/// The xkb codes are evdev's plus this.
static constexpr UInt32 XkbCodeOffset { 8 };

static WebKitNetworkSession *s_session { nullptr };

void AKWebView::SetSession(WebKitNetworkSession *session) noexcept { s_session = session; }

AKWebView::AKWebView(AKNode *parent, AKWebView *related) noexcept : AKRenderable(RenderableHint::Image, parent)
{
    setKeyboardFocusable(true);
    m_frameTimer.setCallback([this](CZTimer*){ frameDone(); });

    WPEDisplay *display { AKWebPlatform::Display() };

    if (!display)
        return;

    AKWebPlatform::UpdateKeymap();
    AKWebPlatform::SetDark(colorScheme() == CZColorScheme::Dark);

    // Without GTK it's a plain GObject, never floating: this reference is already ours
    m_web = WEBKIT_WEB_VIEW(related && related->m_web
        ? g_object_new(WEBKIT_TYPE_WEB_VIEW, "related-view", related->m_web, nullptr) // Also its display
        : s_session ? g_object_new(WEBKIT_TYPE_WEB_VIEW, "display", display, "network-session", s_session, nullptr)
        : g_object_new(WEBKIT_TYPE_WEB_VIEW, "display", display, nullptr));
    m_view = webkit_web_view_get_wpe_view(m_web);
    m_input = std::make_unique<AKWebInput>(m_web);

    // The areas that change, instead of a rect with all of them
    if (WebKitFeatureList *features { webkit_settings_get_all_features() })
    {
        for (gsize i = 0; i < webkit_feature_list_get_length(features); i++)
            if (WebKitFeature *feature { webkit_feature_list_get(features, i) }; !g_strcmp0(webkit_feature_get_identifier(feature), "UnifyDamagedRegions"))
                webkit_settings_set_feature_enabled(webkit_web_view_get_settings(m_web), feature, FALSE);

        webkit_feature_list_unref(features);
    }

    AKWebPlatform::SetNode(m_view, this);
    connectSignals();
    syncSize();
    wpe_view_map(m_view);
    AKGLibLoop::Get();
}

AKWebView::~AKWebView() noexcept
{
    m_alive.reset();

    if (!m_web)
        return;

    AKWebPlatform::SetNode(m_view, nullptr);
    g_signal_handlers_disconnect_by_data(m_web, this);
    frameDone();
    releaseBuffer();
    m_input.reset();
    g_object_unref(m_web);
}

/* ------------------------------------------- Page ------------------------------------------- */

static std::string String(const char *text) noexcept { return text ? text : ""; }

void AKWebView::load(const std::string &uri) noexcept
{
    if (m_web)
        webkit_web_view_load_uri(m_web, uri.c_str());
}

std::string AKWebView::uri() const noexcept { return m_web ? String(webkit_web_view_get_uri(m_web)) : ""; }
std::string AKWebView::title() const noexcept { return m_web ? String(webkit_web_view_get_title(m_web)) : ""; }
bool AKWebView::loading() const noexcept { return m_web && webkit_web_view_is_loading(m_web); }

void AKWebView::setObscuredInsets(Int32 top, Int32 right, Int32 bottom, Int32 left) noexcept
{
    if (m_web)
        webkit_web_view_set_obscured_content_insets(m_web, guint(std::max(top, 0)), guint(std::max(right, 0)),
                                                    guint(std::max(bottom, 0)), guint(std::max(left, 0)));
}

void AKWebView::setBackgroundColor(SkColor color) noexcept
{
    if (m_background == color)
        return;

    m_background = color;
    addDamage(AK_IRECT_INF);

    if (!m_web)
        return;

    WebKitColor webColor { SkColorGetR(color) / 255.0, SkColorGetG(color) / 255.0, SkColorGetB(color) / 255.0, SkColorGetA(color) / 255.0 };
    webkit_web_view_set_background_color(m_web, &webColor);
}

std::shared_ptr<RImage> AKWebView::ImageFrom(WebKitImage *image, Int32 maxWidth) noexcept
{
    if (!image)
        return nullptr;

    const SkISize size { webkit_image_get_width(image), webkit_image_get_height(image) };
    const UInt32 stride { webkit_image_get_stride(image) };
    GBytes *bytes { webkit_image_as_bytes(image) };
    gsize length { 0 };
    auto *pixels { bytes ? static_cast<UInt8*>(const_cast<void*>(g_bytes_get_data(bytes, &length))) : nullptr };

    if (!pixels || size.isEmpty() || length < size_t(stride) * size.height())
        return nullptr;

    // With all the pixels it covers, so text isn't jagged
    if (maxWidth > 0 && size.width() > maxWidth)
    {
        const SkISize small { maxWidth, std::max(1, Int32(Int64(size.height()) * maxWidth / size.width())) };
        const SkPixmap source { SkImageInfo::Make(size, kBGRA_8888_SkColorType, kPremul_SkAlphaType), pixels, stride };
        SkBitmap scaled;

        if (scaled.tryAllocPixels(source.info().makeDimensions(small)) &&
            source.scalePixels(scaled.pixmap(), SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kLinear)))
        {
            const RPixelBufferInfo info { small, UInt32(scaled.rowBytes()), DRM_FORMAT_ARGB8888, static_cast<UInt8*>(scaled.getPixels()), kPremul_SkAlphaType };
            return RImage::MakeFromPixels(info, { DRM_FORMAT_ARGB8888, { DRM_FORMAT_MOD_LINEAR } });
        }
    }

    const RPixelBufferInfo info { size, stride, DRM_FORMAT_ARGB8888, pixels, kPremul_SkAlphaType };
    return RImage::MakeFromPixels(info, { DRM_FORMAT_ARGB8888, { DRM_FORMAT_MOD_LINEAR } });
}

std::shared_ptr<RImage> AKWebView::ImageFrom(WebKitImageList *images) noexcept
{
    WebKitImage *largest { nullptr };

    for (gsize i = 0; images && i < webkit_image_list_get_length(images); i++)
        if (WebKitImage *image { webkit_image_list_get(images, i) }; !largest || webkit_image_get_width(image) > webkit_image_get_width(largest))
            largest = image;

    return ImageFrom(largest);
}

std::shared_ptr<RImage> AKWebView::icon() const noexcept
{
    return m_web ? ImageFrom(webkit_web_view_get_page_icons(m_web)) : nullptr;
}

void AKWebView::snapshot(std::function<void(std::shared_ptr<RImage>)> done, Int32 maxWidth) noexcept
{
    if (!m_web)
        return done(nullptr);

    struct Request
    {
        std::weak_ptr<int> alive;
        std::function<void(std::shared_ptr<RImage>)> done;
        Int32 maxWidth;
    };

    webkit_web_view_get_snapshot(m_web, WEBKIT_SNAPSHOT_REGION_VISIBLE, WEBKIT_SNAPSHOT_OPTIONS_NONE, nullptr, [](GObject *web, GAsyncResult *result, gpointer data){
        const std::unique_ptr<Request> request { static_cast<Request*>(data) };
        WebKitImage *image { webkit_web_view_get_snapshot_finish(WEBKIT_WEB_VIEW(web), result, nullptr) };

        if (!request->alive.expired())
            request->done(ImageFrom(image, request->maxWidth));

        g_clear_object(&image);
    }, new Request { m_alive, std::move(done), maxWidth });
}

void AKWebView::setShown(bool shown) noexcept
{
    if (m_shown == shown)
        return;

    m_shown = shown;
    setVisible(shown);

    if (m_view)
        wpe_view_set_visible(m_view, shown);
}

void AKWebView::connectSignals() noexcept
{
    const auto notify { [this](const char *signal, void (*callback)(GObject*, GParamSpec*, AKWebView*)){
        g_signal_connect(m_web, signal, Callback(callback), this);
    } };

    notify("notify::title", [](GObject*, GParamSpec*, AKWebView *self){ self->onTitleChanged.notify(); });
    notify("notify::uri", [](GObject*, GParamSpec*, AKWebView *self){ self->onURIChanged.notify(); });
    notify("notify::page-icons", [](GObject*, GParamSpec*, AKWebView *self){ self->onIconChanged.notify(); });
    notify("notify::is-loading", [](GObject*, GParamSpec*, AKWebView *self){ self->onLoadingChanged.notify(); });
    notify("notify::estimated-load-progress", [](GObject*, GParamSpec*, AKWebView *self){ self->onLoadingChanged.notify(); });

    g_signal_connect(m_web, "close", Callback(+[](WebKitWebView*, AKWebView *self){ self->onCloseRequest.notify(); }), this);

    g_signal_connect(m_web, "create", Callback(+[](WebKitWebView*, WebKitNavigationAction*, AKWebView *self) -> WebKitWebView* {
        AKWebView *view { self->createView ? self->createView(*self) : nullptr };
        return view ? view->webView() : nullptr;
    }), this);

    g_signal_connect(m_web, "context-menu", Callback(+[](WebKitWebView*, WebKitContextMenu *menu, WebKitHitTestResult *hit, AKWebView *self) -> gboolean {
        AKWebMenu out;
        out.items = self->menuItems(menu);
        out.linkURI = String(webkit_hit_test_result_get_link_uri(hit));
        out.imageURI = String(webkit_hit_test_result_get_image_uri(hit));

        gint x, y;
        if (!webkit_context_menu_get_position(menu, &x, &y))
        {
            x = int(self->m_lastPos.x());
            y = int(self->m_lastPos.y());
        }

        out.anchor = SkIRect::MakeXYWH(x, y, 0, 0);

        if (!out.items.empty())
            self->onMenu.notify(out);

        return TRUE;
    }), this);

    g_signal_connect(m_web, "show-option-menu", Callback(+[](WebKitWebView*, WebKitOptionMenu *menu, WebKitRectangle *rect, AKWebView *self) -> gboolean {
        const std::shared_ptr<WebKitOptionMenu> shared { WEBKIT_OPTION_MENU(g_object_ref(menu)), g_object_unref };
        AKWebMenu out;
        out.options = true;
        out.anchor = SkIRect::MakeXYWH(rect->x, rect->y, rect->width, rect->height);

        for (guint i = 0; i < webkit_option_menu_get_n_items(menu); i++)
        {
            WebKitOptionMenuItem *item { webkit_option_menu_get_item(menu, i) };
            AKWebMenuItem &added { out.items.emplace_back() };
            added.text = String(webkit_option_menu_item_get_label(item));

            if (webkit_option_menu_item_is_group_label(item))
            {
                added.kind = AKWebMenuItem::Header;
                continue;
            }

            added.enabled = webkit_option_menu_item_is_enabled(item);
            added.checked = webkit_option_menu_item_is_selected(item);
            added.run = [shared, i]{ webkit_option_menu_activate_item(shared.get(), i); };
        }

        out.closed = [shared]{ webkit_option_menu_close(shared.get()); };
        self->onMenu.notify(out);
        return TRUE;
    }), this);

    g_signal_connect(m_web, "start-drag", Callback(+[](WebKitWebView*, WPEClipboardContent *content, WebKitImage *image, gint x, gint y,
                                                       WebKitDragOperation operations, AKWebView *self) -> gboolean {
        return self->dragStarted(content, image, { x, y }, operations);
    }), this);

    g_signal_connect(m_web, "drag-operation-changed", Callback(+[](WebKitWebView*, AKWebView *self){ self->onDragOperationChanged.notify(); }), this);
}

std::vector<AKWebMenuItem> AKWebView::menuItems(WebKitContextMenu *menu) noexcept
{
    std::vector<AKWebMenuItem> items;

    for (GList *it = webkit_context_menu_get_items(menu); it; it = it->next)
    {
        auto *item { WEBKIT_CONTEXT_MENU_ITEM(it->data) };

        if (webkit_context_menu_item_is_separator(item))
        {
            // Neither first nor repeated
            if (!items.empty() && items.back().kind != AKWebMenuItem::Divider)
                items.emplace_back().kind = AKWebMenuItem::Divider;
            continue;
        }

        AKWebMenuItem &added { items.emplace_back() };
        added.text = String(webkit_context_menu_item_get_title(item));

        // GTK's mnemonics
        std::erase(added.text, '_');

        if (WebKitContextMenu *submenu { webkit_context_menu_item_get_submenu(item) })
        {
            added.children = menuItems(submenu);
            added.enabled = !added.children.empty();
            continue;
        }

        GAction *action { webkit_context_menu_item_get_gaction(item) };

        if (!action || added.text.empty())
        {
            items.pop_back();
            continue;
        }

        added.action = webkit_context_menu_item_get_stock_action(item);
        added.enabled = g_action_get_enabled(action);

        if (GVariant *state { g_action_get_state(action) })
        {
            added.checked = g_variant_is_of_type(state, G_VARIANT_TYPE_BOOLEAN) && g_variant_get_boolean(state);
            g_variant_unref(state);
        }

        // Both outlive the menu
        const std::shared_ptr<WebKitContextMenuItem> held { WEBKIT_CONTEXT_MENU_ITEM(g_object_ref(item)), g_object_unref };
        const std::shared_ptr<WebKitWebView> web { WEBKIT_WEB_VIEW(g_object_ref(m_web)), g_object_unref };
        const bool paste { added.action == WEBKIT_CONTEXT_MENU_ACTION_PASTE };

        added.run = [held, web, paste]{
            const auto activate { [held, web]{
                g_action_activate(webkit_context_menu_item_get_gaction(held.get()), webkit_context_menu_item_get_gaction_target(held.get()));
            } };

            if (paste)
                AKWebPlatform::FetchClipboard(activate);
            else
                activate();
        };
    }

    while (!items.empty() && items.back().kind == AKWebMenuItem::Divider)
        items.pop_back();

    return items;
}

/* ------------------------------------------ Frames ------------------------------------------ */

std::shared_ptr<RImage> AKWebView::imageOf(WPEBuffer *buffer) noexcept
{
    using Held = std::shared_ptr<RImage>;

    // WebKit draws on a few buffers in turns: each one is imported once
    if (auto *held { static_cast<Held*>(wpe_buffer_get_user_data(buffer)) })
        return *held;

    if (!WPE_IS_BUFFER_DMA_BUF(buffer))
        return nullptr;

    auto *dma { WPE_BUFFER_DMA_BUF(buffer) };
    RDMABufferInfo info {};
    info.width = wpe_buffer_get_width(buffer);
    info.height = wpe_buffer_get_height(buffer);
    info.format = wpe_buffer_dma_buf_get_format(dma);
    info.modifier = wpe_buffer_dma_buf_get_modifier(dma);
    info.planeCount = int(std::min<guint32>(wpe_buffer_dma_buf_get_n_planes(dma), 4));

    for (int i = 0; i < info.planeCount; i++)
    {
        info.fd[i] = wpe_buffer_dma_buf_get_fd(dma, i);
        info.offset[i] = wpe_buffer_dma_buf_get_offset(dma, i);
        info.stride[i] = wpe_buffer_dma_buf_get_stride(dma, i);
    }

    auto image { RImage::FromDMA(info, CZOwn::Borrow) };

    if (!image)
        return nullptr;

    m_stats.imported++;
    wpe_buffer_set_user_data(buffer, new Held(image), [](gpointer data){ delete static_cast<Held*>(data); });
    return image;
}

bool AKWebView::submit(WPEBuffer *buffer, const WPERectangle *damage, UInt32 count) noexcept
{
    std::shared_ptr<RImage> image;

    if (WPE_IS_BUFFER_SHM(buffer))
    {
        // Drawn by the CPU: uploaded whole, into an image reused while the size is the same
        auto *shm { WPE_BUFFER_SHM(buffer) };
        gsize size;
        auto *pixels { static_cast<UInt8*>(const_cast<void*>(g_bytes_get_data(wpe_buffer_shm_get_data(shm), &size))) };
        const SkISize bufferSize { wpe_buffer_get_width(buffer), wpe_buffer_get_height(buffer) };
        const UInt32 stride { wpe_buffer_shm_get_stride(shm) };

        if (!pixels || bufferSize.isEmpty() || size < size_t(stride) * bufferSize.height())
            return false;

        if (m_image && m_buffer && WPE_IS_BUFFER_SHM(m_buffer) && m_image->size() == bufferSize)
        {
            RPixelBufferRegion region {};
            region.stride = stride;
            region.pixels = pixels;
            region.region.setRect(SkIRect::MakeSize(bufferSize));
            region.format = DRM_FORMAT_ARGB8888;

            if (m_image->writePixels(region))
                image = m_image;
        }

        if (!image)
        {
            const RPixelBufferInfo info { bufferSize, stride, DRM_FORMAT_ARGB8888, pixels, kPremul_SkAlphaType };
            image = RImage::MakeFromPixels(info, { DRM_FORMAT_ARGB8888, { DRM_FORMAT_MOD_LINEAR } });
        }

        m_stats.shm++;
    }
    else
        image = imageOf(buffer);

    if (!image)
        return false;

    if (!WPE_IS_BUFFER_SHM(buffer))
    {
        // Kay's GPU work waits for WebKit's
        const int fence { wpe_buffer_take_rendering_fence(buffer) };
        image->setWriteSync(fence >= 0 ? RSync::FromExternal(fence) : nullptr);
        image->setReadSync(nullptr);
        m_stats.fences += fence >= 0;
    }

    const SkISize size { image->size() };
    const bool resized { !m_image || m_image->size() != size };

    if (m_buffer != buffer)
    {
        releaseBuffer();
        m_buffer = WPE_BUFFER(g_object_ref(buffer));
    }

    m_image = image;
    m_stats.submitted++;
    m_stats.totalPx += UInt64(size.width()) * size.height();

    // From buffer pixels to the node's, outwards
    if (resized || !damage || count == 0)
    {
        addDamage(AK_IRECT_INF);
        m_stats.damagedPx += UInt64(size.width()) * size.height();
    }
    else
    {
        const float k { 1.f / float(std::max(scale(), 1)) };
        SkRegion region;

        for (UInt32 i = 0; i < count; i++)
        {
            const WPERectangle &r { damage[i] };
            m_stats.damagedPx += UInt64(std::max(r.width, 0)) * std::max(r.height, 0);
            region.op(SkRect::MakeLTRB(r.x * k, r.y * k, (r.x + r.width) * k, (r.y + r.height) * k).roundOut(), SkRegion::kUnion_Op);
        }

        addDamage(region);
    }

    m_frameDue = true;
    m_frameTimer.start(HiddenFrameMs);
    repaint();
    return true;
}

void AKWebView::frameDone() noexcept
{
    m_frameTimer.stop();

    if (!m_frameDue)
        return;

    m_frameDue = false;
    wpe_view_buffer_rendered(m_view, m_buffer);
}

void AKWebView::releaseBuffer() noexcept
{
    if (!m_buffer)
        return;

    // WebKit's GPU work on it waits for Kay's
    if (m_image && !WPE_IS_BUFFER_SHM(m_buffer))
        if (auto sync { m_image->readSync() })
            if (CZSpFd fd { sync->fd() }; fd.get() >= 0)
                wpe_buffer_set_release_fence(m_buffer, fd.release());

    wpe_view_buffer_released(m_view, m_buffer);
    g_clear_object(&m_buffer);
}

void AKWebView::onSceneBegin()
{
    // The background is drawn where the page isn't
    if (!m_background || SkColorGetA(*m_background) == 255)
        opaqueRegion.setRect(SkIRect::MakeSize(worldRect().size()));
    else
        opaqueRegion.setEmpty();
}

void AKWebView::renderEvent(const AKRenderEvent &e)
{
    if (e.damage.isEmpty())
        return;

    auto *painter { e.pass->getPainter() };
    SkRegion rest { e.damage };

    if (m_image)
    {
        // At its own size: while the window is resized the page's frame is a bit behind, and it isn't stretched
        const int k { std::max(scale(), 1) };
        const SkISize size { m_image->size() };
        const SkISize shown { std::min(size.width() / k, e.rect.width()), std::min(size.height() / k, e.rect.height()) };

        RDrawImageInfo info {};
        info.image = m_image;
        info.srcScale = float(k);
        info.src = SkRect::MakeWH(float(shown.width()), float(shown.height()));
        info.dst = SkIRect::MakeXYWH(e.rect.x(), e.rect.y(), shown.width(), shown.height());

        SkRegion page { e.damage };

        if (page.op(info.dst, SkRegion::kIntersect_Op))
            painter->drawImage(info, &page);

        rest.op(info.dst, SkRegion::kDifference_Op);
    }

    if (!rest.isEmpty() && (!m_background || SkColorGetA(*m_background) > 0))
    {
        painter->save();
        painter->setColor(m_background.value_or(colorScheme() == CZColorScheme::Dark ? 0xFF1E1E1E : SK_ColorWHITE));
        painter->drawColor(rest);
        painter->restore();
    }

    if (m_frameDue)
    {
        const UInt64 now { CZTime::Us() }, gap { m_stats.lastDrawnUs ? now - m_stats.lastDrawnUs : 0 };
        m_stats.lastDrawnUs = now;
        m_stats.late += gap > 25000;
        m_stats.longestGapUs = std::max(m_stats.longestGapUs, gap);
        m_stats.drawn++;
        frameDone();
    }
}

void AKWebView::syncSize() noexcept
{
    if (!m_view)
        return;

    WPEToplevel *toplevel { wpe_view_get_toplevel(m_view) };
    const SkISize size { worldRect().size() };

    if (!toplevel)
        return;

    if (wpe_toplevel_get_scale(toplevel) != double(std::max(scale(), 1)))
        wpe_toplevel_scale_changed(toplevel, std::max(scale(), 1));

    if (!size.isEmpty() && (wpe_view_get_width(m_view) != size.width() || wpe_view_get_height(m_view) != size.height()))
        wpe_toplevel_resize(toplevel, size.width(), size.height());
}

void AKWebView::layoutEvent(const CZLayoutEvent &e)
{
    AKRenderable::layoutEvent(e);

    if (e.changes.has(CZLayoutChangeSize) || e.changes.has(CZLayoutChangeScale))
        syncSize();
}

void AKWebView::windowStateEvent(const CZWindowStateEvent &e)
{
    AKRenderable::windowStateEvent(e);

    if (!m_view)
        return;

    // Pages look inactive (e.g. the selection's color) in inactive windows
    if (WPEToplevel *toplevel { wpe_view_get_toplevel(m_view) })
    {
        const int state { wpe_toplevel_get_state(toplevel) };
        wpe_toplevel_state_changed(toplevel, WPEToplevelState(activated() ? state | WPE_TOPLEVEL_STATE_ACTIVE
                                                                         : state & ~WPE_TOPLEVEL_STATE_ACTIVE));
    }
}

void AKWebView::colorSchemeEvent(const CZColorSchemeEvent &e)
{
    AKRenderable::colorSchemeEvent(e);
    AKWebPlatform::SetDark(colorScheme() == CZColorScheme::Dark);
    addDamage(AK_IRECT_INF);
}

/* ------------------------------------------- Input ------------------------------------------- */

void AKWebView::setCursorName(const std::string &name) noexcept
{
    // The names of CSS
    static const std::unordered_map<std::string, CZCursorShape> Shapes {
        { "default", CZCursorShape::Default }, { "context-menu", CZCursorShape::ContextMenu }, { "help", CZCursorShape::Help },
        { "pointer", CZCursorShape::Pointer }, { "progress", CZCursorShape::Progress }, { "wait", CZCursorShape::Wait },
        { "cell", CZCursorShape::Cell }, { "crosshair", CZCursorShape::Crosshair }, { "text", CZCursorShape::Text },
        { "vertical-text", CZCursorShape::VerticalText }, { "alias", CZCursorShape::Alias }, { "copy", CZCursorShape::Copy },
        { "move", CZCursorShape::Move }, { "no-drop", CZCursorShape::NoDrop }, { "not-allowed", CZCursorShape::NotAllowed },
        { "grab", CZCursorShape::Grab }, { "grabbing", CZCursorShape::Grabbing }, { "e-resize", CZCursorShape::ResizeR },
        { "n-resize", CZCursorShape::ResizeT }, { "ne-resize", CZCursorShape::ResizeTR }, { "nw-resize", CZCursorShape::ResizeTL },
        { "s-resize", CZCursorShape::ResizeB }, { "se-resize", CZCursorShape::ResizeBR }, { "sw-resize", CZCursorShape::ResizeBL },
        { "w-resize", CZCursorShape::ResizeL }, { "ew-resize", CZCursorShape::ResizeLR }, { "ns-resize", CZCursorShape::ResizeTB },
        { "nesw-resize", CZCursorShape::ResizeTRBL }, { "nwse-resize", CZCursorShape::ResizeTLBR },
        { "col-resize", CZCursorShape::ResizeColumn }, { "row-resize", CZCursorShape::ResizeRow },
        { "all-scroll", CZCursorShape::AllScroll }, { "zoom-in", CZCursorShape::ZoomIn }, { "zoom-out", CZCursorShape::ZoomOut } };

    const auto it { Shapes.find(name) };
    setCursor(it == Shapes.end() ? CZCursorShape::Default : it->second);
}

SkPoint AKWebView::toLocal(SkPoint pos) const noexcept
{
    return { pos.x() - float(worldRect().x()), pos.y() - float(worldRect().y()) };
}

WPEModifiers AKWebView::modifiers() const noexcept
{
    UInt32 mask { m_buttons };

    if (const auto core { CZCore::Get() }; core && core->keymap())
    {
        const CZKeymap &keymap { *core->keymap() };
        if (keymap.ctrl())  mask |= WPE_MODIFIER_KEYBOARD_CONTROL;
        if (keymap.shift()) mask |= WPE_MODIFIER_KEYBOARD_SHIFT;
        if (keymap.alt())   mask |= WPE_MODIFIER_KEYBOARD_ALT;
        if (keymap.super()) mask |= WPE_MODIFIER_KEYBOARD_META;

        if (keymap.state() && xkb_state_mod_name_is_active(keymap.state(), XKB_MOD_NAME_CAPS, XKB_STATE_MODS_LOCKED) > 0)
            mask |= WPE_MODIFIER_KEYBOARD_CAPS_LOCK;
    }

    return WPEModifiers(mask);
}

void AKWebView::sendEvent(WPEEvent *event) noexcept
{
    wpe_view_event(m_view, event);
    wpe_event_unref(event);
}

void AKWebView::sendPointer(WPEEventType type, SkPoint pos, UInt32 ms) noexcept
{
    if (!m_view)
        return;

    const SkPoint delta { type == WPE_EVENT_POINTER_MOVE ? pos - m_lastPos : SkPoint { 0.f, 0.f } };
    m_lastPos = pos;
    sendEvent(wpe_event_pointer_move_new(type, m_view, WPE_INPUT_SOURCE_MOUSE, ms, modifiers(), pos.x(), pos.y(), delta.x(), delta.y()));
}

void AKWebView::pointerEnterEvent(const CZPointerEnterEvent &e)
{
    AKRenderable::pointerEnterEvent(e);
    sendPointer(WPE_EVENT_POINTER_ENTER, toLocal(e.pos), e.ms);
}

void AKWebView::pointerMoveEvent(const CZPointerMoveEvent &e)
{
    AKRenderable::pointerMoveEvent(e);
    sendPointer(WPE_EVENT_POINTER_MOVE, toLocal(e.pos), e.ms);
}

void AKWebView::pointerLeaveEvent(const CZPointerLeaveEvent &e)
{
    AKRenderable::pointerLeaveEvent(e);
    sendPointer(WPE_EVENT_POINTER_LEAVE, m_lastPos, e.ms);
}

void AKWebView::pointerButtonEvent(const CZPointerButtonEvent &e)
{
    AKRenderable::pointerButtonEvent(e);

    if (!m_view)
        return;

    UInt32 button, mask;

    switch (e.button)
    {
    case BTN_LEFT:   button = WPE_BUTTON_PRIMARY;   mask = WPE_MODIFIER_POINTER_BUTTON1; break;
    case BTN_MIDDLE: button = WPE_BUTTON_MIDDLE;    mask = WPE_MODIFIER_POINTER_BUTTON2; break;
    case BTN_RIGHT:  button = WPE_BUTTON_SECONDARY; mask = WPE_MODIFIER_POINTER_BUTTON3; break;

    // A mouse's back and forward buttons
    case BTN_SIDE: case BTN_BACK:
        if (e.pressed)
            webkit_web_view_go_back(m_web);
        return;
    case BTN_EXTRA: case BTN_FORWARD:
        if (e.pressed)
            webkit_web_view_go_forward(m_web);
        return;
    default:
        return;
    }

    e.accept();

    if (e.pressed)
        setKeyboardFocus(true);
    else if (!(m_buttons & mask))
        return; // Pressed elsewhere

    // Not pointerPos(): a release may come once the pointer is over something else (e.g. the menu the press opened),
    // and with the press that activates the window its shadow grows, which moves the node before the pointer is told
    const SkPoint pos { m_lastPos };
    const guint count { e.pressed ? wpe_view_compute_press_count(m_view, pos.x(), pos.y(), button, e.ms) : 0 };

    if (e.pressed)
        m_buttons |= mask;
    else
        m_buttons &= ~mask;

    sendEvent(wpe_event_pointer_button_new(e.pressed ? WPE_EVENT_POINTER_DOWN : WPE_EVENT_POINTER_UP, m_view, WPE_INPUT_SOURCE_MOUSE,
                                           e.ms, modifiers(), button, pos.x(), pos.y(), count));
}

void AKWebView::pointerScrollEvent(const CZPointerScrollEvent &e)
{
    AKRenderable::pointerScrollEvent(e);

    if (!m_view)
        return;

    e.accept();
    const SkPoint pos { m_lastPos };

    // A wheel: in notches, WebKit has its own step. A touchpad: in pixels, and it ends with zeros
    if (e.axesDiscrete.fX != 0 || e.axesDiscrete.fY != 0)
        sendEvent(wpe_event_scroll_new(m_view, WPE_INPUT_SOURCE_MOUSE, e.ms, modifiers(), -e.axesDiscrete.fX / 120.0, -e.axesDiscrete.fY / 120.0,
                                       FALSE, FALSE, pos.x(), pos.y()));
    else
    {
        const bool stop { e.axes.x() == 0.f && e.axes.y() == 0.f };
        sendEvent(wpe_event_scroll_new(m_view, e.source == CZPointerScrollEvent::Finger ? WPE_INPUT_SOURCE_TOUCHPAD : WPE_INPUT_SOURCE_MOUSE,
                                       e.ms, modifiers(), -e.axes.x(), -e.axes.y(), TRUE, stop, pos.x(), pos.y()));
    }
}

bool AKWebView::event(const CZEvent &e) noexcept
{
    switch (e.type())
    {
    case CZEvent::Type::PointerPinchBegin:
        break;
    case CZEvent::Type::PointerPinchUpdate:
        if (const auto &pinch { static_cast<const CZPointerPinchUpdateEvent&>(e) }; m_web && pinch.scale > 0.f)
            webkit_web_view_pinch_update(m_web, pinch.scale, m_lastPos.x(), m_lastPos.y());
        break;
    case CZEvent::Type::PointerPinchEnd:
        if (m_web)
            webkit_web_view_pinch_end(m_web);
        break;
    default:
        return AKRenderable::event(e);
    }

    e.accept();
    return true;
}

/* ------------------------------------------- Drags ------------------------------------------- */

static_assert(UInt32(AKWebDrag::Copy) == UInt32(WEBKIT_DRAG_OPERATION_COPY) && UInt32(AKWebDrag::Move) == UInt32(WEBKIT_DRAG_OPERATION_MOVE) &&
              UInt32(AKWebDrag::Link) == UInt32(WEBKIT_DRAG_OPERATION_LINK));

/// The formats WebKit gives and takes, besides text. The last one is its own (what pages set with other types).
static constexpr const char *DragFormats[] { "text/uri-list", "text/html", "org.wpewebkit.WebKit.custom-pasteboard-data" };

using DragContent = std::unique_ptr<WPEClipboardContent, decltype(&wpe_clipboard_content_unref)>;

static DragContent ContentOf(const AKWebDragData *data) noexcept
{
    DragContent content { data ? wpe_clipboard_content_new() : nullptr, wpe_clipboard_content_unref };

    if (!data)
        return content;

    for (const auto &[type, bytes] : *data)
    {
        if (type == "text/plain")
            wpe_clipboard_content_set_text(content.get(), bytes.c_str());
        else
            for (const char *format : DragFormats)
                if (type == format)
                {
                    GBytes *copy { g_bytes_new(bytes.data(), bytes.size()) };
                    wpe_clipboard_content_set_bytes(content.get(), format, copy);
                    g_bytes_unref(copy);
                }
    }

    return content;
}

bool AKWebView::dragStarted(WPEClipboardContent *content, WebKitImage *image, SkIPoint hotspot, UInt32 operations) noexcept
{
    if (!startDrag)
        return false;

    AKWebDrag drag;
    drag.operations = operations;
    drag.hotspot = hotspot;

    if (const char *text { wpe_clipboard_content_get_text(content) })
        drag.data.emplace_back("text/plain", text);

    for (const char *format : DragFormats)
        if (GBytes *bytes { wpe_clipboard_content_get_bytes(content, format) })
        {
            gsize size;
            const char *data { static_cast<const char*>(g_bytes_get_data(bytes, &size)) };
            drag.data.emplace_back(format, std::string(data ? data : "", size));
        }

    if (image)
    {
        const SkISize size { webkit_image_get_width(image), webkit_image_get_height(image) };
        drag.image = ImageFrom(image);

        // It's in device pixels
        const int k { std::max(scale(), 1) };
        drag.size = { std::max(size.width() / k, 1), std::max(size.height() / k, 1) };
    }

    // Released before the page told (it's another process), or dragged by touch: there's nothing to follow
    const bool dragged { (m_buttons & WPE_MODIFIER_POINTER_BUTTON1) && startDrag(drag) };
    m_buttons = 0; // The release goes to the drag

    if (!dragged)
        CZTimer::OneShot(0, [this, alive = std::weak_ptr<int>(m_alive)](CZTimer*){
            if (!alive.expired())
                dragEnd(0);
        });

    return true;
}

void AKWebView::dragMove(const AKWebDragData *data, SkPoint pos, UInt32 operations) noexcept
{
    if (!m_web)
        return;

    m_lastPos = toLocal(pos);
    webkit_web_view_drag_update(m_web, ContentOf(data).get(), int(m_lastPos.x()), int(m_lastPos.y()), WebKitDragOperation(operations));
}

void AKWebView::dragLeave() noexcept
{
    if (m_web)
        webkit_web_view_drag_leave(m_web);
}

void AKWebView::dragDrop(const AKWebDragData *data, SkPoint pos, UInt32 operations) noexcept
{
    if (!m_web)
        return;

    m_lastPos = toLocal(pos);
    webkit_web_view_drag_drop(m_web, ContentOf(data).get(), int(m_lastPos.x()), int(m_lastPos.y()), WebKitDragOperation(operations));
}

UInt32 AKWebView::dragOperation() const noexcept
{
    return m_web ? UInt32(webkit_web_view_get_drag_operation(m_web)) : 0;
}

void AKWebView::dragEnd(UInt32 operation) noexcept
{
    if (m_web)
        webkit_web_view_drag_end(m_web, int(m_lastPos.x()), int(m_lastPos.y()), WebKitDragOperation(operation));
}

/* The page gets the fingers themselves (WebKit scrolls and clicks with them) */

void AKWebView::sendTouch(WPEEventType type, Int32 id, SkPoint pos, UInt32 ms) noexcept
{
    if (m_view)
        sendEvent(wpe_event_touch_new(type, m_view, WPE_INPUT_SOURCE_TOUCHSCREEN, ms, modifiers(), guint32(id), pos.x(), pos.y()));
}

void AKWebView::touchDownEvent(const CZTouchDownEvent &e)
{
    e.accept();
    setKeyboardFocus(true);
    const SkPoint pos { m_lastPos = toLocal(e.localPos) };
    m_touches.emplace_back(e.id, pos);
    sendTouch(WPE_EVENT_TOUCH_DOWN, e.id, pos, e.ms);
}

void AKWebView::touchMoveEvent(const CZTouchMoveEvent &e)
{
    for (auto &[id, pos] : m_touches)
        if (id == e.id)
        {
            e.accept();
            pos = m_lastPos = toLocal(e.localPos);
            sendTouch(WPE_EVENT_TOUCH_MOVE, id, pos, e.ms);
        }
}

void AKWebView::touchUpEvent(const CZTouchUpEvent &e)
{
    const auto it { std::find_if(m_touches.begin(), m_touches.end(), [&e](const auto &touch){ return touch.first == e.id; }) };

    if (it == m_touches.end())
        return;

    e.accept();
    const SkPoint pos { it->second };
    m_touches.erase(it);
    sendTouch(WPE_EVENT_TOUCH_UP, e.id, pos, e.ms);
}

void AKWebView::touchCancelEvent(const CZTouchCancelEvent &e)
{
    const auto it { std::find_if(m_touches.begin(), m_touches.end(), [&e](const auto &touch){ return touch.first == e.id; }) };

    if (it == m_touches.end())
        return;

    const SkPoint pos { it->second };
    m_touches.erase(it);
    sendTouch(WPE_EVENT_TOUCH_CANCEL, e.id, pos, e.ms);
}

void AKWebView::keyboardEnterEvent(const CZKeyboardEnterEvent &e)
{
    AKRenderable::keyboardEnterEvent(e);
    AKWebPlatform::UpdateKeymap();

    // In a later iteration: WebKit misses it if the view was just made
    CZTimer::OneShot(0, [this, alive = std::weak_ptr<int>(m_alive)](CZTimer*){
        if (!alive.expired() && m_view && hasKeyboardFocus())
            wpe_view_focus_in(m_view);
    });
}

void AKWebView::keyboardLeaveEvent(const CZKeyboardLeaveEvent &e)
{
    AKRenderable::keyboardLeaveEvent(e);

    if (m_view)
        wpe_view_focus_out(m_view);
}

void AKWebView::keyboardKeyEvent(const CZKeyboardKeyEvent &e)
{
    AKRenderable::keyboardKeyEvent(e);

    if (!m_view || (e.isPressed && keyFilter && keyFilter(e)))
        return;

    e.accept();

    // Pasting: WebKit reads the clipboard synchronously, so what another app copied is read first.
    // The keys typed in the meantime wait, to keep their order
    const bool paste { e.isPressed && !e.isRepeat && ((CZKeymap::CtrlHeld() && e.code == KEY_V) || (CZKeymap::ShiftHeld() && e.code == KEY_INSERT)) };

    if (m_holdingKeys)
    {
        m_heldKeys.emplace_back(e);
        return;
    }

    if (!paste)
        return sendKey(e);

    m_holdingKeys = true;
    m_heldKeys.emplace_back(e);
    AKWebPlatform::FetchClipboard([this, alive = std::weak_ptr<int>(m_alive)]{
        if (alive.expired())
            return;

        m_holdingKeys = false;

        for (const auto &key : m_heldKeys)
            sendKey(key);

        m_heldKeys.clear();
    });
}

void AKWebView::sendKey(const CZKeyboardKeyEvent &e) noexcept
{
    m_input->changedByInput = false;
    UInt32 symbol { e.symbol };

    // Dead keys and the Compose key: the page only gets the character they make
    if (e.isPressed)
    {
        if (e.composeStatus == XKB_COMPOSE_COMPOSING)
            return;

        if (e.composeStatus == XKB_COMPOSE_COMPOSED)
            if (const gunichar c { g_utf8_get_char_validated(e.utf8.c_str(), -1) }; c != gunichar(-1) && c != gunichar(-2) && c != 0)
                symbol = xkb_utf32_to_keysym(c);
    }

    sendEvent(wpe_event_keyboard_new(e.isPressed ? WPE_EVENT_KEYBOARD_KEY_DOWN : WPE_EVENT_KEYBOARD_KEY_UP, m_view, WPE_INPUT_SOURCE_KEYBOARD,
                                     e.ms, modifiers(), e.code + XkbCodeOffset, symbol));
}

/* --------------------------------------- Input methods --------------------------------------- */

bool AKWebView::editing() const noexcept { return m_input && m_input->editing && hasKeyboardFocus(); }
bool AKWebView::passwordMode() const noexcept { return inputPurpose() == InputPurpose::Password; }
AKTextInputClient::InputPurpose AKWebView::inputPurpose() const noexcept { return m_input ? m_input->purpose() : InputPurpose::Normal; }
AKTextInputClient::InputContext AKWebView::inputContext(size_t maxSize) const noexcept { return m_input ? m_input->context(maxSize) : InputContext {}; }
bool AKWebView::changedByInput() const noexcept { return m_input && m_input->changedByInput; }
UInt32 AKWebView::compositionsEnded() const noexcept { return m_input ? m_input->compositionsEnded : 0; }

void AKWebView::applyInput(const InputEdit &edit) noexcept
{
    if (editing())
        m_input->apply(edit);
}

void AKWebView::endComposition() noexcept
{
    if (m_input)
        m_input->endComposition();
}

SkRect AKWebView::caretWorldRect() const noexcept
{
    const SkRect view { SkRect::Make(worldRect()) };

    if (!m_input)
        return view;

    // In the view, even if it was scrolled out of it
    const SkRect caret { SkRect::Make(m_input->caret).makeOffset(view.x(), view.y()) };
    const float x { std::clamp(caret.x(), view.left(), std::max(view.left(), view.right() - caret.width())) };
    const float y { std::clamp(caret.y(), view.top(), std::max(view.top(), view.bottom() - caret.height())) };
    return SkRect::MakeXYWH(x, y, caret.width(), caret.height());
}
