#include <CZ/AK/Input/AKKineticScroller.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/Core/CZTime.h>
#include <algorithm>
#include <cmath>

using namespace CZ;

static constexpr UInt64 LiftTimeoutUs { 300000 }; // See tick()

// The same physics as AKScroll's (see AKScroll.cpp), in position space.

// Apple's rubber band: past an edge, the content moves less the further it goes, never more than d.
static SkScalar RubberBand(SkScalar x, SkScalar d) noexcept
{
    if (d <= 0.f) return 0.f;
    const SkScalar c { AKTheme::ScrollRubberBandCoefficient };
    const SkScalar a { std::abs(x) };
    return std::copysign((1.f - 1.f / (a * c / d + 1.f)) * d, x);
}

// Inverse of RubberBand(): the finger distance that shows @p f.
static SkScalar RubberBandInverse(SkScalar f, SkScalar d) noexcept
{
    if (d <= 0.f) return 0.f;
    const SkScalar c { AKTheme::ScrollRubberBandCoefficient };
    const SkScalar a { std::min(std::abs(f), d * 0.99f) };
    return std::copysign((d / c) * (1.f / (1.f - a / d) - 1.f), f);
}

AKKineticScroller::AKKineticScroller(std::function<SkPoint()> position, std::function<SkRect()> range,
                                     std::function<void(SkPoint)> setPosition, std::function<SkSize()> viewport) noexcept :
    m_position(std::move(position)), m_range(std::move(range)), m_setPosition(std::move(setPosition)), m_viewport(std::move(viewport))
{
    m_ticker.setDuration(3600000);
    m_ticker.onUpdate.subscribe(&m_ticker, [this](CZAnimation*){ tick(); });
    m_ticker.onFinish.subscribe(&m_ticker, [this](CZAnimation*){
        if (active())
            m_ticker.start();
    });
}

void AKKineticScroller::range(int axis, SkScalar &min, SkScalar &max) const noexcept
{
    const SkRect r { m_range() };
    min = axis == 0 ? r.fLeft : r.fTop;
    max = std::max(min, axis == 0 ? r.fRight : r.fBottom);
}

SkScalar AKKineticScroller::limit(int axis) const noexcept
{
    if (!m_elastic)
        return 0.f;

    const SkSize v { m_viewport() };
    return std::min(axis == 0 ? v.width() : v.height(), AKTheme::ScrollRubberBandLimit);
}

void AKKineticScroller::set(int axis, SkScalar value) noexcept
{
    SkPoint pos { m_position() };
    (axis == 0 ? pos.fX : pos.fY) = value;
    m_setPosition(pos);
}

bool AKKineticScroller::active() const noexcept
{
    for (const Axis &a : m_axes)
        if (a.phase != Axis::Phase::Idle)
            return true;

    return false;
}

void AKKineticScroller::stop() noexcept
{
    m_ticker.pause();

    for (int axis = 0; axis < 2; axis++)
    {
        Axis &a { m_axes[axis] };
        const bool was { a.phase != Axis::Phase::Idle };
        a.phase = Axis::Phase::Idle;
        a.vel = 0.f;

        if (was)
        {
            SkScalar min, max;
            range(axis, min, max);
            const SkScalar p { axis == 0 ? m_position().x() : m_position().y() };

            if (p < min || p > max)
                set(axis, std::clamp(p, min, max));
        }
    }
}

void AKKineticScroller::scrollEvent(const CZPointerScrollEvent &e, SkScalar speed) noexcept
{
    const auto source { e.source == CZPointerScrollEvent::WheelLegacy ? CZPointerScrollEvent::Wheel : e.source };

    if (speed < 0.f)
        speed = AKTheme::ScrollKineticSpeed * (source == CZPointerScrollEvent::Wheel ? 4.f : 1.f);

    // Finger sources send 0 when the fingers are lifted (kinetic stop)
    const bool finger { source == CZPointerScrollEvent::Finger };

    if (e.hasX)
        scrollAxis(0, e.axes.x() * speed, source, finger && e.axes.x() == 0.f);

    if (e.hasY)
        scrollAxis(1, e.axes.y() * speed, source, finger && e.axes.y() == 0.f);
}

void AKKineticScroller::scrollBy(SkVector delta, CZPointerScrollEvent::Source source, bool stop) noexcept
{
    if (source == CZPointerScrollEvent::WheelLegacy)
        source = CZPointerScrollEvent::Wheel;

    for (int axis = 0; axis < 2; axis++)
    {
        const SkScalar dv { axis == 0 ? delta.x() : delta.y() };

        // A lift concerns the axes being tracked; other events, those that move
        if (stop || dv != 0.f)
            scrollAxis(axis, dv, source, stop);
    }
}

