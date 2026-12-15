#ifndef CZ_AKRESIZEHANDLE_H
#define CZ_AKRESIZEHANDLE_H

#include <CZ/AK/Nodes/AKContainer.h>
#include <CZ/Core/CZSignal.h>

/**
 * @brief Invisible strip the user drags to change the width of a column (e.g. a sidebar or a list).
 *
 * By default it's inside of the column, over its trailing edge. It can also be put at the leading
 * edge of the node after the column (e.g. not to cover the column's scroll bar):
 *
 * @code
 * AKContainer column { YGFlexDirectionColumn, false, &row };
 * AKContainer page { YGFlexDirectionColumn, false, &row };
 * AKResizeHandle handle { column, &page }; // Once both have their children: it goes above them
 * handle.setRange(150.f, 400.f);
 * handle.onResized.subscribe(&column, [&column](SkScalar width){ column.layout().setWidth(width); });
 * @endcode
 *
 * The width never goes past what the column's siblings leave free (their minimum widths).
 */
class CZ::AKResizeHandle : public AKContainer
{
public:
    /**
     * @param column The node resized (must outlive the handle).
     * @param parent Where the handle is: `nullptr` or @p column, at its trailing edge, else at the leading edge of @p parent.
     */
    AKResizeHandle(AKNode &column, AKNode *parent = nullptr) noexcept;

    static constexpr SkScalar Width { 6.f }; ///< Grabbable width

    /** @brief The widths it can be dragged to. */
    void setRange(SkScalar minWidth, SkScalar maxWidth) noexcept;
    SkScalar minWidth() const noexcept { return m_min; }
    SkScalar maxWidth() const noexcept { return m_max; }

    /** @brief Whether the user is dragging it right now. */
    bool resizing() const noexcept { return m_resizing; }

    /** @brief Ends the drag. */
    void stop() noexcept;

    /** @brief The width the column should take now, while it's dragged. */
    CZSignal<SkScalar> onResized;

protected:
    void pointerButtonEvent(const CZPointerButtonEvent &e) override;
    void pointerMoveEvent(const CZPointerMoveEvent &e) override;

private:
    /// The widest the column can be now: the maximum, or less if its siblings need the room.
    SkScalar availableMax() const noexcept;

    AKNode &m_column;
    SkScalar m_min { 0.f }, m_max { 10000.f };
    SkScalar m_startWidth {}, m_startX {};
    bool m_resizing { false };
};

#endif // CZ_AKRESIZEHANDLE_H
