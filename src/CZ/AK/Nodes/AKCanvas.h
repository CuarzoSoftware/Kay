#ifndef CZ_AKCANVAS_H
#define CZ_AKCANVAS_H

#include <CZ/AK/Nodes/AKBakeable.h>
#include <CZ/skia/core/SkCanvas.h>
#include <CZ/skia/core/SkRegion.h>

/**
 * @brief A node drawn with Skia by its draw(), only when redraw() was called (or it was resized,
 *        or its color scheme changed).
 * @ingroup AKNodes
 *
 * The base of custom controls and views: subclasses implement draw() with an SkCanvas in points
 * (already scaled for the screen), and Kay keeps the result in a texture, composited for free
 * while nothing changes (see AKBakeable).
 *
 * @code
 * class Dial : public AKCanvas
 * {
 * public:
 *     void setValue(float v) { m_value = v; redraw(); }
 * protected:
 *     void draw(SkCanvas &c, const SkSize &size) override
 *     {
 *         SkPaint paint;
 *         paint.setAntiAlias(true);
 *         c.drawArc(SkRect::MakeSize(size), -90.f, 360.f * m_value, true, paint);
 *     }
 * private:
 *     float m_value {};
 * };
 * @endcode
 *
 * It also has small helpers custom controls need: the pointer's position relative to the node
 * (pointerPos()), grabbing the pointer while dragging (grabPointer()), telling double clicks
 * (doubleClick()) and the modifier keys held (Ctrl(), Shift(), Alt()).
 */
class CZ::AKCanvas : public AKBakeable
{
public:
    /** @brief Changes tracked in addition to AKBakeable::Changes. */
    enum Changes
    {
        CHRedraw = AKBakeable::CHLast, ///< redraw() was called.
        CHLast                         ///< Marker for subclass chaining.
    };

    /** @brief Creates the canvas, added to @p parent. */
    explicit AKCanvas(AKNode *parent = nullptr) noexcept : AKBakeable(parent) {}

    /** @brief Asks for draw() to be called on the next frame. */
    void redraw() noexcept { addChange(CHRedraw); }

    /** @brief The node's size, in points. */
    SkSize size() const noexcept { return SkSize::Make(SkIntToScalar(worldRect().width()), SkIntToScalar(worldRect().height())); }

    /** @brief The pointer's position relative to the node, in points. */
    SkPoint pointerPos() const noexcept;

    /**
     * @brief Keeps the pointer events coming to this node while dragging, wherever the pointer
     *        goes (false: releases it, if it has it).
     */
    void grabPointer(bool grab) noexcept;

    /**
     * @brief Whether this press is the second one of a double click (call it once per press).
     *
     * Within CZMouseSettings::DoubleClickMs() of the previous press on this node. A third press is
     * the first of the next double click.
     */
    bool doubleClick() noexcept;

    /** @brief Whether a Control key is held. */
    static bool Ctrl() noexcept;
    /** @brief Whether a Shift key is held. */
    static bool Shift() noexcept;
    /** @brief Whether an Alt key is held. */
    static bool Alt() noexcept;

protected:
    /**
     * @brief Draws the whole node in points (the canvas is scaled for the screen), over a
     *        transparent background.
     *
     * Called on the frame after redraw(), a resize or a color scheme change.
     */
    virtual void draw(SkCanvas &canvas, const SkSize &size) = 0;

    /**
     * @brief From draw(): what it painted opaque, so the scene draws nothing under it.
     *
     * @p rect in points (by default the whole node), its corners rounded by @p radius (left out).
     * Forgotten each time it's drawn: call it again on each draw() that paints it.
     *
     * Worth it for large areas (e.g. a document view). Small controls are better without: the
     * scene works out the regions of every node on each frame, which costs more than blending a
     * few pixels.
     */
    void setOpaque(SkScalar radius = 0.f) noexcept;
    /** @copydoc setOpaque(SkScalar) */
    void setOpaque(const SkRect &rect, SkScalar radius = 0.f) noexcept;

    /** @brief From draw(): it painted nothing this time (the scene skips it). Forgotten each time it's drawn. */
    void setInvisible() noexcept { m_invisible = true; }

    void bakeEvent(const AKBakeEvent &event) override;
    void colorSchemeEvent(const CZColorSchemeEvent &event) override;

private:
    /// @cond INTERNAL
    SkRegion m_opaque;
    UInt64 m_lastPressMs { 0 };
    bool m_invisible { false };
    /// @endcond
};

#endif // CZ_AKCANVAS_H
