#include <CZ/AK/Nodes/AKSelectableList.h>
#include <CZ/AK/AKApp.h>
#include <CZ/Core/CZKeymap.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <CZ/Core/Events/CZPointerMoveEvent.h>

using namespace CZ;

static constexpr SkScalar DragDistance { 6.f };

AKSelectableList::AKSelectableList(AKNode *parent) noexcept : AKListView(parent)
{
    setKeyboardScrolling(false);

    m_selection.onChanged.subscribe(this, [this](const AKSelection::Ids &before){
        const auto bind { [this](const std::string &id){
            const size_t index { m_selection.indexOf(id) };

            if (index == AKSelection::None)
                return;

            reloadItem(index);

            if (m_bindsAbove && index > 0)
                reloadItem(index - 1);
        } };

        for (const std::string &id : before)
            if (!m_selection.contains(id))
                bind(id);

        for (const std::string &id : m_selection.selected())
            if (!before.contains(id))
                bind(id);

        onSelectionChanged.notify();
    });
}

void AKSelectableList::setRows(std::vector<std::string> ids) noexcept
{
    setItemCount(ids.size()); // Binds them
    m_selection.setOrder(std::move(ids));
}

void AKSelectableList::select(const std::vector<std::string> &ids, bool reveal) noexcept
{
    std::vector<std::string> known;

    for (const std::string &id : ids)
        if (m_selection.indexOf(id) != AKSelection::None)
            known.push_back(id);

    if (reveal && !known.empty())
        scrollToItem(m_selection.indexOf(known.front()));

    m_selection.set(known);
}

void AKSelectableList::move(int by, bool extend) noexcept
{
    m_selection.move(by, extend);
    const size_t index { m_selection.indexOf(m_selection.cursor()) };

    if (index == AKSelection::None)
        return;

    // Going up, also the title above it
    const auto &order { m_selection.order() };
    scrollToItem(by < 0 && index > 0 && order[index - 1].empty() ? index - 1 : index);
}

std::string AKSelectableList::underPointer() const noexcept
{
    const auto index { indexAt(AKApp::Get()->pointer().pos()) };
    return index && *index < m_selection.order().size() ? m_selection.order()[*index] : std::string();
}

void AKSelectableList::pointerButtonEvent(const CZPointerButtonEvent &e)
{
    AKListView::pointerButtonEvent(e);

    if (e.button == BTN_RIGHT && e.pressed)
    {
        const std::string id { underPointer() };

        if (!id.empty() && !m_selection.contains(id))
            select({ id }, false);

        if (onContextMenu)
            onContextMenu(id, e);
        return;
    }

    if (e.button != BTN_LEFT)
        return;

    // With a finger, selected once it's lifted: it may be going to scroll
    if (e.touchId)
        return tapped(e);

    if (!e.pressed)
    {
        const std::string pressed { std::exchange(m_pressed, {}) };
        m_canDrag = false;

        if (m_dragging)
            endDrag(true);
        else if (!pressed.empty())
            select({ pressed }, false);
        return;
    }

    const std::string id { underPointer() };
    m_pressed.clear();

    if (id.empty())
    {
        m_lastClick.clear();
        return;
    }

    if (CZKeymap::CtrlHeld())
    {
        m_selection.toggle(id);
        return;
    }

    if (CZKeymap::ShiftHeld())
    {
        m_selection.extendTo(id);
        return;
    }

    m_canDrag = onDrag != nullptr;
    m_pressPos = AKApp::Get()->pointer().pos();

    // Both clicks on the same row
    if (m_lastClick != id)
        m_doubleClick.reset();

    const bool twice { m_doubleClick.press() };
    m_lastClick = id;

    if (m_selection.contains(id) && m_selection.size() > 1)
        m_pressed = id;
    else
        select({ id }, false);

    if (twice && onOpen)
    {
        m_canDrag = false;
        onOpen(id);
    }
}

void AKSelectableList::tapped(const CZPointerButtonEvent &e) noexcept
{
    const std::string id { e.cancelled ? std::string() : underPointer() };

    if (e.pressed)
    {
        m_canDrag = false;
        m_pressed = id;
        return;
    }

    const std::string pressed { std::exchange(m_pressed, {}) };

    if (id.empty() || id != pressed)
    {
        m_lastClick.clear();
        return;
    }

    if (CZKeymap::CtrlHeld())
    {
        m_selection.toggle(id);
        return;
    }

    if (CZKeymap::ShiftHeld())
    {
        m_selection.extendTo(id);
        return;
    }

    if (m_lastClick != id)
        m_doubleClick.reset();

    const bool twice { m_doubleClick.press() };
    m_lastClick = id;
    select({ id }, false);

    if (twice && onOpen)
        onOpen(id);
}

void AKSelectableList::pointerMoveEvent(const CZPointerMoveEvent &e)
{
    AKListView::pointerMoveEvent(e);

    if (!m_canDrag)
        return;

    const SkPoint pos { AKApp::Get()->pointer().pos() };

    if (!m_dragging)
    {
        if (SkPoint::Distance(pos, m_pressPos) < DragDistance)
            return;

        m_dragging = true;
        grabPointer(true); // Moves keep coming outside of the list
    }

    if (onDrag)
        onDrag(pos);
}

void AKSelectableList::cancelDrag() noexcept
{
    m_canDrag = false;
    m_pressed.clear();

    if (m_dragging)
        endDrag(false);
}

void AKSelectableList::endDrag(bool dropped) noexcept
{
    m_dragging = false;
    grabPointer(false);

    if (onDragEnd)
        onDragEnd(dropped);
}

void AKSelectableList::colorSchemeEvent(const CZColorSchemeEvent &e)
{
    AKListView::colorSchemeEvent(e);
    reloadItems();
}

void AKSelectableList::windowStateEvent(const CZWindowStateEvent &e)
{
    AKListView::windowStateEvent(e);
    reloadItems(); // See activated()
}