void AKKineticScroller::scrollAxis(int axis, SkScalar dv, CZPointerScrollEvent::Source source, bool stop) noexcept
{
    Axis &a { m_axes[axis] };
    SkScalar min, max;
    range(axis, min, max);
    const SkScalar d { limit(axis) };
    const UInt64 now { CZTime::Us() };
    const SkScalar current { axis == 0 ? m_position().x() : m_position().y() };

    if (source == CZPointerScrollEvent::Finger)
    {
        if (stop)
        {
            // Fingers lifted: keep the momentum (none if they rested before lifting), or spring
            // back if past an edge
            if (a.phase != Axis::Phase::Tracking)
                return;

            if ((now - a.lastEventUs) > 64000)
                a.vel = 0.f;

            a.vel = std::clamp(a.vel, -10.f, 10.f);

            if (current > max || current < min)
            {
                // Continues from the finger distance (the rubber band is undone)
                a.phase = Axis::Phase::Spring;
                a.edge = std::clamp(current, min, max);
                a.overshoot = RubberBandInverse(current - a.edge, d);
            }
            else if (std::abs(a.vel) > 0.05f)
                a.phase = Axis::Phase::Momentum;
            else
            {
                a.phase = Axis::Phase::Idle;
                a.vel = 0.f;
                return;
            }

            m_lastTickUs = now;
            m_ticker.start();
            return;
        }

        if (a.phase != Axis::Phase::Tracking)
        {
            // Caught (even while it springs back): continue from where it's shown
            const SkScalar edge { std::clamp(current, min, max) };
            a.raw = edge + RubberBandInverse(current - edge, d);
            a.vel = 0.f;
            a.lastEventUs = 0;
            a.phase = Axis::Phase::Tracking;
            m_lastTickUs = now;
            m_ticker.start(); // Watches for a lift that never comes (see tick())
        }

        // Velocity: smoothed over the latest events (a long pause restarts it)
        const SkScalar dtMs { a.lastEventUs ? std::clamp(SkScalar(now - a.lastEventUs) / 1000.f, 1.f, 100.f) : 16.f };
        const SkScalar instant { dv / dtMs };
        a.vel = (a.lastEventUs && dtMs < 50.f) ? a.vel * 0.4f + instant * 0.6f : instant;
        a.lastEventUs = now;

        a.raw += dv;
        const SkScalar edge { std::clamp(a.raw, min, max) };
        set(axis, edge + RubberBand(a.raw - edge, d));
        return;
    }

    if (stop)
        return;

    if (source == CZPointerScrollEvent::Wheel)
    {
        // Glides to the target, steps accumulate
        const SkScalar from { a.phase == Axis::Phase::Wheel ? a.wheelTarget : std::clamp(current, min, max) };
        a.wheelTarget = std::clamp(from + dv, min, max);
        a.phase = Axis::Phase::Wheel;
        a.vel = 0.f;
        m_lastTickUs = now;
        m_ticker.start();
        return;
    }

    // Continuous (e.g. high resolution wheels) or unknown: moved right away
    a.phase = Axis::Phase::Idle;
    a.vel = 0.f;
    set(axis, std::clamp(current + dv, min, max));
}

void AKKineticScroller::tick() noexcept
{
    const UInt64 now { CZTime::Us() };
    const SkScalar dt { std::clamp(SkScalar(now - m_lastTickUs) / 1000.f, 0.f, 64.f) };
    m_lastTickUs = now;
    bool running { false };

    for (int axis = 0; axis < 2; axis++)
    {
        Axis &a { m_axes[axis] };

        if (a.phase == Axis::Phase::Idle)
            continue;

        if (a.phase == Axis::Phase::Tracking)
        {
            // The fingers' lift may never come (e.g. the pointer left the view): taken as lifted
            // once they send nothing for a while
            if (a.lastEventUs && now - a.lastEventUs > LiftTimeoutUs)
                scrollAxis(axis, 0.f, CZPointerScrollEvent::Finger, true);

            running |= a.phase != Axis::Phase::Idle;
            continue;
        }

        SkScalar min, max;
        range(axis, min, max);
        const SkScalar d { limit(axis) };
        SkScalar o { axis == 0 ? m_position().x() : m_position().y() };

        if (a.phase == Axis::Phase::Wheel)
        {
            const SkScalar target { std::clamp(a.wheelTarget, min, max) };
            o += (target - o) * (1.f - std::exp(-dt / 40.f));

            if (std::abs(target - o) < 0.5f)
            {
                o = target;
                a.phase = Axis::Phase::Idle;
            }
        }
        else if (a.phase == Axis::Phase::Momentum)
        {
            // v(t) = v0 * rate^t: integrated exactly over the step
            const SkScalar decay { std::pow(AKTheme::ScrollDecelerationRate, dt) };
            const SkScalar k { -std::log(AKTheme::ScrollDecelerationRate) };
            o += a.vel * (1.f - decay) / k;
            a.vel *= decay;

            if (o > max || o < min)
            {
                // Overshoots the edge (rubber-banded), then springs back. Not elastic: stops there
                a.edge = std::clamp(o, min, max);

                if (d <= 0.f)
                {
                    o = a.edge;
                    a.phase = Axis::Phase::Idle;
                    a.vel = 0.f;
                }
                else
                {
                    a.phase = Axis::Phase::Spring;
                    a.overshoot = o - a.edge;
                    o = a.edge + RubberBand(a.overshoot, d);
                }
            }
            else if (std::abs(a.vel) < 0.01f)
            {
                a.phase = Axis::Phase::Idle;
                a.vel = 0.f;
            }
        }
        else // Spring
        {
            // Critically damped, on the distance past the edge without the rubber band:
            // x(t) = (x0 + (v0 + w x0) t) e^(-w t). Shown rubber-banded
            const SkScalar edge { std::clamp(a.edge, min, max) };
            const SkScalar w { AKTheme::ScrollBounceFrequency };
            const SkScalar x0 { a.overshoot }, v0 { a.vel };
            const SkScalar e { std::exp(-w * dt) };
            const SkScalar x { (x0 + (v0 + w * x0) * dt) * e };
            a.vel = (v0 - w * (v0 + w * x0) * dt) * e;
            a.overshoot = x;
            o = edge + RubberBand(x, d);

            // Back inside (it never overshoots it) or close enough: done
            if (d <= 0.f || (x0 != 0.f && std::signbit(x) != std::signbit(x0)) || (std::abs(o - edge) < 0.5f && std::abs(a.vel) < 0.02f))
            {
                o = edge;
                a.phase = Axis::Phase::Idle;
                a.vel = 0.f;
            }
        }

            set(axis, o);
        running |= a.phase != Axis::Phase::Idle;
    }

    if (!running)
        m_ticker.pause();
}
