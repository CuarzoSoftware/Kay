#include <CZ/AK/Nodes/AKEmojiPicker.h>
#include <CZ/AK/Nodes/AKCanvas.h>
#include <CZ/AK/AKApp.h>
#include <CZ/AK/AKDraw.h>
#include <CZ/AK/AKEmoji.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/Core/CZCore.h>
#include <CZ/Core/CZKeymap.h>
#include <CZ/Core/Events/CZKeyboardKeyEvent.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <CZ/Core/Events/CZPointerEnterEvent.h>
#include <CZ/Core/Events/CZPointerLeaveEvent.h>
#include <CZ/Core/Events/CZPointerMoveEvent.h>
#include <CZ/skia/modules/skparagraph/include/ParagraphBuilder.h>
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include <algorithm>
#include <cmath>

using namespace CZ;

static constexpr UInt32 HoldMs { 450 };
static constexpr SkScalar HighlightRadius { 6.f };
static constexpr SkScalar BubblePadding { 4.f };

/// Draws @p emoji centered in @p cell, always with the emoji font (text fonts have a few too, in black).
static void DrawEmoji(SkCanvas &canvas, const std::string &emoji, const SkRect &cell) noexcept
{
    using namespace skia::textlayout;
    TextStyle style;
    style.setFontFamilies({ AKEmojiFamily() });
    style.setFontSize(AKEmojiPicker::EmojiSize);

    ParagraphStyle paragraphStyle;
    paragraphStyle.setTextStyle(style);
    paragraphStyle.setMaxLines(1);
    auto builder { ParagraphBuilder::make(paragraphStyle, AKApp::Get()->fontCollection()) };

    if (!builder)
        return;

    AKAddText(*builder, style, emoji);
    auto paragraph { builder->Build() };
    paragraph->layout(1000.f);
    paragraph->paint(&canvas, cell.centerX() - paragraph->getMaxIntrinsicWidth() * 0.5f, cell.centerY() - paragraph->getHeight() * 0.5f);
}

/* --------------------------------------------- Row ---------------------------------------------- */

/// A line of the list. Seldom drawn: when it shows another one, or the one highlighted changes.
class AKEmojiPicker::Row final : public AKCanvas
{
public:
    Row(AKEmojiPicker &picker) noexcept : m_picker(picker) {}

    void show(size_t line) noexcept
    {
        m_line = line;
        redraw();
    }

protected:
    void draw(SkCanvas &c, const SkSize &size) override
    {
        if (m_line >= m_picker.m_lines.size())
            return setInvisible();

        const Line &line { m_picker.m_lines[m_line] };

        if (line.count == 0)
        {
            const SkFont font { AKDraw::Font(11.f, 600) };
            AKDraw::DrawText(c, m_picker.m_sections[line.section].title, 6.f, size.height() - 9.f, font, AKTheme::SecondaryLabel.resolve(colorScheme()));
            return;
        }

        for (size_t i = 0; i < line.count; i++)
        {
            const SkRect cell { SkRect::MakeXYWH(SkScalar(i) * CellSize, 0.f, CellSize, CellSize) };

            if (line.first + i == m_picker.m_selected)
                AKDraw::FillRRect(c, cell.makeInset(1.f, 1.f), HighlightRadius, AKTheme::ControlHoverFill.resolve(colorScheme()));

            DrawEmoji(c, AKEmojiCatalog::Get().text(*m_picker.m_items[line.first + i]), cell);
        }
    }

    void pointerMoveEvent(const CZPointerMoveEvent &e) override
    {
        AKCanvas::pointerMoveEvent(e);
        m_picker.hover(itemAt(pointerPos()));
    }

    void pointerEnterEvent(const CZPointerEnterEvent &e) override
    {
        AKCanvas::pointerEnterEvent(e);
        m_picker.hover(itemAt(pointerPos()));
    }

    void pointerLeaveEvent(const CZPointerLeaveEvent &e) override
    {
        AKCanvas::pointerLeaveEvent(e);
        m_picker.m_hold.stop();
        m_picker.m_pressed = None;

        if (AKApp::Get()->pointer().pos() == m_picker.m_restingPointer)
            return;

        if (!m_picker.m_tones && m_line < m_picker.m_lines.size() && m_picker.m_selected != None && m_picker.lineOf(m_picker.m_selected) == m_line)
            m_picker.select(None, false);
    }

