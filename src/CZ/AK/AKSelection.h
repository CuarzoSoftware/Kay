#ifndef CZ_AKSELECTION_H
#define CZ_AKSELECTION_H

#include <CZ/AK/AK.h>
#include <CZ/Core/CZSignal.h>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

/**
 * @brief Which items of a list are selected, as in macOS's: one or several, with clicks and the
 *        arrow keys.
 *
 * Only the model: it has no node and draws nothing. Items are told by their ids, in the order they're
 * shown (setOrder()), so they stay selected when the list changes. An empty id is a row that can't be
 * selected (e.g. the title of a group), which keeps indexes the same as the rows'.
 *
 * Selecting several at once goes from the anchor (the last one selected alone) to the cursor (the last
 * one reached). See AKSelectableList for a list view with one.
 */
class CZ::AKSelection
{
public:
    using Ids = std::set<std::string>;
    static constexpr size_t None { SIZE_MAX };

    /** @brief The items, in order. Those selected which aren't there anymore no longer are. */
    void setOrder(std::vector<std::string> ids) noexcept;
    const std::vector<std::string> &order() const noexcept { return m_order; }

    /** @brief Where the item @p id is in order(), or None. */
    size_t indexOf(const std::string &id) const noexcept;

    /** @brief The item @p from is called @p to now: if it was selected, it still is. Before setOrder(). */
    void rename(const std::string &from, const std::string &to) noexcept;

    const Ids &selected() const noexcept { return m_selected; }
    bool contains(const std::string &id) const noexcept { return m_selected.contains(id); }
    size_t size() const noexcept { return m_selected.size(); }
    bool empty() const noexcept { return m_selected.empty(); }

    /** @brief The ones selected, in the order they're shown. */
    std::vector<std::string> ids() const noexcept;

    const std::string &anchor() const noexcept { return m_anchor; }
    const std::string &cursor() const noexcept { return m_cursor; }

    /// @name Changes
    /// Each returns whether the selection changed (then onChanged was emitted).
    /// @{

    /** @brief Selects only @p ids. The first one is the anchor and the cursor. */
    bool set(const std::vector<std::string> &ids) noexcept;
    bool clear() noexcept { return set({}); }
    bool selectAll() noexcept;

    /** @brief Adds @p id, or takes it out (a Ctrl click). */
    bool toggle(const std::string &id) noexcept;

    /** @brief Selects from the anchor to @p id (a Shift click). Only @p id if there's no anchor. */
    bool extendTo(const std::string &id) noexcept;

    /**
     * @brief Moves the cursor @p by items and selects it, or with @p extend, from the anchor to it
     *        (the arrow keys, and with Shift). With none selected, it starts at the first or last one.
     */
    bool move(int by, bool extend) noexcept;
    /// @}

    /** @brief Emitted when the selection changes, with what was selected before. */
    CZSignal<const Ids &> onChanged;

private:
    bool change(Ids ids) noexcept;
    Ids range(const std::string &from, const std::string &to) const noexcept;

    std::vector<std::string> m_order;
    std::unordered_map<std::string, size_t> m_index;
    Ids m_selected;
    std::string m_anchor, m_cursor;
};

#endif // CZ_AKSELECTION_H
