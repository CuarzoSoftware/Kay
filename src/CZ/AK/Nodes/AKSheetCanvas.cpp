#include <CZ/AK/Nodes/AKSheetCanvas.h>
#include <CZ/AK/Events/AKBakeEvent.h>
#include <CZ/AK/Events/AKRenderEvent.h>
#include <CZ/Ream/RPainter.h>
#include <CZ/Ream/RPass.h>
#include <CZ/Ream/RSurface.h>
#include <algorithm>

using namespace CZ;

SkISize AKSheetCanvas::bakeSize() const noexcept
{
    const SkISize size { sheetSize() };
    return { std::max(1, size.width()), std::max(1, size.height()) };
}

void AKSheetCanvas::bakeEvent(const AKBakeEvent &e)
{
    // Damaged only: what's shown of the sheet changed, not the sheet
    if (!e.changes.test(CHSheet) && m_drawnSize == bakeSize() && m_drawnScale == scale())
        return;

    m_drawnSize = bakeSize();
    m_drawnScale = scale();

    auto pass { e.surface->beginPass(RPassCap_SkCanvas) };
    auto *c { pass->getCanvas() };
    c->save();
    c->clipIRect(SkIRect::MakeSize(m_drawnSize));
    c->clear(SK_ColorTRANSPARENT);
    drawSheet(*c, m_drawnSize);
    c->restore();
    e.damage.op(SkIRect::MakeSize(worldRect().size()), SkRegion::kUnion_Op);
}

void AKSheetCanvas::colorSchemeEvent(const CZColorSchemeEvent &e)
{
    AKBakeable::colorSchemeEvent(e);
    redrawSheet();
}

void AKSheetCanvas::drawPiece(const AKRenderEvent &e, SkIPoint from, const SkIRect &to) const noexcept
{
    const SkIRect dst { to.makeOffset(e.rect.x(), e.rect.y()) };

    if (!surface() || dst.isEmpty() || !e.damage.intersects(dst))
        return;

    // In pixels: drawn 1:1, never resampled
    const SkScalar s { SkScalar(m_drawnScale) };
    RDrawImageInfo info {};
    info.image = surface()->image();
    info.srcScale = 1.f;
    info.src = SkRect::MakeXYWH(SkScalar(from.x()) * s, SkScalar(from.y()) * s, SkScalar(to.width()) * s, SkScalar(to.height()) * s);
    info.dst = dst;
    info.minFilter = info.magFilter = RImageFilter::Nearest;
    e.pass->getPainter()->drawImage(info, &e.damage);
}
