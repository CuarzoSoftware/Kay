#ifndef CZ_AKBACKGROUNDBLUREFFECT_H
#define CZ_AKBACKGROUNDBLUREFFECT_H

#include <CZ/AK/Effects/AKBackgroundEffect.h>
#include <CZ/Ream/RSurface.h>
#include <CZ/Core/CZColorScheme.h>
#include <CZ/Core/CZSignal.h>
#include <CZ/Core/CZRRect.h>
#include <CZ/skia/core/SkPath.h>

/**
 * @brief Background blur effect
 *
 * Applies a blur to the background of a node, with optional area and shape clipping.
 *
 * The effect can be constrained by two independent parameters:
 *
 * - **Area**: Determines the region affected by the blur. It can be set to `FullSize`
 *   to match the dimensions of the target node, or `Region` to specify a custom area.
 *
 * - **Clip**: An optional shape used for additional clipping. Supported types include
 *   `RoundRect` and `Path`.
 *
 * The final blurred region is the intersection of the specified area and the clip shape.
 *
 * The look follows the Apple materials model: the backdrop is blurred (setBlurRadius()), saturated
 * and covered by a translucent tint (setMaterial(), one per color scheme). Saturation and tint fold
 * into a single color matrix applied in the last blur pass, so they're free. Larger radii are
 * cheaper: the backdrop is processed at a proportionally lower resolution.
 *
 * With SetReduceTransparency() (accessibility, like macOS' "Reduce transparency") every effect
 * draws its material's tint fully opaque instead: the same area and clip, nothing blurred.
 *
 * @ingroup AKEffects
 */
class CZ::AKBackgroundBlurEffect : public AKBackgroundEffect
{
public:

    /**
     * @brief Change flags used for tracking internal state updates.
     */
    enum Changes
    {
        CHArea,        ///< Indicates that the blur area has changed.
        CHClip,        ///< Indicates that the clipping shape has changed.
        CHColorScheme, ///< Indicates that the color scheme has changed.
        CHMaterial,    ///< Indicates that the blur radius or a material has changed.
        CHLast         ///< Sentinel value (not used directly).
    };

    /**
     * @brief Defines how the blur area is determined relative to the target node.
     *
     * @see setFullSize() and setRegion()
     */
    enum AreaType
    {
        FullSize,  ///< The blur covers the full size of the target node.
        Region     ///< The blur is restricted to a custom-defined region.
    };

    /**
     * @brief Specifies the type of additional clipping applied to the blur area.
     *
     * @see setRoundRectClip(), setPathClip() and clearClip()
     */
    enum ClipType
    {
        NoClip,     ///< No additional clipping.
        RoundRect,  ///< A rounded rectangle shape is used as a clip.
        Path        ///< A custom path is used as a clip.
    };

    /**
     * @brief Color treatment applied over the blurred backdrop.
     */
    struct Material
    {
        /// Saturation multiplier of the blurred backdrop (1 = unchanged, like CSS `saturate()`).
        SkScalar saturation;

        /// Color drawn over the saturated backdrop (unpremultiplied), its alpha being the opacity.
        SkColor4f tint;
    };

    /// Default light material (macOS-like: `saturate(180%)` under rgba(251, 251, 253, 0.8)).
    static constexpr Material DefaultLightMaterial { 1.8f, { 251.f/255.f, 251.f/255.f, 253.f/255.f, 0.8f } };

    /// Default dark material (macOS-like: `saturate(180%)` under rgba(22, 22, 23, 0.8)).
    static constexpr Material DefaultDarkMaterial { 1.8f, { 22.f/255.f, 22.f/255.f, 23.f/255.f, 0.8f } };

    /// Default blur radius (Gaussian standard deviation, logical units).
    static constexpr SkScalar DefaultBlurRadius { 20.f };

    /**
     * @brief Constructs a new background blur effect.
     *
     * @param target The node to which this effect is applied. Can be nullptr.
     */
    AKBackgroundBlurEffect(AKNode *target = nullptr) noexcept;
    ~AKBackgroundBlurEffect() noexcept;

    /**
     * @brief Makes every blur effect of the process opaque: the material's tint without
     *        transparency, nothing blurred (or blurred again if @p reduce is `false`).
     *
     * Repaints the effects already shown. `false` by default.
     */
    static void SetReduceTransparency(bool reduce) noexcept;

    /// See SetReduceTransparency().
    static bool ReduceTransparency() noexcept;

    /**
     * @brief Sets the blur radius: the Gaussian standard deviation in logical units (like CSS `blur()`).
     *
     * Clamped to [6, 96]. Defaults to DefaultBlurRadius.
     */
    void setBlurRadius(SkScalar radius) noexcept;

