#ifndef CZ_AKSELECTABLELIST_H
#define CZ_AKSELECTABLELIST_H

#include <CZ/AK/AKSelection.h>
#include <CZ/AK/Nodes/AKListView.h>
#include <CZ/Core/CZDoubleClick.h>

/**
 * @brief A list view whose rows are selected, opened and dragged like macOS's.
 *
 * - A click selects a row, with Ctrl it's added or taken out, with Shift they're selected up to it.
 * - A double click opens it (onOpen), a right click selects it if it isn't (onContextMenu).
 * - The ones selected are dragged (onDrag, onDragEnd): the app shows what's dragged and drops it.
 * - The app moves the selection with the keys (move(), e.g. from its window's arrow keys): the list
 *   isn't scrolled by them.
 *
 * Rows are told by their ids (setRows()), an empty one can't be selected (e.g. the title of a group).
 * The app makes and binds the cells, as in any AKListView: use selected() and activated() to draw them,
 * they're bound again when those change.
 *
 * @ingroup AKNodes
 */
class CZ::AKSelectableList : public AKListView
{
public:
    AKSelectableList(AKNode *parent = nullptr) noexcept;

    /** @brief The rows (instead of setItemCount()), bound again. The ones selected that are still there stay so. */
    void setRows(std::vector<std::string> ids) noexcept;

    /** @brief Which rows are selected. Change it with the functions below, which also scroll to them. */
    const AKSelection &model() const noexcept { return m_selection; }

    bool selected(const std::string &id) const noexcept { return m_selection.contains(id); }

    /** @brief The ids of the rows selected, in order. */
    std::vector<std::string> selection() const noexcept { return m_selection.ids(); }

    /** @brief Selects only @p ids (the unknown ones are ignored). @p reveal: scrolls to the first one. */
    void select(const std::vector<std::string> &ids, bool reveal = true) noexcept;
    void selectAll() noexcept { m_selection.selectAll(); }

    /** @brief Moves the selection @p by rows and scrolls to it, see AKSelection::move(). */
    void move(int by, bool extend) noexcept;

    /** @brief Ends a drag without dropping (e.g. with Escape). */
    void cancelDrag() noexcept;
    bool dragging() const noexcept { return m_dragging; }

    /** @brief Emitted after the rows selected change. */
    CZSignal<> onSelectionChanged;

    std::function<void(const std::string &id)> onOpen; ///< Clicked twice
    std::function<void(const std::string &id, const CZPointerButtonEvent &e)> onContextMenu; ///< Right click. Empty: not over a row
    std::function<void(SkPoint pos)> onDrag;       ///< The ones selected are dragged (surface coordinates). Not set: they can't be
    std::function<void(bool dropped)> onDragEnd;   ///< false: cancelled

protected:
    /** @brief Also binds the row above each one whose selection changes (e.g. it draws the line between them). Off by default. */
    void setBindsRowAbove(bool binds) noexcept { m_bindsAbove = binds; }

    AKSelection m_selection;

    void pointerButtonEvent(const CZPointerButtonEvent &e) override;
    void pointerMoveEvent(const CZPointerMoveEvent &e) override;
    void colorSchemeEvent(const CZColorSchemeEvent &e) override;
    void windowStateEvent(const CZWindowStateEvent &e) override;

private:
    /// @cond INTERNAL
    std::string underPointer() const noexcept; // Empty: none
    void tapped(const CZPointerButtonEvent &e) noexcept; // With a finger
    void endDrag(bool dropped) noexcept;
    std::string m_pressed;   // Selected already, with others: only it once released (they may be dragged)
    std::string m_lastClick;
    CZDoubleClick m_doubleClick;
    SkPoint m_pressPos {};
    bool m_canDrag { false }, m_dragging { false }, m_bindsAbove { false };
    /// @endcond
};

#endif // CZ_AKSELECTABLELIST_H
