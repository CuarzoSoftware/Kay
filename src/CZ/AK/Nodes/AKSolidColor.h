#ifndef CZ_AKSOLIDCOLOR_H
#define CZ_AKSOLIDCOLOR_H

#include <CZ/AK/Nodes/AKRenderable.h>
#include <CZ/Core/CZBitset.h>
#include <CZ/Core/CZAdaptive.h>
#include <CZ/skia/core/SkPaint.h>

/**
 * @brief Node for displaying solid colors.
 *
 * The fill is the node's AKRenderable::setColor(): a @ref CZAdaptiveColor, resolved for the current
 * color scheme and again when it changes.
 */
class CZ::AKSolidColor : public AKRenderable
{
public:
    /** @brief Creates it, filled with @p color. */
    AKSolidColor(CZAdaptiveColor color, AKNode *parent = nullptr) noexcept :
        AKRenderable(RenderableHint::SolidColor, parent)
    {
        setColor(color);
    }

    /** @brief The adaptive fill color. */
    CZAdaptiveColor color() const noexcept { return adaptiveColor(); }

protected:
    using AKRenderable::addDamage;
    using AKRenderable::opaqueRegion;
    void renderEvent(const AKRenderEvent &event) override;
};

#endif // CZ_AKSOLIDCOLOR_H
