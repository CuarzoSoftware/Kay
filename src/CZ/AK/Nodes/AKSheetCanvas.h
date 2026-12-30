#ifndef CZ_AKSHEETCANVAS_H
#define CZ_AKSHEETCANVAS_H

#include <CZ/AK/Nodes/AKBakeable.h>
#include <CZ/skia/core/SkCanvas.h>

/**
 * @brief A node made of pieces of a drawing: the sheet, drawn once with Skia.
 * @ingroup AKNodes
 *
 * [0123456789] → [ 1 2 0 ]
 *
 * For small things that change on every frame between looks known beforehand, e.g. a counter's digits or
 * a level meter. An AKCanvas draws all of itself again each time, switching to its own surface: most of
 * what that costs isn't the drawing. Here the pieces go right to the window, as the rest of its images.
 *
 * Subclasses say how large the sheet is and draw it (sheetSize(), drawSheet()), and place its pieces
 * from renderEvent() with drawPiece(). When what's shown changes they call AKRenderable::addDamage(), with
 * the parts that look different, and AKNode::repaint().
 */
class CZ::AKSheetCanvas : public AKBakeable
{
public:
    /** @brief Changes tracked in addition to AKBakeable::Changes. */
    enum Changes
    {
        CHSheet = AKBakeable::CHLast, ///< redrawSheet() was called.
        CHLast                        ///< Marker for subclass chaining.
    };

    /** @brief Creates the node, added to @p parent. */
    explicit AKSheetCanvas(AKNode *parent = nullptr) noexcept : AKBakeable(parent) {}

    /** @brief Asks for drawSheet() to be called on the next frame. Also done when sheetSize() or the color scheme change. */
    void redrawSheet() noexcept { addChange(CHSheet); }

protected:
    /** @brief The sheet's size, in points. */
    virtual SkISize sheetSize() const noexcept = 0;

    /** @brief Draws the sheet, in points. The canvas is empty (transparent). */
    virtual void drawSheet(SkCanvas &canvas, const SkISize &size) = 0;

    /**
     * @brief From renderEvent(): draws a piece of the sheet.
     *
     * With the painter's opacity, blend mode and options at the moment.
     *
     * @param event What renderEvent() got. Only what's damaged is drawn.
     * @param from The piece's top left corner, in the sheet.
     * @param to Where it goes, in the node's coordinates. It's drawn at the same size.
     */
    void drawPiece(const AKRenderEvent &event, SkIPoint from, const SkIRect &to) const noexcept;

    /// @cond INTERNAL
    SkISize bakeSize() const noexcept override;
    void bakeEvent(const AKBakeEvent &event) override;
    void colorSchemeEvent(const CZColorSchemeEvent &event) override;
    /// @endcond

private:
    /// @cond INTERNAL
    SkISize m_drawnSize { 0, 0 };
    Int32 m_drawnScale { 0 };
    /// @endcond
};

#endif // CZ_AKSHEETCANVAS_H
