#include <CZ/AK/Nodes/AKRoundSolidColor.h>
#include <CZ/AK/AKApp.h>

using namespace CZ;

AKRoundSolidColor::AKRoundSolidColor(CZAdaptiveColor color, CZBorderRadius borderRadius, AKNode *parent) noexcept : AKNinePatch({}, {}, parent)
{
    enableReplaceImageColor(true);
    setColor(color);
    setBorderRadius(borderRadius);

    // The fill is resolved again by AKRenderable
    onColorSchemeChanged.subscribe(this, [this](CZColorScheme) { resolveStrokeColor(); });
}

void AKRoundSolidColor::setBackgroundColor(CZAdaptiveColor color) noexcept
{
    if (color == adaptiveColor())
        return;

    setColor(color);
    addChange(CHBackgroundColor);
}

void AKRoundSolidColor::setStrokeColor(CZAdaptiveColor color) noexcept
{
    m_adaptiveStrokeColor = color;
    resolveStrokeColor();
}

void AKRoundSolidColor::resolveStrokeColor() noexcept
{
    const SkColor color { m_adaptiveStrokeColor.resolve(colorScheme()) };

    if (color == m_strokeColor)
        return;

    m_strokeColor = color;
    addChange(CHStrokeColor);
}

void AKRoundSolidColor::setStrokeWidth(Int32 width) noexcept
{
    if (width < 0) width = 0;
    if (width == m_strokeWidth)
        return;
    m_strokeWidth = width;
    addChange(CHStrokeWidth);
}

void AKRoundSolidColor::setBorderRadius(const CZBorderRadius &borderRadius) noexcept
{
    CZBorderRadius clamped {
        std::max(0, borderRadius.fTL),
        std::max(0, borderRadius.fTR),
        std::max(0, borderRadius.fBR),
        std::max(0, borderRadius.fBL)
    };

    if (clamped == m_borderRadius)
        return;

    m_borderRadius = clamped;
    addChange(CHBorderRadius);
}

void AKRoundSolidColor::onSceneBegin()
{
    const auto &ch { changes() };

    // Without a stroke the shape is tinted with the color (see AKRenderable::enableReplaceImageColor())
    const bool tinted { m_strokeWidth == 0 || SkColorGetA(m_strokeColor) == 0 };

    if (ch.testAnyOf(CHStrokeColor, CHStrokeWidth))
        enableReplaceImageColor(tinted);

    // Tinted: an opaque white shape. The painter multiplies the image's alpha by the color's
    // (RPainter::ReplaceImageColor), so a shape drawn with the color too had its alpha applied
    // twice (e.g. a 15% fill showed at ~2%). Shared by every fill with the same radii, and not
    // made again when the color changes. With a stroke both colors are drawn into the image.
    if (ch.testAnyOf(CHBorderRadius, CHLayoutScale, CHStrokeColor, CHStrokeWidth) || (!tinted && ch.test(CHColor)))
    {
        m_asset = theme()->RRect9Patch.get(m_borderRadius.fTL, m_borderRadius.fTR, m_borderRadius.fBR, m_borderRadius.fBL, scale(),
                                           tinted ? SK_ColorWHITE : backgroundColor(), strokeWidth(), strokeColor());

        // It couldn't be created (e.g. the asset broker failed for this device): nothing is drawn,
        // rather than crashing
        if (m_asset)
        {
            setImage(m_asset->image);
            setCenter(m_asset->center);
        }
        else
            setImage(nullptr);
    }

    AKNinePatch::onSceneBegin();

    if (ch.testAnyOf(CHLayoutSize, CHImage, CHBorderRadius, CHColor, CHColorFactor, CHReplaceImageColorEnabled, CHOpacity))
    {
        if (effectiveOpacity() >= 1.f && colorFactor().fA >= 1.f && SkColorGetA(color()) == 255)
        {
            opaqueRegion.setRect(m_regions[C].dst);
            opaqueRegion.op(m_regions[T].dst, SkRegion::kUnion_Op);
            opaqueRegion.op(m_regions[L].dst, SkRegion::kUnion_Op);
            opaqueRegion.op(m_regions[R].dst, SkRegion::kUnion_Op);
            opaqueRegion.op(m_regions[B].dst, SkRegion::kUnion_Op);

            if (SkColorGetA(m_strokeColor) != 255 && m_strokeWidth > 0)
            {
                const auto rect { SkIRect::MakeSize(worldRect().size()).makeInset(m_strokeWidth, m_strokeWidth) };
                opaqueRegion.op(rect, SkRegion::Op::kIntersect_Op);
            }
        }
        else
            opaqueRegion.setEmpty();
    }
}
