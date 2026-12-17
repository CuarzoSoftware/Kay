#include <CZ/AK/AKSelection.h>
#include <algorithm>
#include <cmath>

using namespace CZ;

void AKSelection::setOrder(std::vector<std::string> ids) noexcept
{
    m_order = std::move(ids);
    m_index.clear();

    for (size_t i = 0; i < m_order.size(); i++)
        if (!m_order[i].empty())
            m_index.emplace(m_order[i], i);

    Ids still { m_selected };
    std::erase_if(still, [this](const std::string &id){ return !m_index.contains(id); });
    change(std::move(still));
}

size_t AKSelection::indexOf(const std::string &id) const noexcept
{
    const auto it { m_index.find(id) };
    return it == m_index.end() ? None : it->second;
}

void AKSelection::rename(const std::string &from, const std::string &to) noexcept
{
    if (m_anchor == from)
        m_anchor = to;

    if (m_cursor == from)
        m_cursor = to;

    if (m_selected.erase(from))
        m_selected.insert(to);
}

std::vector<std::string> AKSelection::ids() const noexcept
{
    std::vector<std::string> out;

    for (const std::string &id : m_order)
        if (!id.empty() && m_selected.contains(id))
            out.push_back(id);

    return out;
}

bool AKSelection::change(Ids ids) noexcept
{
    if (ids == m_selected)
        return false;

    const Ids before { std::exchange(m_selected, std::move(ids)) };
    onChanged.notify(before);
    return true;
}

AKSelection::Ids AKSelection::range(const std::string &from, const std::string &to) const noexcept
{
    const size_t a { indexOf(from) }, b { indexOf(to) };
    Ids out;

    if (a == None || b == None)
        return out;

    for (size_t i = std::min(a, b); i <= std::max(a, b); i++)
        if (!m_order[i].empty())
            out.insert(m_order[i]);

    return out;
}

bool AKSelection::set(const std::vector<std::string> &ids) noexcept
{
    if (!ids.empty())
        m_anchor = m_cursor = ids.front();

    return change({ ids.begin(), ids.end() });
}

bool AKSelection::selectAll() noexcept
{
    Ids all { m_order.begin(), m_order.end() };
    all.erase(std::string());
    return change(std::move(all));
}

bool AKSelection::toggle(const std::string &id) noexcept
{
    Ids ids { m_selected };

    if (!ids.erase(id))
        ids.insert(id);

    m_anchor = m_cursor = id;
    return change(std::move(ids));
}

bool AKSelection::extendTo(const std::string &id) noexcept
{
    if (indexOf(m_anchor) == None)
        return set({ id });

    m_cursor = id;
    return change(range(m_anchor, id));
}

bool AKSelection::move(int by, bool extend) noexcept
{
    if (m_index.empty() || by == 0)
        return false;

    const int64_t size { int64_t(m_order.size()) };
    const int64_t step { by > 0 ? 1 : -1 };
    const size_t cursor { indexOf(m_cursor) };
    int64_t at { cursor == None || m_selected.empty() ? (by > 0 ? -1 : size) : int64_t(cursor) };
    std::string to;

    // Over the ones that can't be selected, up to the last one that can
    for (int left = std::abs(by); left > 0 && at + step >= 0 && at + step < size; )
    {
        at += step;

        if (!m_order[size_t(at)].empty())
        {
            to = m_order[size_t(at)];
            left--;
        }
    }

    // Already at the end
    if (to.empty())
        to = m_cursor;

    m_cursor = to;

    if (!extend || indexOf(m_anchor) == None)
        m_anchor = m_cursor;

    return change(range(m_anchor, m_cursor));
}