    void pointerButtonEvent(const CZPointerButtonEvent &e) override
    {
        AKCanvas::pointerButtonEvent(e);

        if (e.button != BTN_LEFT && e.button != BTN_RIGHT)
            return;

        const size_t item { itemAt(pointerPos()) };
        e.accept();

        if (e.pressed)
        {
            // The press that closes the tones does nothing else
            if (m_picker.m_tones)
                return m_picker.hideTones();

            if (item == None)
                return;

            m_picker.select(item, false);

            if (e.button == BTN_RIGHT)
                return m_picker.showTones(item);

            m_picker.m_pressed = item;

            if (!m_picker.m_items[item]->tones.empty())
                m_picker.m_hold.start(HoldMs);

            return;
        }

        if (e.button != BTN_LEFT)
            return;

        const size_t pressed { m_picker.m_pressed };
        m_picker.m_hold.stop();
        m_picker.m_pressed = None;

        if (pressed != None && pressed == item)
            m_picker.pick(item);
    }

private:
    size_t itemAt(const SkPoint &pos) const noexcept
    {
        if (m_line >= m_picker.m_lines.size() || pos.x() < 0.f || pos.y() < 0.f || pos.y() >= CellSize)
            return None;

        const Line &line { m_picker.m_lines[m_line] };
        const size_t column { size_t(pos.x() / CellSize) };
        return column < line.count ? line.first + column : None;
    }

    AKEmojiPicker &m_picker;
    size_t m_line { None };
};

/* ------------------------------------------- Skin tones ----------------------------------------- */

/// An emoji without a skin tone and with each one, over the list.
class AKEmojiPicker::ToneBubble final : public AKRoundSolidColor
{
public:
    ToneBubble(AKEmojiPicker &picker, size_t item) noexcept :
        AKRoundSolidColor(AKTheme::WindowBackground, CZBorderRadius::Make(9), &picker),
        item(item), m_cells(*this, picker)
    {
        setStrokeWidth(1);
        setStrokeColor(AKTheme::OpaqueSeparator);
        layout().setPositionType(YGPositionTypeAbsolute);
        layout().setWidth(Width);
        layout().setHeight(Height);
        m_cells.layout().setPositionType(YGPositionTypeAbsolute);
        m_cells.layout().setPosition(YGEdgeLeft, BubblePadding);
        m_cells.layout().setPosition(YGEdgeTop, BubblePadding);
        m_cells.layout().setWidth(Count * CellSize);
        m_cells.layout().setHeight(CellSize);
        selected = AKEmojiCatalog::Get().tone(*picker.m_items[item]);
    }

    static constexpr int Count { AKEmojiCatalog::Tones + 1 };
    static constexpr SkScalar Width { Count * CellSize + 2.f * BubblePadding };
    static constexpr SkScalar Height { CellSize + 2.f * BubblePadding };

    void select(int tone) noexcept
    {
        tone = std::clamp(tone, 0, Count - 1);

        if (tone == selected)
            return;

        selected = tone;
        m_cells.redraw();
    }

    const size_t item;
    int selected { 0 };

private:
    class Cells final : public AKCanvas
    {
    public:
        Cells(ToneBubble &bubble, AKEmojiPicker &picker) noexcept : AKCanvas(&bubble), m_bubble(bubble), m_picker(picker) {}

    protected:
        void draw(SkCanvas &c, const SkSize &) override
        {
            for (int i = 0; i < Count; i++)
            {
                const SkRect cell { SkRect::MakeXYWH(SkScalar(i) * CellSize, 0.f, CellSize, CellSize) };

                if (i == m_bubble.selected)
                    AKDraw::FillRRect(c, cell.makeInset(1.f, 1.f), HighlightRadius, AKTheme::ControlHoverFill.resolve(colorScheme()));

                DrawEmoji(c, AKEmojiCatalog::Text(*m_picker.m_items[m_bubble.item], i), cell);
            }
        }

        void pointerMoveEvent(const CZPointerMoveEvent &e) override
        {
            AKCanvas::pointerMoveEvent(e);
            m_bubble.select(int(pointerPos().x() / CellSize));
        }

