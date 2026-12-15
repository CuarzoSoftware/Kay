#include <CZ/AK/Nodes/AKCanvas.h>
#include <CZ/AK/AKApp.h>
#include <CZ/AK/AKScene.h>
#include <CZ/AK/Events/AKBakeEvent.h>
#include <CZ/Core/CZCore.h>
#include <CZ/Core/CZKeymap.h>
#include <CZ/Core/CZMouseSettings.h>
#include <CZ/Core/CZTime.h>
#include <CZ/Ream/RPass.h>
#include <CZ/Ream/RSurface.h>
#include <linux/input-event-codes.h>
#include <cmath>

using namespace CZ;

void AKCanvas::bakeEvent(const AKBakeEvent &e)
{
    if (e.damage.isEmpty() && !e.changes.test(CHRedraw))
        return;

    const SkIRect full { SkIRect::MakeSize(worldRect().size()) };

    if (full.isEmpty())
        return;

    auto pass { e.surface->beginPass(RPassCap_SkCanvas) };
    auto *c { pass->getCanvas() };
    c->save();
    c->clipIRect(full);
    c->clear(SK_ColorTRANSPARENT);
    m_opaque.setEmpty();
    m_invisible = false;
    draw(*c, SkSize::Make(SkIntToScalar(full.width()), SkIntToScalar(full.height())));
    c->restore();

    // What draw() said it painted opaque (node coordinates, as the scene reads them)
    m_opaque.op(full, SkRegion::kIntersect_Op);
    opaqueRegion = m_opaque;

    if (m_invisible)
        invisibleRegion.setRect(full);
    else
        invisibleRegion.setEmpty();

    e.damage.op(full, SkRegion::kUnion_Op);
}

void AKCanvas::colorSchemeEvent(const CZColorSchemeEvent &e)
{
    AKBakeable::colorSchemeEvent(e);
    redraw();
}

void AKCanvas::setOpaque(SkScalar radius) noexcept
{
    setOpaque(SkRect::Make(SkIRect::MakeSize(worldRect().size())), radius);
}

void AKCanvas::setOpaque(const SkRect &rect, SkScalar radius) noexcept
{
    // The whole pixels inside it, without its corners: a cross (as AKRoundSolidColor's)
    SkIRect in;
    rect.roundIn(&in);
    const int r { int(std::ceil(std::max(0.f, radius))) };

    if (in.isEmpty())
        return;

    if (r == 0)
    {
        m_opaque.op(in, SkRegion::kUnion_Op);
        return;
    }

    if (in.width() > 2 * r)
        m_opaque.op(SkIRect::MakeLTRB(in.left() + r, in.top(), in.right() - r, in.bottom()), SkRegion::kUnion_Op);

    if (in.height() > 2 * r)
        m_opaque.op(SkIRect::MakeLTRB(in.left(), in.top() + r, in.right(), in.bottom() - r), SkRegion::kUnion_Op);
}

SkPoint AKCanvas::pointerPos() const noexcept
{
    const SkPoint p { AKApp::Get()->pointer().pos() };
    return { p.x() - SkIntToScalar(worldRect().x()), p.y() - SkIntToScalar(worldRect().y()) };
}

void AKCanvas::grabPointer(bool grab) noexcept
{
    if (!scene())
        return;

    if (grab)
        scene()->setPointerGrab(this);
    else if (scene()->pointerGrab() == this)
        scene()->setPointerGrab(nullptr);
}

bool AKCanvas::doubleClick() noexcept
{
    const UInt64 now { CZTime::Ms() };
    const bool twice { now - m_lastPressMs < CZMouseSettings::DoubleClickMs() };
    m_lastPressMs = twice ? 0 : now;
    return twice;
}

static bool Pressed(UInt32 a, UInt32 b) noexcept
{
    auto core { CZCore::Get() };
    auto keymap { core ? core->keymap() : nullptr };
    return keymap && (keymap->pressedKeys().contains(a) || keymap->pressedKeys().contains(b));
}

bool AKCanvas::Ctrl() noexcept { return Pressed(KEY_LEFTCTRL, KEY_RIGHTCTRL); }
bool AKCanvas::Shift() noexcept { return Pressed(KEY_LEFTSHIFT, KEY_RIGHTSHIFT); }
bool AKCanvas::Alt() noexcept { return Pressed(KEY_LEFTALT, KEY_RIGHTALT); }
