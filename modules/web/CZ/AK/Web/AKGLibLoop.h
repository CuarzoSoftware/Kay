#ifndef CZ_AKGLIBLOOP_H
#define CZ_AKGLIBLOOP_H

#include <CZ/Core/CZEventSource.h>
#include <CZ/Core/CZTimer.h>
#include <glib.h>
#include <vector>

namespace CZ
{
    /**
     * @brief Runs GLib's default main context from CZCore's event loop.
     *
     * WebKit does its work in it. Its file descriptors are kept in an epoll of its own, which is a single event
     * source of CZCore, and its next timeout is a CZTimer: nothing is polled and there are no extra threads.
     */
    class AKGLibLoop
    {
    public:
        /// The app's, made on first use. After CZCore.
        static AKGLibLoop &Get() noexcept;
        ~AKGLibLoop() noexcept;

        /// Dispatches what's ready and waits for what's next.
        void dispatch() noexcept;

        AKGLibLoop(const AKGLibLoop&) = delete;
        AKGLibLoop &operator=(const AKGLibLoop&) = delete;

    private:
        AKGLibLoop() noexcept;
        void wait() noexcept;

        GMainContext *m_context;
        std::shared_ptr<CZEventSource> m_source;
        CZTimer m_timer;
        std::vector<GPollFD> m_fds;
        std::vector<int> m_watched; // In the epoll
        int m_epoll { -1 };
        bool m_owned { false }; // The context, by this thread
        bool m_dispatching { false };
    };
}

#endif // CZ_AKGLIBLOOP_H