        void pointerButtonEvent(const CZPointerButtonEvent &e) override
        {
            AKCanvas::pointerButtonEvent(e);
            e.accept();

            if (e.button != BTN_LEFT)
                return;

            if (e.pressed)
                m_down = true;
            else if (m_down)
            {
                m_down = false;
                m_bubble.select(int(pointerPos().x() / CellSize));
                m_picker.pick(m_bubble.item); // Hides the bubble (and destroys this)
            }
        }

    private:
        ToneBubble &m_bubble;
        AKEmojiPicker &m_picker;
        bool m_down { false };
    };

    Cells m_cells;
};

/* -------------------------------------------- Picker -------------------------------------------- */

static const char *IconOf(std::string_view category) noexcept
{
    static constexpr std::pair<std::string_view, const char*> icons[]
    {
        { "Smileys & People", "mood" },
        { "Animals & Nature", "pets" },
        { "Food & Drink", "restaurant" },
        { "Activity", "sports_soccer" },
        { "Travel & Places", "directions_car" },
        { "Objects", "lightbulb" },
        { "Symbols", "emoji_symbols" },
        { "Flags", "flag" }
    };

    for (const auto &[title, icon] : icons)
        if (title == category)
            return icon;

    return "mood";
}

AKEmojiPicker::AKEmojiPicker(AKNode *parent) noexcept : AKContainer(YGFlexDirectionColumn, false, parent)
{
    constexpr SkScalar width { Columns * CellSize };
    layout().setWidth(width);
    layout().setGap(YGGutterRow, 6.f);
    layout().setFlexShrink(0.f);

    search.editor.setFocusArea(this);          // Clicks on the emojis don't take the keyboard from it
    search.editor.setContextMenuEnabled(false); // It's shown in a popup that may not be able to have one
    search.editor.keyFilter = [this](const CZKeyboardKeyEvent &e){ return navigate(e); };
    search.onTextChanged.subscribe(this, [this](const std::string &){ rebuild(); });

    list.layout().setHeight(ListHeight);
    list.layout().setFlexShrink(0.f);
    list.setRowHeight(CellSize);
    list.setBatchSize(1);
    list.setKeyboardScrolling(false);
    list.makeCell = [this]{ return std::make_unique<Row>(*this); };
    list.bindCell = [](AKNode &row, size_t line){ static_cast<Row&>(row).show(line); };
    list.onOffsetChanged.subscribe(this, [this]{
        hideTones();
        updateBar();
    });
    list.onContentBoundsChanged.subscribe(this, [this]{
        if (m_goTo == None)
            return;

        const size_t line { m_goTo };
        m_goTo = None;
        list.setOffsetY(-Int32(SkScalar(line) * CellSize));
    });

    empty.setPassive();
    empty.setFontSize(13.f);
    empty.setTextColor(AKTheme::SecondaryLabel);
    empty.layout().setPositionType(YGPositionTypeAbsolute);
    empty.layout().setPosition(YGEdgeTop, AKSearchField::Height + 6.f + ListHeight * 0.45f);
    empty.layout().setAlignSelf(YGAlignCenter);

    bar.layout().setJustifyContent(YGJustifySpaceBetween);
    bar.layout().setFlexShrink(0.f);

    const auto addButton { [this](const char *icon){
        auto &button { m_buttons.emplace_back(std::make_unique<AKIconButton>(icon, 24, &bar)) };
        button->onClick.subscribe(this, [this, b = button.get()](const CZPointerButtonEvent &){ goTo(b); });
    } };

    addButton("schedule");

    for (const auto &category : AKEmojiCatalog::Get().categories())
        addButton(IconOf(category.title));

    m_hold.setCallback([this](CZTimer*){
        const size_t item { m_pressed };
        m_pressed = None; // Releasing the button doesn't pick it
        showTones(item);
    });

    rebuild();
}

AKEmojiPicker::~AKEmojiPicker() noexcept
{
    m_tones.reset();
}

void AKEmojiPicker::reset() noexcept
{
    AKEmojiCatalog::Get().reload();
    m_hold.stop();
    m_pressed = None;

    // Rebuilt either way: the most used ones may be others
    if (search.text().empty())
        rebuild();
    else
        search.clear();

    search.editor.setKeyboardFocus(true);
}

