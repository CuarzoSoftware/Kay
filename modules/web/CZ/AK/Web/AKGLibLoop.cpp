#include <CZ/AK/Web/AKGLibLoop.h>
#include <algorithm>
#include <map>
#include <sys/epoll.h>
#include <unistd.h>

using namespace CZ;

/// Iterations per wakeup: a source that's always ready doesn't stop the app from drawing and getting events.
static constexpr int MaxIterations { 16 };

AKGLibLoop &AKGLibLoop::Get() noexcept
{
    static AKGLibLoop loop;
    return loop;
}

AKGLibLoop::AKGLibLoop() noexcept :
    m_context(g_main_context_ref(g_main_context_default())),
    m_epoll(epoll_create1(EPOLL_CLOEXEC))
{
    m_source = CZEventSource::Make(m_epoll, EPOLLIN, CZOwn::Borrow, [this](int, UInt32, CZEventSource*){ dispatch(); });
    m_timer.setCallback([this](CZTimer*){ dispatch(); });
    wait();
}

AKGLibLoop::~AKGLibLoop() noexcept
{
    m_source.reset();
    close(m_epoll);

    if (m_owned)
        g_main_context_release(m_context);

    g_main_context_unref(m_context);
}

void AKGLibLoop::dispatch() noexcept
{
    if (m_dispatching)
        return;

    m_dispatching = true;

    for (int i = 0; i < MaxIterations && g_main_context_iteration(m_context, FALSE); i++) {}

    m_dispatching = false;
    wait();
}

void AKGLibLoop::wait() noexcept
{
    // Kept acquired, also while the app waits: GLib only signals its wakeup fd for the sources that other threads add (as the
    // replies of GDBus) if the context has an owner
    if (!m_owned && !(m_owned = g_main_context_acquire(m_context)))
    {
        m_timer.start(1);
        return;
    }

    gint priority { G_MAXINT }, timeout { -1 }, count;
    g_main_context_prepare(m_context, &priority);

    while ((count = g_main_context_query(m_context, G_MAXINT, &timeout, m_fds.data(), int(m_fds.size()))) > int(m_fds.size()))
        m_fds.resize(count);

    // Several sources may watch the same fd: epoll takes it once
    std::map<int, UInt32> wanted;

    for (int i = 0; i < count; i++)
    {
        UInt32 &events { wanted[m_fds[i].fd] };
        if (m_fds[i].events & G_IO_IN)  events |= EPOLLIN;
        if (m_fds[i].events & G_IO_OUT) events |= EPOLLOUT;
        if (m_fds[i].events & G_IO_PRI) events |= EPOLLPRI;
    }

    for (int fd : m_watched)
        if (!wanted.contains(fd))
            epoll_ctl(m_epoll, EPOLL_CTL_DEL, fd, nullptr); // Fails if it was closed: already out

    m_watched.clear();

    for (const auto &[fd, events] : wanted)
    {
        epoll_event event {};
        event.events = events;
        event.data.fd = fd;

        // Always set: the number may be that of another file by now (closed and reused)
        if (epoll_ctl(m_epoll, EPOLL_CTL_MOD, fd, &event) == 0 || epoll_ctl(m_epoll, EPOLL_CTL_ADD, fd, &event) == 0)
            m_watched.emplace_back(fd);
    }

    if (timeout < 0)
        m_timer.stop();
    else
        m_timer.start(UInt32(timeout));
}