    /// @see setBlurRadius()
    SkScalar blurRadius() const noexcept { return m_blurRadius; }

    /**
     * @brief Sets the material used while the target node has the @p scheme color scheme.
     *
     * CZColorScheme::Unknown sets the light one. Defaults to DefaultLightMaterial and DefaultDarkMaterial.
     */
    void setMaterial(CZColorScheme scheme, const Material &material) noexcept;

    /// @see setMaterial()
    const Material &material(CZColorScheme scheme) const noexcept
    {
        return scheme == CZColorScheme::Dark ? m_darkMaterial : m_lightMaterial;
    }

    /**
     * @brief Returns the current area type (FullSize or Region).
     *
     * Defaults to AreaType::FullSize
     */
    AreaType areaType() const noexcept { return m_areaType; }

    /**
     * @brief Returns the current clip type (NoClip, RoundRect, or Path).
     *
     * Defaults to ClipType::NoClip
     */
    ClipType clipType() const noexcept { return m_clipType; }

    /**
     * @brief Sets the blur area to match the full size of the target node.
     */
    void setFullSize() noexcept;

    /**
     * @brief Sets a custom region to limit the blur area.
     *
     * The region is specified relative to the target node.
     */
    void setRegion(const SkRegion &region) noexcept;

    /**
     * @brief Returns the currently set region used for the blur area.
     */
    const SkRegion &region() const noexcept { return m_userRegion; };

    /**
     * @brief Removes any additional clipping (round rect or path).
     *
     * Note: This does not affect the blur area (FullSize or Region).
     */
    void clearClip() noexcept;

    /**
     * @brief Applies a rounded rectangle clip to further restrict the blur area.
     *
     * This replaces any previously set clip (RoundRect or Path).
     * The clip is defined relative to the target node.
     */
    void setRoundRectClip(const CZRRect &rRect) noexcept;

    /**
     * @brief Returns the currently set rounded rectangle clip.
     */
    const CZRRect &roundRectClip() const noexcept { return m_rRectClip; };

    /**
     * @brief Applies a path clip to further restrict the blur area.
     *
     * This replaces any previously set clip (RoundRect or Path).
     * The path is defined relative to the target node.
     */
    void setPathClip(const SkPath &path) noexcept;

    /**
     * @brief Returns the currently set path clip.
     */
    const SkPath &pathClip() const noexcept { return m_pathClip; };

    /**
     * @brief Signal emitted when the target node's layout changes.
     *
     * This signal should be used to update dependent data (such as the region,
     * path, etc.) when the blur area is not set to @c FullSize.
     */
    CZSignal<> onTargetLayoutUpdated;

    /**
     * @brief Draws the blurred background as last rendered on screen.
     *
     * E.g. to include it when rendering the target node's content offscreen (window captures).
     * It's drawn in the target node's local coordinates (logical units: set the canvas matrix to
     * place and scale it), clipped to the effect's area and shape (antialiased).
     *
     * @return `false` if it hasn't been rendered yet (nothing is drawn).
     */
    bool drawBlurred(SkCanvas &canvas) const noexcept;

    /**
     * @brief Emitted when the blurred background is updated (what drawBlurred() draws changed).
     *
     * Emitted while rendering the scene.
     */
    CZSignal<> onBlurred;

protected:
    using AKBackgroundEffect::effectRect;
    /** @brief Recalculates the effect rect, the final blurred region and the capture area when the target rect changes. */
    void targetNodeRectCalculated() override;
    /** @brief Downsamples and blurs the captured background, then draws it with the vibrancy effect and optional clipping. */
    void renderEvent(const AKRenderEvent &event) override;
    /** @brief Notified when the effect is attached to a different target node (no-op). */
    void onTargetNodeChanged() override { /* Nothing to free here */ }
private:
    using AKBackgroundEffect::setStackPosition;
    SkRegion m_userRegion, m_finalRegion;
    CZRRect m_rRectClip;
    SkPath m_pathClip;
    AreaType m_areaType { FullSize };
    SkScalar m_blurRadius { DefaultBlurRadius };
    Material m_lightMaterial { DefaultLightMaterial };
    Material m_darkMaterial { DefaultDarkMaterial };
    void updateTrackerScale() noexcept;
    ClipType m_clipType { NoClip };
    std::shared_ptr<RSurface> m_blur;
    std::shared_ptr<RSurface> m_blur2;
    SkIRect m_prevSrc { 0, 0, 0, 0 }; // Backdrop rect last blurred (target coordinates)
    std::shared_ptr<RImage> m_firstQuarterCircleMasks[4];
};

#endif // CZ_AKBACKGROUNDBLUREFFECT_H