void AKEmojiPicker::key(const CZKeyboardKeyEvent &event) noexcept
{
    CZCore::Get()->sendEvent(event, search.editor);
}

void AKEmojiPicker::addSection(std::string title, const std::vector<const AKEmojiCatalog::Emoji*> &emojis, AKIconButton *button) noexcept
{
    if (emojis.empty())
        return;

    const size_t section { m_sections.size() };
    m_sections.push_back({ std::move(title), m_lines.size(), button });

    if (!m_sections.back().title.empty())
        m_lines.push_back({ section, m_items.size(), 0 });

    for (size_t i = 0; i < emojis.size(); i += Columns)
        m_lines.push_back({ section, m_items.size() + i, std::min(Columns, emojis.size() - i) });

    m_items.insert(m_items.end(), emojis.begin(), emojis.end());
}

void AKEmojiPicker::rebuild() noexcept
{
    const auto &catalog { AKEmojiCatalog::Get() };
    const bool searching { search.text().find_first_not_of(' ') != std::string::npos };
    hideTones();
    ignorePointer();
    m_items.clear();
    m_lines.clear();
    m_sections.clear();
    m_goTo = None;

    if (searching)
        addSection("", catalog.search(search.text()), nullptr);
    else
    {
        addSection("Frequently Used", catalog.frequent(), m_buttons.front().get());

        for (size_t i = 0; i < catalog.categories().size(); i++)
            addSection(std::string(catalog.categories()[i].title), catalog.categories()[i].emojis, m_buttons[i + 1].get());

        m_buttons.front()->setEnabled(!m_sections.empty() && m_sections.front().button == m_buttons.front().get());
    }

    // Searching, Enter picks the best one
    m_selected = searching && !m_items.empty() ? 0 : None;
    empty.setVisible(m_items.empty());
    list.setItemCount(m_lines.size());
    list.reloadItems();
    list.setOffsetY(0);
    updateBar();
}

void AKEmojiPicker::goTo(AKIconButton *button) noexcept
{
    const bool searching { !search.text().empty() };

    if (searching)
        search.clear(); // Rebuilds the list

    for (const Section &section : m_sections)
        if (section.button == button)
        {
            // Its content isn't laid out yet: once it is
            if (searching)
            {
                m_goTo = section.line;
                list.repaint();
            }
            else
                list.setOffsetY(-Int32(SkScalar(section.line) * CellSize));
        }
}

void AKEmojiPicker::updateBar() noexcept
{
    // The section of the first line in view
    const AKIconButton *current { nullptr };

    if (!m_lines.empty())
    {
        const size_t line { size_t(std::max(0.f, -list.offsetY() + CellSize * 0.5f) / CellSize) };
        current = m_sections[m_lines[std::min(line, m_lines.size() - 1)].section].button;
    }

    for (auto &button : m_buttons)
        button->setIconColor(button.get() == current ? AKTheme::ControlAccent : AKTheme::SecondaryLabel);
}

size_t AKEmojiPicker::lineOf(size_t item) const noexcept
{
    for (size_t i = 0; i < m_lines.size(); i++)
        if (item >= m_lines[i].first && item < m_lines[i].first + m_lines[i].count)
            return i;

    return None;
}

void AKEmojiPicker::select(size_t item, bool reveal) noexcept
{
    if (item != m_selected)
    {
        const size_t before { m_selected == None ? None : lineOf(m_selected) }, now { item == None ? None : lineOf(item) };
        m_selected = item;

        for (const size_t line : { before, now })
            if (line != None)
                list.reloadItem(line);
    }

    if (reveal && item != None)
    {
        const size_t line { lineOf(item) };

        // With the title above it, if it has one
        if (line > 0 && m_lines[line - 1].count == 0)
            list.scrollToItem(line - 1);

        list.scrollToItem(line);
    }
}

void AKEmojiPicker::hover(size_t item) noexcept
{
    // The list moved or changed under it: the user didn't point at it
    if (m_tones || AKApp::Get()->pointer().pos() == m_restingPointer)
        return;

    m_restingPointer = { -1.f, -1.f };
    select(item, false);
}

void AKEmojiPicker::ignorePointer() noexcept
{
    m_restingPointer = AKApp::Get()->pointer().pos();
}

