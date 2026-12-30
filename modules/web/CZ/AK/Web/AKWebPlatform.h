#ifndef CZ_AKWEBPLATFORM_H
#define CZ_AKWEBPLATFORM_H

#include <CZ/Core/Cuarzo.h>
#include <CZ/skia/core/SkRect.h>
#include <functional>
#include <wpe/wpe-platform.h>

namespace CZ
{
    class AKWebView;

    /**
     * @brief The platform WebKit runs on: Kay, instead of a windowing system.
     *
     * Implements WPEPlatform's display, toplevel, view and clipboard. Each AKWebView has its own WPEView, in its
     * own WPEToplevel (its size and scale are the node's).
     */
    namespace AKWebPlatform
    {
        /// A function as GObject takes them (G_CALLBACK is a macro: it doesn't take lambdas with commas).
        template<class R, class... Args>
        GCallback Callback(R (*function)(Args...)) noexcept { return reinterpret_cast<GCallback>(function); }

        /// The app's only display, nullptr if WebKit can't use it.
        WPEDisplay *Display() noexcept;

        /// The node that shows a view. Until it's set, and once it's nullptr, its frames are discarded.
        void SetNode(WPEView *view, AKWebView *node) noexcept;

        /// The screen shows a new frame now (e.g. the window's frame callback): pages start theirs with it, so none is
        /// missed or repeated. While there are none, they go on at the screen's rate.
        void FrameDue() noexcept;

        /// The screen's refresh rate, in mHz.
        void SetRefreshRate(Int32 mHz) noexcept;

        /// The screen where the pages are: its place and size in surface coordinates, its size in millimeters (may be
        /// empty) and its scale. Pages see it (@c window.screen, @c device-width): until it's set, a common one.
        void SetScreen(const SkIRect &rect, SkISize millimeters, Int32 scale) noexcept;

        /// Takes the keyboard's current keymap.
        void UpdateKeymap() noexcept;

        /// Pages that adapt to it are light or dark.
        void SetDark(bool dark) noexcept;

        /// Reads what another app copied, as WebKit asks for it synchronously. @p done is called once it's there.
        void FetchClipboard(std::function<void()> done) noexcept;
    }
}

#endif // CZ_AKWEBPLATFORM_H