bool AKEmojiPicker::move(int columns, int lines) noexcept
{
    if (m_items.empty())
        return true;

    if (m_selected == None)
    {
        // Left and right move the caret of the field until one is selected
        if (lines > 0)
            select(m_lines[size_t(std::max(0.f, -list.offsetY()) / CellSize)].first, true);

        return lines != 0;
    }

    if (columns != 0)
    {
        const Int64 item { std::clamp<Int64>(Int64(m_selected) + columns, 0, Int64(m_items.size()) - 1) };
        select(size_t(item), true);
        return true;
    }

    const size_t from { lineOf(m_selected) }, column { m_selected - m_lines[from].first };

    for (Int64 line = Int64(from) + lines; line >= 0 && line < Int64(m_lines.size()); line += lines)
        if (const Line &to { m_lines[size_t(line)] }; to.count > 0)
        {
            select(to.first + std::min(column, to.count - 1), true);
            break;
        }

    return true;
}

bool AKEmojiPicker::navigate(const CZKeyboardKeyEvent &e) noexcept
{
    const bool ctrl { CZKeymap::CtrlHeld() }, super { CZKeymap::SuperHeld() };

    // The shortcut that shows it hides it too
    if (e.symbol == XKB_KEY_Escape || (e.code == KEY_SPACE && ctrl && super))
    {
        if (m_tones && e.symbol == XKB_KEY_Escape)
            hideTones();
        else if (!e.isRepeat)
            onDone.notify();

        return true;
    }

    if (e.symbol == XKB_KEY_Return || e.symbol == XKB_KEY_KP_Enter)
    {
        if (m_selected != None && !e.isRepeat)
        {
            CZWeak<AKEmojiPicker> ref { this };
            pick(m_selected);

            if (ref)
                ref->onDone.notify();
        }

        return true;
    }

    int columns { 0 }, lines { 0 };

    switch (e.symbol)
    {
    case XKB_KEY_Left: case XKB_KEY_KP_Left: columns = -1; break;
    case XKB_KEY_Right: case XKB_KEY_KP_Right: columns = 1; break;
    case XKB_KEY_Up: case XKB_KEY_KP_Up: lines = -1; break;
    case XKB_KEY_Down: case XKB_KEY_KP_Down: lines = 1; break;
    default: break;
    }

    if ((columns == 0 && lines == 0) || ctrl || super || CZKeymap::ShiftHeld() || CZKeymap::AltHeld())
        return false;

    if (m_tones && columns != 0)
    {
        m_tones->select(m_tones->selected + columns);
        return true;
    }

    hideTones();
    ignorePointer();
    return move(columns, lines);
}

void AKEmojiPicker::pick(size_t item) noexcept
{
    if (item >= m_items.size())
        return;

    auto &catalog { AKEmojiCatalog::Get() };
    const auto &emoji { *m_items[item] };

    if (m_tones && m_tones->item == item)
    {
        const int tone { m_tones->selected };
        hideTones();
        catalog.setTone(emoji, tone);
        list.reloadItem(lineOf(item));
    }

    catalog.used(emoji);
    onPicked.notify(catalog.text(emoji)); // Last: it may destroy the picker
}

void AKEmojiPicker::showTones(size_t item) noexcept
{
    if (item >= m_items.size() || m_items[item]->tones.empty())
        return;

    hideTones();
    select(item, false);
    const size_t line { lineOf(item) }, column { item - m_lines[line].first };

    // Over the emoji, or under it if there's no room, always inside the picker
    const SkScalar x { (SkScalar(column) + 0.5f) * CellSize - ToneBubble::Width * 0.5f };
    const SkScalar top { AKSearchField::Height + 6.f + SkScalar(line) * CellSize + list.offsetY() };
    const SkScalar above { top - ToneBubble::Height - 2.f };
    m_tones = std::make_unique<ToneBubble>(*this, item);
    m_tones->layout().setPosition(YGEdgeLeft, std::round(std::clamp(x, 0.f, Columns * CellSize - ToneBubble::Width)));
    m_tones->layout().setPosition(YGEdgeTop, std::round(above >= 0.f ? above : top + CellSize + 2.f));
}

void AKEmojiPicker::hideTones() noexcept
{
    m_tones.reset();
}
