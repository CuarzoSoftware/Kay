#include <CZ/AK/Nodes/AKCoreTextEditor.h>
#include <CZ/AK/Events/AKBakeEvent.h>
#include <CZ/AK/AKClipboard.h>
#include <CZ/AK/AKScene.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/AK/AKEmoji.h>
#include <CZ/AK/AKApp.h>
#include <CZ/AK/Nodes/AKScroll.h>
#include <CZ/Core/CZMouseSettings.h>
#include <CZ/Core/CZKeymap.h>
#include <CZ/Core/CZTime.h>
#include <CZ/Core/CZWeak.h>
#include <CZ/Core/Events/CZKeyboardKeyEvent.h>
#include <CZ/Core/Events/CZKeyboardEnterEvent.h>
#include <CZ/Core/Events/CZKeyboardLeaveEvent.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <CZ/Core/Events/CZPointerMoveEvent.h>
#include <CZ/Core/Events/CZLayoutEvent.h>
#include <CZ/Ream/RPass.h>
#include <CZ/Ream/RSurface.h>
#include <CZ/skia/core/SkCanvas.h>
#include <CZ/skia/modules/skparagraph/include/ParagraphBuilder.h>
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include <algorithm>
#include <cmath>

using namespace CZ;
using namespace skia::textlayout;

static constexpr UInt32 BlinkMs { 530 };
static constexpr SkScalar MultiClickDistance { 4.f };
static constexpr size_t UndoLimit { 100 };
static constexpr UInt32 AutoScrollMs { 16 };

// Rich text
static constexpr SkScalar IndentStep { 26.f };
static constexpr SkScalar QuoteStep { 12.f };
static constexpr SkScalar MarkerWidth { 60.f };
static constexpr SkScalar MarkerGap { 7.f };
static const CZAdaptiveColor UnfocusedSelection { 0x40808080, 0x50808080 };

static bool IsContinuationByte(char c) noexcept { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }

static size_t UTF8Length(char c) noexcept
{
    const auto b { static_cast<unsigned char>(c) };
    if (b < 0x80) return 1;
    if ((b & 0xE0) == 0xC0) return 2;
    if ((b & 0xF0) == 0xE0) return 3;
    if ((b & 0xF8) == 0xF0) return 4;
    return 1; // Invalid: one byte (Skia shows it as U+FFFD)
}

// Word characters (for Ctrl+arrows / Ctrl+Backspace): letters, digits and anything non-ASCII.
static bool IsWordByte(char c) noexcept
{
    const auto b { static_cast<unsigned char>(c) };
    return b >= 0x80 || std::isalnum(b) || b == '_';
}

AKCoreTextEditor::AKCoreTextEditor(const std::string &text, AKNode *parent) noexcept :
    AKBakeable(parent),
    m_style(theme()->DefaultTextStyle),
    m_textColor(AKTheme::Text),
    m_selectionColor({ 0x4D0088FF, 0x660091FF }),
    m_caretNode(AKTheme::Text, this)
{
    setCursor(CZCursorShape::Text);
    userCaps.add(UCTouchScroll);
    setKeyboardFocusable(true);

    m_caretNode.setPassive();
    m_caretNode.layout().setPositionType(YGPositionTypeAbsolute);
    m_caretNode.setVisible(false);

    m_blink.setCallback([this](CZTimer *timer) {
        m_caretNode.setOpacity(m_caretNode.opacity() > 0.5f ? 0.f : 1.f);
        timer->start(BlinkMs);
    });

    m_autoScroll.setCallback([this](CZTimer*) { autoScroll(); });

    // The text color and the selection highlight follow the color scheme
    onColorSchemeChanged.subscribe(this, [this](CZColorScheme) {
        m_caretNode.setColor(m_textColor);
        relayout();
    });

    // Focus is dropped when a press lands outside (see eventFilter())
    if (auto app { AKApp::Get() })
        app->installEventFilter(this);

    m_text = text;
    m_anchor = m_caret = m_text.size();
    updateMaps();
    relayout();
}

AKCoreTextEditor::~AKCoreTextEditor() noexcept
{
    if (auto app { AKApp::Get() })
        app->removeEventFilter(this);
}

/* ------------------------------------------- Text ------------------------------------------- */

bool AKCoreTextEditor::setText(const std::string &text) noexcept
{
    if (m_text == text)
        return false;

    endComposition();
    AKRichText plain;
    plain.text = text;
    plain.normalize();
    m_text = text;
    m_runs = std::move(plain.runs);
    m_lines = std::move(plain.lines);
    m_typing.reset();
    m_anchor = m_caret = m_text.size();
    m_undo.clear();
    m_redo.clear();
    m_lastEditTyping = false;
    updateMaps();
    relayout();
    onTextChanged.notify();
    onSelectionChanged.notify();
    return true;
}

/* ----------------------------------------- Rich text ----------------------------------------- */

void AKCoreTextEditor::setRich(bool rich) noexcept
{
    if (m_rich == rich)
        return;

    m_rich = rich;
    AKRichText plain;
    plain.text = m_text;
    plain.normalize();
    m_runs = std::move(plain.runs);
    m_lines = std::move(plain.lines);
    m_typing.reset();
    m_undo.clear();
    m_redo.clear();
    relayout();
}

void AKCoreTextEditor::setRichText(AKRichText text) noexcept
{
    if (!m_rich)
    {
        setText(text.text);
        return;
    }

    endComposition();
    text.normalize();
    m_text = std::move(text.text);
    m_runs = std::move(text.runs);
    m_lines = std::move(text.lines);
    m_typing.reset();
    m_anchor = m_caret = m_text.size();
    m_undo.clear();
    m_redo.clear();
    m_lastEditTyping = false;
    edited();
}

AKRichText AKCoreTextEditor::richText(size_t from, size_t to) const noexcept
{
    from = snap(from);
    to = snap(std::max(from, to));
    AKRichText out;
    out.text = m_text.substr(from, to - from);

    if (m_rich)
    {
        size_t at { 0 };

        for (const auto &run : m_runs)
        {
            const size_t a { std::max(at, from) }, b { std::min(at + run.length, to) };

            if (a < b)
                out.runs.push_back({ b - a, run.style });

            at += run.length;
        }

        out.lines.assign(m_lines.begin() + long(lineAt(from)), m_lines.begin() + long(lineAt(to)) + 1);
    }

    out.normalize();
    return out;
}

void AKCoreTextEditor::insertRichText(AKRichText text) noexcept
{
    if (!m_rich)
        return insert(text.text);

    text.normalize();
    endComposition();
    replace(selectionStart(), selectionEnd(), text.text, false, &text);
}

void AKCoreTextEditor::insertPicture(std::shared_ptr<const AKTextPicture> picture) noexcept
{
    if (!m_rich || !picture || !picture->image)
        return;

    AKRichText text;
    text.lines = { currentLineStyle() };
    AKCharStyle style { typingStyle(selectionStart()) };
    style.picture = std::move(picture);
    text.add(AKRichText::Object, style);
    insertRichText(std::move(text));
}

size_t AKCoreTextEditor::lineAt(size_t pos) const noexcept
{
    return size_t(std::count(m_text.begin(), m_text.begin() + long(std::min(pos, m_text.size())), '\n'));
}

// The run that starts at pos, splitting the one it was in
size_t AKCoreTextEditor::splitRun(size_t pos) noexcept
{
    size_t at { 0 };

    for (size_t i = 0; i < m_runs.size(); i++)
    {
        if (at == pos)
            return i;

        if (pos < at + m_runs[i].length)
        {
            AKRichText::Run rest { at + m_runs[i].length - pos, m_runs[i].style };
            m_runs[i].length = pos - at;
            m_runs.insert(m_runs.begin() + long(i) + 1, std::move(rest));
            return i + 1;
        }

        at += m_runs[i].length;
    }

    return m_runs.size();
}

void AKCoreTextEditor::mergeRuns() noexcept
{
    std::vector<AKRichText::Run> merged;

    for (auto &run : m_runs)
        if (run.length > 0)
        {
            if (!merged.empty() && merged.back().style == run.style)
                merged.back().length += run.length;
            else
                merged.push_back(std::move(run));
        }

    m_runs = std::move(merged);
}

AKCharStyle AKCoreTextEditor::styleAt(size_t pos) const noexcept
{
    size_t at { 0 };

    for (const auto &run : m_runs)
        if (pos < (at += run.length))
            return run.style;

    return m_runs.empty() ? AKCharStyle() : m_runs.back().style;
}

// Of text typed at pos: as what's before it, or after it at the start of a line
AKCharStyle AKCoreTextEditor::typingStyle(size_t pos) const noexcept
{
    if (m_typing)
        return *m_typing;

    if (m_text.empty())
        return {};

    const bool start { pos == 0 || m_text[pos - 1] == '\n' }, end { pos >= m_text.size() || m_text[pos] == '\n' };
    AKCharStyle style { styleAt(start && !end ? pos : pos > 0 ? pos - 1 : 0) };

    // Links don't grow when something is typed next to them
    if (!style.link.empty() && (start || end || styleAt(pos).link != style.link))
    {
        style.link.clear();
    }

    style.picture.reset();
    return style;
}

AKCharStyle AKCoreTextEditor::currentStyle() const noexcept
{
    return hasSelection() ? styleAt(selectionStart()) : typingStyle(m_caret);
}

AKLineStyle AKCoreTextEditor::currentLineStyle() const noexcept
{
    const size_t line { lineAt(selectionStart()) };
    return line < m_lines.size() ? m_lines[line] : AKLineStyle();
}

bool AKCoreTextEditor::hasStyle(bool AKCharStyle::*which) const noexcept
{
    if (!hasSelection())
        return typingStyle(m_caret).*which;

    size_t at { 0 };

    for (const auto &run : m_runs)
    {
        if (at < selectionEnd() && at + run.length > selectionStart() && !(run.style.*which))
            return false;

        at += run.length;
    }

    return m_rich;
}

void AKCoreTextEditor::toggleStyle(bool AKCharStyle::*which) noexcept
{
    applyStyle([which, on { !hasStyle(which) }](AKCharStyle &style){ style.*which = on; });
}

void AKCoreTextEditor::applyStyle(const std::function<void(AKCharStyle &)> &change) noexcept
{
    if (!m_rich)
        return;

    if (!hasSelection())
    {
        AKCharStyle style { typingStyle(m_caret) };
        change(style);
        m_typing = std::move(style);
        relayout(true); // An empty line is as high as what will be in it
        restartBlink();
        onSelectionChanged.notify();
        return;
    }

    pushUndo();
    const size_t first { splitRun(selectionStart()) }, last { splitRun(selectionEnd()) };

    for (size_t i = first; i < last; i++)
        change(m_runs[i].style);

    mergeRuns();
    edited();
}

void AKCoreTextEditor::applyLineStyle(const std::function<void(AKLineStyle &)> &change) noexcept
{
    if (!m_rich)
        return;

    pushUndo();
    const size_t first { lineAt(selectionStart()) };
    size_t last { lineAt(selectionEnd()) };

    // Selected up to the start of a line: not that one
    if (last > first && m_text[selectionEnd() - 1] == '\n')
        last--;

    for (size_t i = first; i <= last && i < m_lines.size(); i++)
    {
        change(m_lines[i]);
        m_lines[i].indent = std::min(m_lines[i].indent, AKLineStyle::MaxLevel);
        m_lines[i].quote = std::min(m_lines[i].quote, AKLineStyle::MaxLevel);
    }

    edited();
}

// The text or its styles changed
void AKCoreTextEditor::edited() noexcept
{
    updateMaps();
    relayout(true);
    restartBlink();
    onTextChanged.notify();
    onSelectionChanged.notify();
}

/* ------------------------------------------- Style ------------------------------------------- */

void AKCoreTextEditor::setTextStyle(const TextStyle &style) noexcept
{
    m_style = style;
    relayout();
}

void AKCoreTextEditor::setFontSize(SkScalar size) noexcept
{
    if (m_style.getFontSize() == size)
        return;

    m_style.setFontSize(size);
    relayout();
}

void AKCoreTextEditor::setFontStyle(SkFontStyle style) noexcept
{
    if (m_style.getFontStyle() == style)
        return;

    m_style.setFontStyle(style);
    relayout();
}

void AKCoreTextEditor::setTextColor(CZAdaptiveColor color) noexcept
{
    if (m_textColor == color)
        return;

    m_textColor = color;
    m_caretNode.setColor(color);
    relayout();
}

void AKCoreTextEditor::setSelectionColor(CZAdaptiveColor color) noexcept
{
    if (m_selectionColor == color)
        return;

    m_selectionColor = color;
    repaint(CHSelection);
}

void AKCoreTextEditor::setTextAlign(TextAlign align) noexcept
{
    if (m_align == align)
        return;

    m_align = align;
    relayout();
}

void AKCoreTextEditor::setWrapWidth(SkScalar width) noexcept
{
    width = std::max(0.f, width);

    if (m_wrapWidth == width)
        return;

    m_wrapWidth = width;
    relayout();
}

void AKCoreTextEditor::setMaxLines(size_t lines) noexcept
{
    if (m_maxLines == lines)
        return;

    m_maxLines = lines;
    relayout();
}

/* ----------------------------------------- Behavior ----------------------------------------- */

void AKCoreTextEditor::setSelectable(bool selectable) noexcept
{
    m_selectable = selectable;
    // An I-beam over selectable text, the arrow otherwise (nullopt would hide the cursor)
    setCursor(this->selectable() ? CZCursorShape::Text : CZCursorShape::Default);

    if (!this->selectable())
        setCaret(m_caret);
}

void AKCoreTextEditor::setEditable(bool editable) noexcept
{
    if (m_editable == editable)
        return;

    m_editable = editable;
    setSelectable(m_selectable);
    relayout(); // maxLines only applies while not editing
}

bool AKCoreTextEditor::editing() const noexcept
{
    return m_editable && hasKeyboardFocus();
}

/* ----------------------------------------- Selection ----------------------------------------- */

void AKCoreTextEditor::setSelection(size_t anchor, size_t caret) noexcept
{
    anchor = snap(anchor);
    caret = snap(caret);

    if (anchor == m_anchor && caret == m_caret)
        return;

    endComposition();

    m_anchor = anchor;
    m_caret = caret;

    if (m_typing)
    {
        m_typing.reset();
        relayout(true);
    }

    repaint(CHSelection);
    updateCaret();
    restartBlink();
    onSelectionChanged.notify();
}

std::string AKCoreTextEditor::selectedText() const noexcept
{
    return m_text.substr(selectionStart(), selectionEnd() - selectionStart());
}

/* ------------------------------------------ Editing ------------------------------------------ */

void AKCoreTextEditor::insert(const std::string &text) noexcept
{
    std::string clean { text };

    if (!m_multiline)
    {
        std::replace(clean.begin(), clean.end(), '\n', ' ');
        std::erase(clean, '\r');
    }

    // Typing one character at a time is undone as a whole
    endComposition();
    replace(selectionStart(), selectionEnd(), clean, clean.size() <= 4 && clean != " ");
}

void AKCoreTextEditor::setPasswordMode(bool enabled) noexcept
{
    if (m_password == enabled)
        return;

    m_password = enabled;
    updateMaps();
    relayout();
}

bool AKCoreTextEditor::copy(const CZInputEvent &triggeringEvent) noexcept
{
    auto *clipboard { AKApp::Get()->clipboard() };

    if (!clipboard || !hasSelection() || m_password)
        return false;

    clipboard->setText(selectedText(), triggeringEvent);
    return true;
}

bool AKCoreTextEditor::cut(const CZInputEvent &triggeringEvent) noexcept
{
    if (m_password)
        return false;

    if (!m_editable || !copy(triggeringEvent))
        return false;

    replace(selectionStart(), selectionEnd(), "", false);
    return true;
}

void AKCoreTextEditor::paste() noexcept
{
    auto *clipboard { AKApp::Get()->clipboard() };

    if (!m_editable || !clipboard)
        return;

    clipboard->requestText([self = CZWeak<AKCoreTextEditor>(this)](std::optional<std::string> text) {
        if (self && self->m_editable && text && !text->empty())
        {
            self->m_lastEditTyping = false;
            self->insert(*text);
            self->m_lastEditTyping = false;
        }
    });
}

AKCoreTextEditor::UndoState AKCoreTextEditor::undoState() const noexcept
{
    return { m_text, m_anchor, m_caret, m_runs, m_lines };
}

void AKCoreTextEditor::pushUndo() noexcept
{
    m_undo.push_back(undoState());

    if (m_undo.size() > UndoLimit)
        m_undo.erase(m_undo.begin());

    m_redo.clear();
    m_lastEditTyping = false;
}

void AKCoreTextEditor::restore(UndoState &&state) noexcept
{
    endComposition();
    m_lastEditTyping = false;
    m_text = std::move(state.text);
    m_runs = std::move(state.runs);
    m_lines = std::move(state.lines);
    m_anchor = state.anchor;
    m_caret = state.caret;
    m_typing.reset();
    edited();
}

bool AKCoreTextEditor::undo() noexcept
{
    if (m_undo.empty())
        return false;

    m_redo.push_back(undoState());
    UndoState state { std::move(m_undo.back()) };
    m_undo.pop_back();
    restore(std::move(state));
    return true;
}

bool AKCoreTextEditor::redo() noexcept
{
    if (m_redo.empty())
        return false;

    m_undo.push_back(undoState());
    UndoState state { std::move(m_redo.back()) };
    m_redo.pop_back();
    restore(std::move(state));
    return true;
}

void AKCoreTextEditor::replace(size_t from, size_t to, const std::string &with, bool typing, const AKRichText *styled) noexcept
{
    from = snap(from);
    to = snap(std::max(from, to));

    if (from == to && with.empty())
        return;

    endComposition();

    if (!(typing && m_lastEditTyping))
        pushUndo();

    m_redo.clear();
    m_lastEditTyping = typing;
    splice(from, to, with, styled);
    edited();
}

void AKCoreTextEditor::splice(size_t from, size_t to, const std::string &with, const AKRichText *styled) noexcept
{
    if (m_rich)
    {
        // Replaced text keeps the style it had, also if it's typed later
        AKCharStyle style { m_typing || from == to ? typingStyle(from) : styleAt(from) };
        style.picture.reset();

        if (from != to)
            style.link.clear();

        const size_t firstLine { lineAt(from) }, lastLine { lineAt(to) };
        const bool lineStart { from == 0 || m_text[from - 1] == '\n' };
        const bool empty { lineStart && (from == m_text.size() || m_text[from] == '\n') };
        AKLineStyle line { m_lines[firstLine] };

        // Whole lines removed: what's left is as it was
        if (with.empty() && lineStart && lastLine > firstLine)
            line = m_lines[lastLine];

        const size_t breaks { size_t(std::count(with.begin(), with.end(), '\n')) };
        std::vector<AKLineStyle> lines(breaks + 1, line);

        if (styled)
            for (size_t i = empty || (lineStart && breaks > 0) ? 0 : 1; i < lines.size() && i < styled->lines.size(); i++)
                lines[i] = styled->lines[i];

        m_lines.erase(m_lines.begin() + long(firstLine), m_lines.begin() + long(lastLine) + 1);
        m_lines.insert(m_lines.begin() + long(firstLine), lines.begin(), lines.end());

        const size_t first { splitRun(from) }, last { splitRun(to) };
        m_runs.erase(m_runs.begin() + long(first), m_runs.begin() + long(last));

        if (styled)
            m_runs.insert(m_runs.begin() + long(first), styled->runs.begin(), styled->runs.end());
        else if (!with.empty())
            m_runs.insert(m_runs.begin() + long(first), { with.size(), style });

        mergeRuns();

        if (with.empty())
            m_typing = std::move(style);
        else
            m_typing.reset();
    }

    m_text.replace(from, to - from, with);
    m_anchor = m_caret = from + with.size();
    m_preferredX = -1.f;
}

void AKCoreTextEditor::endComposition() noexcept
{
    if (!composing())
        return;

    // The text stays, without the underline. The selection showed the part being chosen: typing doesn't replace it
    if (hasSelection())
        m_anchor = m_caret = m_composeEnd;

    m_composeStart = m_composeEnd = 0;
    m_composeCaretHidden = false;
    repaint(CHText);
    repaint(CHSelection);

    if (editing())
        m_compositionsEnded++;
}

void AKCoreTextEditor::applyInput(const InputEdit &edit) noexcept
{
    const auto clean = [this](std::string text)
    {
        if (!m_multiline)
        {
            std::replace(text.begin(), text.end(), '\n', ' ');
            std::erase(text, '\r');
        }

        return text;
    };

    const bool wasComposing { composing() };

    if (!editing() || (!wasComposing && edit.commit.empty() && edit.preedit.empty() && !edit.deleteBefore && !edit.deleteAfter))
        return;

    const std::string commit { clean(edit.commit) }, preedit { clean(edit.preedit) };

    // Undone as a whole: up to the text before the composition
    if (!wasComposing)
    {
        const bool typing { preedit.empty() && !edit.deleteBefore && !edit.deleteAfter && commit.size() <= 4 && commit != " " };

        if (!(typing && m_lastEditTyping))
            pushUndo();

        m_redo.clear();
        m_lastEditTyping = typing;
    }

    const auto change = [this](size_t from, size_t to, const std::string &with)
    {
        if (from == to && with.empty())
            return;

        splice(from, to, with);
        updateMaps();
    };

    if (wasComposing)
    {
        const size_t from { m_composeStart }, to { m_composeEnd };
        m_composeStart = m_composeEnd = 0;
        change(from, to, {});
    }

    m_composeCaretHidden = false;

    if (edit.deleteBefore || edit.deleteAfter)
    {
        // The selection isn't part of it
        const size_t start { selectionStart() }, end { selectionEnd() };
        const size_t after { snap(end + std::min(edit.deleteAfter, m_text.size() - end)) };
        const size_t before { snap(start - std::min(edit.deleteBefore, start)) };
        change(end, after, {});
        change(before, start, {});
        m_anchor = before;
        m_caret = before + (end - start);
    }

    if (!commit.empty() || (!preedit.empty() && hasSelection()))
        change(selectionStart(), selectionEnd(), commit);

    if (!preedit.empty())
    {
        const size_t start { m_caret };
        change(start, start, preedit);
        m_composeStart = start;
        m_composeEnd = start + preedit.size();
        m_composeCaretHidden = edit.preeditBegin < 0 && edit.preeditEnd < 0;

        if (!m_composeCaretHidden)
        {
            const auto inside = [&](Int32 pos){ return snap(start + std::min(size_t(std::max(pos, 0)), preedit.size())); };
            m_anchor = inside(edit.preeditBegin);
            m_caret = inside(edit.preeditEnd);
        }
    }
    else if (wasComposing && !m_undo.empty() && m_undo.back().text == m_text)
        m_undo.pop_back(); // Cancelled: there's nothing to undo

    edited();
}

AKCoreTextEditor::InputContext AKCoreTextEditor::inputContext(size_t maxSize) const noexcept
{
    InputContext c;
    size_t caret { m_caret }, anchor { m_anchor };
    std::string rest;
    const std::string *text { &m_text };

    if (composing())
    {
        rest = m_text.substr(0, m_composeStart) + m_text.substr(m_composeEnd);
        text = &rest;
        caret = anchor = m_composeStart;
    }

    const auto boundary = [&](size_t pos){ return pos >= text->size() || (UInt8((*text)[pos]) & 0xC0) != 0x80; };
    size_t from { std::min(caret, anchor) }, to { std::max(caret, anchor) };

    // The caret at least, if the selection doesn't fit
    if (to - from > maxSize)
        from = to = caret;

    const size_t around { (maxSize - (to - from)) / 2 };
    from -= std::min(from, around);
    to += std::min(text->size() - to, around);

    while (!boundary(from))
        from++;

    while (!boundary(to))
        to--;

    c.text = text->substr(from, to - from);
    c.caret = caret - from;
    c.anchor = std::clamp(anchor, from, to) - from;
    return c;
}

void AKCoreTextEditor::moveCaret(size_t pos, bool extend) noexcept
{
    m_lastEditTyping = false;
    setSelection(extend ? m_anchor : pos, pos);
}

void AKCoreTextEditor::eraseTo(size_t pos) noexcept
{
    if (hasSelection())
        replace(selectionStart(), selectionEnd(), "", false);
    else
        replace(std::min(pos, m_caret), std::max(pos, m_caret), "", false);
}

/* ----------------------------------------- Geometry ----------------------------------------- */

const AKCoreTextEditor::Block &AKCoreTextEditor::blockAt(size_t pos) const noexcept
{
    // The last one that starts at or before it
    const auto it { std::upper_bound(m_blocks.begin(), m_blocks.end(), pos, [](size_t pos, const Block &b){ return pos < b.start; }) };
    return it == m_blocks.begin() ? *it : *std::prev(it);
}

size_t AKCoreTextEditor::positionAt(SkPoint pos) const noexcept
{
    if (m_blocks.empty() || m_text.empty())
        return 0;

    const auto it { std::upper_bound(m_blocks.begin(), m_blocks.end(), pos.y(), [](SkScalar y, const Block &b){ return y < b.y; }) };
    const Block &block { it == m_blocks.begin() ? *it : *std::prev(it) };

    if (block.start == block.end)
        return block.start;

    const auto glyph { block.paragraph->getGlyphPositionAtCoordinate(pos.x() - block.x, pos.y() - block.y) };
    return std::min(block.end, toU8(toU16(block.start) + size_t(std::max(0, glyph.position))));
}

// Where the picture under pos is in the text, SIZE_MAX if there's none
size_t AKCoreTextEditor::pictureAt(SkPoint pos) const noexcept
{
    size_t at { 0 };

    for (const auto &run : m_runs)
    {
        if (run.style.picture)
        {
            const Block &block { blockAt(at) };
            const auto rects { block.paragraph->getRectsForRange(toU16(at) - toU16(block.start), toU16(at) - toU16(block.start) + 1, RectHeightStyle::kTight, RectWidthStyle::kTight) };

            if (!rects.empty() && rects.front().rect.makeOffset(block.x, block.y).contains(pos.x(), pos.y()))
                return at;
        }

        at += run.length;
    }

    return SIZE_MAX;
}

SkScalar AKCoreTextEditor::alignedX(const Block &block) const noexcept
{
    const SkScalar width { SkScalar(m_size.width()) };
    TextAlign align { m_align };

    if (m_rich && block.line.align != AKLineStyle::Align::Left)
        align = block.line.align == AKLineStyle::Align::Center ? TextAlign::kCenter : block.line.align == AKLineStyle::Align::Right ? TextAlign::kRight : TextAlign::kLeft;

    switch (align)
    {
    case TextAlign::kCenter:
        return (block.x + width) / 2.f;
    case TextAlign::kRight:
    case TextAlign::kEnd:
        return std::max(0.f, width - 1.f);
    default:
        return block.x;
    }
}

SkRect AKCoreTextEditor::caretRect(size_t pos) const noexcept
{
    if (m_blocks.empty())
        return SkRect::MakeXYWH(0.f, 0.f, 1.f, m_style.getFontSize() * 1.2f);

    pos = snap(pos);
    const Block &block { blockAt(pos) };
    const size_t start16 { toU16(block.start) };

    const auto charBox = [&](size_t a, size_t b) -> std::optional<SkRect> {
        const auto boxes { block.paragraph->getRectsForRange(unsigned(toU16(a) - start16), unsigned(toU16(b) - start16), RectHeightStyle::kMax, RectWidthStyle::kTight) };
        if (boxes.empty()) return std::nullopt;
        return boxes.front().rect.makeOffset(block.x, block.y);
    };

    // Before the character at pos, or after the one before it
    if (pos < m_text.size() && m_text[pos] != '\n')
        if (const auto r { charBox(pos, nextPos(pos)) })
            return SkRect::MakeLTRB(r->left(), r->top(), r->left() + 1.f, r->bottom());

    if (pos > block.start && m_text[pos - 1] != '\n')
        if (const auto r { charBox(prevPos(pos), pos) })
            return SkRect::MakeLTRB(r->right(), r->top(), r->right() + 1.f, r->bottom());

    // An empty line (empty text, or after a line break)
    const SkRect whole { SkRect::MakeXYWH(alignedX(block), block.y, 1.f, block.paragraph->getHeight()) };

    if (block.start == block.end)
        return whole;

    std::vector<LineMetrics> lines;
    block.paragraph->getLineMetrics(lines);
    const size_t u16 { toU16(pos) - start16 };
    const LineMetrics *line { nullptr };

    for (const auto &l : lines)
        if (u16 >= l.fStartIndex && u16 <= l.fEndIncludingNewline)
            line = &l;

    if (!line && !lines.empty())
        line = &lines.back();

    if (!line)
        return whole;

    return SkRect::MakeXYWH(alignedX(block), block.y + line->fBaseline - line->fAscent, 1.f, line->fHeight);
}

SkRect AKCoreTextEditor::textBounds() const noexcept
{
    if (m_blocks.empty() || m_text.empty())
        return caretRect(0);

    SkRect bounds { SkRect::MakeEmpty() };

    for (const Block &block : m_blocks)
    {
        std::vector<LineMetrics> lines;
        block.paragraph->getLineMetrics(lines);

        for (const auto &l : lines)
            bounds.join(SkRect::MakeXYWH(block.x + l.fLeft, block.y + l.fBaseline - l.fAscent, std::max(1.0, l.fWidth), l.fHeight));
    }

    return bounds;
}

/* --------------------------------------- Positions --------------------------------------- */

void AKCoreTextEditor::updateMaps() noexcept
{
    // Skia's paragraph positions are UTF-16 indices
    m_u8ToU16.assign(m_text.size() + 1, 0);
    m_u16ToU8.clear();
    m_u16ToU8.reserve(m_text.size() + 1);

    size_t u16 { 0 };

    for (size_t i = 0; i < m_text.size();)
    {
        const size_t len { std::min(UTF8Length(m_text[i]), m_text.size() - i) };

        for (size_t k = 0; k < len; k++)
            m_u8ToU16[i + k] = u16;

        const size_t units { (len == 4 && !m_password) ? 2u : 1u }; // Masked: one bullet each

        for (size_t k = 0; k < units; k++)
            m_u16ToU8.push_back(i);

        u16 += units;
        i += len;
    }

    m_u8ToU16[m_text.size()] = u16;
    m_u16ToU8.push_back(m_text.size());
    m_anchor = snap(m_anchor);
    m_caret = snap(m_caret);
}

size_t AKCoreTextEditor::toU16(size_t u8) const noexcept
{
    return m_u8ToU16[std::min(u8, m_u8ToU16.size() - 1)];
}

size_t AKCoreTextEditor::toU8(size_t u16) const noexcept
{
    return m_u16ToU8[std::min(u16, m_u16ToU8.size() - 1)];
}

size_t AKCoreTextEditor::snap(size_t pos) const noexcept
{
    pos = std::min(pos, m_text.size());

    while (pos > 0 && pos < m_text.size() && IsContinuationByte(m_text[pos]))
        pos--;

    return pos;
}

size_t AKCoreTextEditor::prevPos(size_t pos) const noexcept
{
    if (pos == 0)
        return 0;

    // Emojis may be several code points (see AKNextCharacter()), only told apart from their start:
    // looked for from the closest ASCII character before
    size_t start { pos - 1 };

    while (start > 0 && static_cast<unsigned char>(m_text[start]) >= 0x80)
        start--;

    for (size_t next = nextPos(start); next < pos; next = nextPos(start))
        start = next;

    return start;
}

size_t AKCoreTextEditor::nextPos(size_t pos) const noexcept
{
    if (pos >= m_text.size())
        return m_text.size();

    return AKNextCharacter(m_text, pos);
}

size_t AKCoreTextEditor::prevWordPos(size_t pos) const noexcept
{
    // Skip separators, then the word
    while (pos > 0 && !IsWordByte(m_text[pos - 1]))
        pos = prevPos(pos);

    while (pos > 0 && IsWordByte(m_text[pos - 1]))
        pos = prevPos(pos);

    return pos;
}

size_t AKCoreTextEditor::nextWordPos(size_t pos) const noexcept
{
    while (pos < m_text.size() && !IsWordByte(m_text[pos]))
        pos = nextPos(pos);

    while (pos < m_text.size() && IsWordByte(m_text[pos]))
        pos = nextPos(pos);

    return pos;
}

void AKCoreTextEditor::wordAt(size_t pos, size_t &start, size_t &end) const noexcept
{
    start = end = pos;

    if (m_blocks.empty() || m_text.empty())
        return;

    // Skia's word boundaries (ICU), mapped back to UTF-8
    // At the end: the last word
    const size_t at { pos >= m_text.size() ? prevPos(m_text.size()) : pos };
    const Block &block { blockAt(at) };

    if (block.start == block.end)
        return;

    const size_t start16 { toU16(block.start) };
    const auto range { block.paragraph->getWordBoundary(unsigned(toU16(std::min(at, prevPos(block.end))) - start16)) };
    start = toU8(start16 + range.start);
    end = std::min(block.end, toU8(start16 + range.end));

    if (start > end)
        std::swap(start, end);
}

size_t AKCoreTextEditor::lineEdge(size_t pos, bool end) const noexcept
{
    const SkRect r { caretRect(pos) };
    return positionAt(SkPoint::Make(end ? 1e6f : -1e6f, r.centerY()));
}

size_t AKCoreTextEditor::verticalPos(size_t pos, bool down) noexcept
{
    const SkRect r { caretRect(pos) };

    if (m_preferredX < 0.f)
        m_preferredX = r.left();

    const SkScalar y { down ? r.bottom() + 1.f : r.top() - 1.f };

    if (y < 0.f)
        return 0;

    if (y >= SkScalar(m_size.height()))
        return m_text.size();

    return positionAt(SkPoint::Make(m_preferredX, y));
}

SkPoint AKCoreTextEditor::localPointer() const noexcept
{
    const SkPoint pos { AKApp::Get()->pointer().pos() };
    return SkPoint::Make(pos.x() - SkScalar(worldRect().x()) + m_scrollX, pos.y() - SkScalar(worldRect().y()));
}

/* ------------------------------------------ Layout ------------------------------------------ */

SkColor AKCoreTextEditor::quoteColor(UInt8 level) const noexcept
{
    const CZAdaptiveColor colors[] { AKTheme::SystemIndigo, AKTheme::SystemGreen, AKTheme::SystemRed };
    return colors[(std::max<UInt8>(level, 1) - 1) % std::size(colors)].resolve(colorScheme());
}

TextStyle AKCoreTextEditor::resolvedStyle(const AKCharStyle &own, const AKLineStyle &line) const noexcept
{
    TextStyle style { m_style };
    SkColor color { m_textColor.resolve(colorScheme()) };

    if (own.color != SK_ColorTRANSPARENT)
        color = own.color;
    else if (!own.link.empty())
        color = AKTheme::SystemBlue.resolve(colorScheme());
    else if (line.quote > 0)
        color = quoteColor(line.quote);

    if (own.bold || own.italic)
        style.setFontStyle({ own.bold ? std::max<int>(SkFontStyle::kBold_Weight, m_style.getFontStyle().weight()) : m_style.getFontStyle().weight(), m_style.getFontStyle().width(),
                             own.italic ? SkFontStyle::kItalic_Slant : m_style.getFontStyle().slant() });

    if (!own.family.empty())
    {
        std::vector<SkString> families;

        for (size_t i = 0; i < own.family.size(); )
        {
            const size_t end { std::min(own.family.find(',', i), own.family.size()) };
            families.emplace_back(own.family.substr(i, end - i));
            i = end + 1;
        }

        families.insert(families.end(), m_style.getFontFamilies().begin(), m_style.getFontFamilies().end());
        style.setFontFamilies(std::move(families));
    }

    if (own.size > 0.f)
        style.setFontSize(own.size);

    if (own.underline || own.strikethrough || !own.link.empty())
    {
        style.setDecoration(TextDecoration((own.underline || !own.link.empty() ? TextDecoration::kUnderline : 0) | (own.strikethrough ? TextDecoration::kLineThrough : 0)));
        style.setDecorationMode(TextDecorationMode::kThrough);
        style.setDecorationColor(color);
    }

    SkPaint paint;
    paint.setColor(color);
    paint.setAntiAlias(true);
    style.setColor(color);
    style.setForegroundPaint(paint);
    return style;
}

void AKCoreTextEditor::layoutPlain() noexcept
{
    ParagraphStyle paragraphStyle;
    paragraphStyle.setTextAlign(m_align);
    paragraphStyle.setTextDirection(TextDirection::kLtr);
    const TextStyle style { resolvedStyle({}, {}) };
    paragraphStyle.setTextStyle(style);

    // Long text is ellipsized only while not being edited
    if (m_maxLines > 0 && !editing())
    {
        paragraphStyle.setMaxLines(m_maxLines);
        paragraphStyle.setEllipsis(u"…");
    }

    auto builder { ParagraphBuilder::make(paragraphStyle, AKApp::Get()->fontCollection()) };

    if (m_password)
    {
        // One bullet per code point (see updateMaps())
        std::u16string masked(m_u16ToU8.empty() ? 0 : m_u16ToU8.size() - 1, u'\u2022');
        builder->pushStyle(style);
        builder->addText(masked);
        builder->pop();
    }
    else
        AKAddText(*builder, style, m_text);

    m_blocks.clear();
    Block &block { m_blocks.emplace_back() };
    block.end = m_text.size();
    block.paragraph = builder->Build();
    SkScalar width { m_wrapWidth };

    if (width <= 0.f)
    {
        // As wide as the longest line, plus room for the caret at its end
        block.paragraph->layout(1e6f);
        width = std::ceil(block.paragraph->getMaxIntrinsicWidth()) + 1.f;
    }

    block.paragraph->layout(width);
    m_size = SkISize::Make(Int32(std::ceil(width)), Int32(std::ceil(block.paragraph->getHeight())));
}

void AKCoreTextEditor::buildBlock(Block &block) const noexcept
{
    ParagraphStyle paragraphStyle;
    static constexpr TextAlign aligns[] { TextAlign::kLeft, TextAlign::kCenter, TextAlign::kRight, TextAlign::kJustify };
    paragraphStyle.setTextAlign(block.line.align == AKLineStyle::Align::Left ? m_align : aligns[size_t(block.line.align)]);
    paragraphStyle.setTextDirection(TextDirection::kLtr);
    const TextStyle first { resolvedStyle(block.runs.empty() ? AKCharStyle() : block.runs.front().style, block.line) };
    paragraphStyle.setTextStyle(first);

    const bool list { block.line.list != AKLineStyle::List::None };
    const SkScalar width { block.width > 0.f ? std::max(20.f, block.width - block.x) : 1e6f };
    auto builder { ParagraphBuilder::make(paragraphStyle, AKApp::Get()->fontCollection()) };
    block.pictures.clear();
    size_t at { 0 };

    for (const auto &run : block.runs)
    {
        const std::string_view text { std::string_view(block.text).substr(at, run.length) };
        at += run.length;
        const TextStyle style { resolvedStyle(run.style, block.line) };

        if (!run.style.picture)
        {
            AKAddText(*builder, style, text);
            continue;
        }

        // As many as characters (the same one may be several times)
        SkSize size { run.style.picture->size };

        if (size.width() > width - 1.f)
            size = { width - 1.f, size.height() * (width - 1.f) / size.width() };

        for (size_t i = 0; i + 3 <= text.size(); i += 3)
        {
            builder->pushStyle(style);
            builder->addPlaceholder({ size.width(), size.height(), PlaceholderAlignment::kBaseline, TextBaseline::kAlphabetic, size.height() });
            builder->pop();
            block.pictures.push_back(run.style.picture);
        }
    }

    block.paragraph = builder->Build();
    block.paragraph->layout(width);
    block.marker.reset();

    if (list)
    {
        static constexpr const char *bullets[] { "•", "◦", "▪" };
        AKCharStyle own { block.runs.empty() ? AKCharStyle() : block.runs.front().style };
        own.underline = own.strikethrough = false;
        own.link.clear();
        ParagraphStyle markerStyle;
        markerStyle.setTextAlign(TextAlign::kRight);
        markerStyle.setTextStyle(resolvedStyle(own, block.line));
        auto marker { ParagraphBuilder::make(markerStyle, AKApp::Get()->fontCollection()) };
        AKAddText(*marker, markerStyle.getTextStyle(), block.line.list == AKLineStyle::List::Bullets ? bullets[block.line.indent % 3] : std::to_string(block.number) + ".");
        block.marker = marker->Build();
        block.marker->layout(MarkerWidth);
    }
}

void AKCoreTextEditor::layoutRich(bool reuse) noexcept
{
    std::vector<Block> before { std::move(m_blocks) };
    m_blocks.clear();
    const auto same { [](const Block &a, const Block &b){
        return a.paragraph && a.width == b.width && a.number == b.number && a.line == b.line && a.text == b.text && a.runs == b.runs; } };
    const auto place { [&](SkScalar wrap){
        size_t numbers[AKLineStyle::MaxLevel + 1] {}, run { 0 }, inRun { 0 }, start { 0 };
        m_blocks.reserve(m_lines.size());

        for (size_t i = 0; i < m_lines.size(); i++)
        {
            Block block;
            block.start = start;
            block.end = std::min(m_text.find('\n', start), m_text.size());
            block.text = m_text.substr(block.start, block.end - block.start);
            block.line = m_lines[i];
            block.width = wrap;
            block.x = SkScalar(block.line.quote) * QuoteStep + SkScalar(block.line.indent + (block.line.list != AKLineStyle::List::None)) * IndentStep;

            for (size_t left = block.text.size(); left > 0 && run < m_runs.size(); )
            {
                const size_t n { std::min(left, m_runs[run].length - inRun) };
                block.runs.push_back({ n, m_runs[run].style });
                left -= n;
                inRun += n;

                if (inRun == m_runs[run].length)
                {
                    run++;
                    inRun = 0;
                }
            }

            // Empty: as high as what would be typed in it
            if (block.text.empty())
            {
                AKCharStyle style { i > 0 || !m_text.empty() ? styleAt(block.start < m_text.size() ? block.start : block.start - (block.start > 0)) : AKCharStyle() };

                if (m_typing && lineAt(m_caret) == i)
                    style = *m_typing;

                style.picture.reset();
                style.link.clear();
                block.runs.push_back({ 0, std::move(style) });
            }

            // The line break
            if (run < m_runs.size() && ++inRun == m_runs[run].length)
            {
                run++;
                inRun = 0;
            }

            // A list goes on over the ones inside it
            const size_t level { std::min(block.line.indent, AKLineStyle::MaxLevel) };
            std::fill(std::begin(numbers) + level + (block.line.list == AKLineStyle::List::Numbers), std::end(numbers), 0);

            if (block.line.list == AKLineStyle::List::Numbers)
                block.number = ++numbers[level];

            start = block.end + 1;
            m_blocks.push_back(std::move(block));
        }

        // Only what changed is laid out again: the lines before and after it are as they were
        const size_t count { m_blocks.size() };

        for (size_t i = 0; i < count; i++)
        {
            Block &block { m_blocks[i] };
            const auto take { [&](size_t from){
                if (!reuse || from >= before.size() || !same(before[from], block))
                    return false;

                block.paragraph = std::move(before[from].paragraph);
                block.marker = std::move(before[from].marker);
                block.pictures = std::move(before[from].pictures);
                return true;
            } };

            if (!take(i) && !(before.size() + i >= count && take(before.size() + i - count)))
                buildBlock(block);
        }
    } };

    SkScalar width { m_wrapWidth };
    place(width);

    if (width <= 0.f)
    {
        for (const Block &block : m_blocks)
            width = std::max(width, block.x + std::ceil(block.paragraph->getMaxIntrinsicWidth()) + 1.f);

        for (Block &block : m_blocks)
            block.paragraph->layout(width - block.x);
    }

    SkScalar y { 0.f };

    for (Block &block : m_blocks)
    {
        block.y = y;
        y += block.paragraph->getHeight();
    }

    m_size = SkISize::Make(Int32(std::ceil(width)), Int32(std::ceil(y)));
}

// reuse: only the text or its styles changed (not the editor's: font, colors...)
void AKCoreTextEditor::relayout(bool reuse) noexcept
{
    if (m_rich && !m_password)
        layoutRich(reuse);
    else
        layoutPlain();

    layout().setWidth(m_size.width());
    layout().setHeight(m_size.height());
    updateTiles();
    repaint(CHText);
    updateCaret();
}

void AKCoreTextEditor::updateCaret() noexcept
{
    // While editing, the caret in view (the text scrolls if it's wider than the node); from its start otherwise
    if (editing())
        scrollToCaret();
    else
        setScrollX(0.f);

    const bool shown { editing() && !hasSelection() && !m_composeCaretHidden };
    m_caretNode.setVisible(shown);

    if (!shown)
        return;

    const SkRect r { caretRect(m_caret) };
    m_caretNode.layout().setPosition(YGEdgeLeft, std::min(r.left(), SkScalar(std::max(0, m_size.width() - 1))) - m_scrollX);
    m_caretNode.layout().setPosition(YGEdgeTop, r.top());
    m_caretNode.layout().setWidth(1.f);
    m_caretNode.layout().setHeight(r.height());
}

SkScalar AKCoreTextEditor::viewportWidth() const noexcept
{
    // What the layout gave it (AKTextInput: its box), the text's width before it's laid out
    const float width { layout().calculatedWidth() };
    return std::isnan(width) || width <= 0.f ? SkScalar(m_size.width()) : SkScalar(width);
}

void AKCoreTextEditor::setScrollX(SkScalar x) noexcept
{
    const SkScalar max { m_wrapWidth > 0.f ? 0.f : std::max(0.f, SkScalar(m_size.width()) - viewportWidth()) };
    x = std::round(std::clamp(x, 0.f, max));

    if (x == m_scrollX)
        return;

    m_scrollX = x;
    repaint(CHText);
}

void AKCoreTextEditor::scrollToCaret() noexcept
{
    const SkScalar width { viewportWidth() };
    const SkScalar x { caretRect(m_caret).left() };
    SkScalar scroll { m_scrollX };

    if (x - scroll > width - 1.f)
        scroll = x - width + 1.f;
    else if (x < scroll)
        scroll = x;

    setScrollX(scroll); // Clamped: deleting text near the end brings back what fits
}

void AKCoreTextEditor::autoScroll() noexcept
{
    if (!m_dragging)
        return;

    // How far the pointer is past an edge: the further, the faster
    const SkScalar width { viewportWidth() };
    const SkScalar x { localPointer().x() - m_scrollX };
    const SkScalar past { x < 0.f ? x : x > width ? x - width : 0.f };

    if (past == 0.f)
        return;

    const SkScalar step { std::min(24.f, 2.f + std::abs(past) * 0.4f) };
    const SkScalar before { m_scrollX };
    setScrollX(m_scrollX + (past < 0.f ? -step : step));

    // The selection follows, up to the edge
    SkPoint pos { localPointer() };
    pos.fX = std::clamp(pos.x() - m_scrollX, 0.f, width) + m_scrollX;
    dragTo(pos);

    if (m_scrollX != before)
        m_autoScroll.start(AutoScrollMs);
}

void AKCoreTextEditor::restartBlink() noexcept
{
    m_caretNode.setOpacity(1.f);

    if (editing())
        m_blink.start(BlinkMs);
    else
        m_blink.stop();
}

static constexpr Int32 TileHeight { 512 };

class AKCoreTextEditor::Tile final : public AKBakeable
{
public:
    Tile(AKCoreTextEditor &editor, Int32 index) noexcept : AKBakeable(&editor), m_editor(editor), m_top(index * TileHeight)
    {
        setPassive();
        insertBefore(&editor.m_caretNode);
        layout().setPositionType(YGPositionTypeAbsolute);
        layout().setPosition(YGEdgeTop, SkScalar(m_top));
        layout().setPosition(YGEdgeHorizontal, 0.f);
    }

protected:
    void bakeEvent(const AKBakeEvent &e) override
    {
        if (e.damage.isEmpty() && !e.changes.testAnyOf(CHText, CHSelection))
            return;

        const SkISize size { worldRect().size() };
        auto pass { e.surface->beginPass(RPassCap_SkCanvas) };
        auto *c { pass->getCanvas() };
        c->save();
        c->clipIRect(SkIRect::MakeSize(size));
        c->clear(SK_ColorTRANSPARENT);
        c->translate(-m_editor.m_scrollX, -SkScalar(m_top));
        m_editor.paint(*c, SkScalar(m_top), SkScalar(m_top + size.height()));
        c->restore();
        e.damage.op(SkIRect::MakeSize(size), SkRegion::kUnion_Op);
    }

private:
    AKCoreTextEditor &m_editor;
    Int32 m_top;
};

SkISize AKCoreTextEditor::bakeSize() const noexcept
{
    return m_tiles.empty() ? AKBakeable::bakeSize() : SkISize::Make(1, 1);
}

void AKCoreTextEditor::updateTiles() noexcept
{
    const size_t count { m_size.height() > 2 * TileHeight ? size_t((m_size.height() + TileHeight - 1) / TileHeight) : 0 };

    if (m_tiles.size() > count)
        m_tiles.resize(count);

    while (m_tiles.size() < count)
        m_tiles.push_back(std::make_unique<Tile>(*this, Int32(m_tiles.size())));

    for (size_t i = 0; i < count; i++)
        m_tiles[i]->layout().setHeight(SkScalar(std::min(TileHeight, m_size.height() - Int32(i) * TileHeight)));
}

void AKCoreTextEditor::repaint(Changes change) noexcept
{
    addChange(change);
    addDamage(AK_IRECT_INF);

    for (const auto &tile : m_tiles)
    {
        auto &t { static_cast<Tile&>(*tile) };
        t.addChange(change);
        t.addDamage(AK_IRECT_INF);
    }
}

void AKCoreTextEditor::bakeEvent(const AKBakeEvent &e)
{
    if (e.damage.isEmpty() && !e.changes.testAnyOf(CHText, CHSelection))
        return;

    auto pass { e.surface->beginPass(RPassCap_SkCanvas) };
    auto *c { pass->getCanvas() };

    c->save();
    c->clipIRect(SkIRect::MakeSize(bakeSize()));
    c->clear(SK_ColorTRANSPARENT);
    c->translate(-m_scrollX, 0.f);

    if (m_tiles.empty())
        paint(*c, 0.f, SkScalar(worldRect().height()));

    c->restore();
}

// What's from top to bottom, at least
void AKCoreTextEditor::paint(SkCanvas &c, SkScalar top, SkScalar bottom) const noexcept
{
    const bool selected { selectable() && hasSelection() };
    SkPaint highlight;
    highlight.setAntiAlias(true);
    highlight.setColor((hasKeyboardFocus() ? m_selectionColor : UnfocusedSelection).resolve(colorScheme()));

    for (const Block &block : m_blocks)
    {
        // Some letters go out of their line
        static constexpr SkScalar Out { 64.f };

        if (block.y + block.paragraph->getHeight() < top - Out || block.y > bottom + Out)
            continue;

        const size_t start16 { toU16(block.start) };
        const size_t from { std::max(block.start, selectionStart()) }, to { std::min(block.end, selectionEnd()) };

        // Selection highlight behind the text
        if (selected && from < to)
            for (const auto &box : block.paragraph->getRectsForRange(unsigned(toU16(from) - start16), unsigned(toU16(to) - start16), RectHeightStyle::kMax, RectWidthStyle::kTight))
                c.drawRect(box.rect.makeOffset(block.x, block.y), highlight);

        // A bar for each quote level
        for (UInt8 level = 1; m_rich && level <= block.line.quote; level++)
        {
            SkPaint bar;
            bar.setColor(quoteColor(level));
            c.drawRect(SkRect::MakeXYWH(SkScalar(level - 1) * QuoteStep, block.y, 2.f, block.paragraph->getHeight()), bar);
        }

        // On the same baseline
        if (block.marker)
            block.marker->paint(&c, block.x - MarkerWidth - MarkerGap, block.y + block.paragraph->getAlphabeticBaseline() - block.marker->getAlphabeticBaseline());

        block.paragraph->paint(&c, block.x, block.y);

        // Being composed: underlined
        if (const size_t start { std::max(block.start, m_composeStart) }, end { std::min(block.end, m_composeEnd) }; start < end)
        {
            SkPaint line;
            line.setColor(m_textColor.resolve(colorScheme()));

            for (const auto &box : block.paragraph->getRectsForRange(unsigned(toU16(start) - start16), unsigned(toU16(end) - start16), RectHeightStyle::kTight, RectWidthStyle::kTight))
                c.drawRect(SkRect::MakeXYWH(box.rect.left() + block.x, box.rect.bottom() + block.y - 1.f, box.rect.width(), 1.f), line);
        }

        if (block.pictures.empty())
            continue;

        const auto places { block.paragraph->getRectsForPlaceholders() };
        size_t at { block.start }, n { 0 };

        for (const auto &run : block.runs)
        {
            for (size_t i = 0; run.style.picture && i + 3 <= run.length && n < places.size(); i += 3, n++)
            {
                const SkRect rect { places[n].rect.makeOffset(block.x, block.y) };
                SkPaint paint;
                paint.setAntiAlias(true);
                c.drawImageRect(run.style.picture->image, rect, SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kLinear), &paint);

                if (selected && at + i >= selectionStart() && at + i < selectionEnd())
                    c.drawRect(rect, highlight);
            }

            at += run.length;
        }
    }
}

void AKCoreTextEditor::layoutEvent(const CZLayoutEvent &event)
{
    AKBakeable::layoutEvent(event);

    // Another width: the scroll is clamped again, the caret kept in view
    updateCaret();
}

/* ------------------------------------------- Input ------------------------------------------- */

bool AKCoreTextEditor::eventFilter(const CZEvent &event, CZObject &target) noexcept
{
    auto app { AKApp::Get() };

    // A press outside (see setFocusArea()), or on another surface, drops the focus
    const auto isPress { [&event]() {
        switch (event.type())
        {
        case CZEvent::Type::PointerButton:
            return static_cast<const CZPointerButtonEvent&>(event).pressed;
        case CZEvent::Type::TabletToolTip:
            return static_cast<const CZTabletToolTipEvent&>(event).down;
        case CZEvent::Type::TabletToolButton:
            return static_cast<const CZTabletToolButtonEvent&>(event).pressed;
        default:
            return false;
        }
    } };

    if (hasKeyboardFocus() && &target == app.get() && isPress() && scene())
    {
        // In whatever window: an area may be in a popup (see addFocusArea())
        const AKNode *at { app->pointer().focus() ? app->pointer().focus()->pointerFocus() : nullptr };
        const auto in { [at](AKNode *area){ return at && area && (at == area || at->isSubchildOf(area)); } };

        if (!in(focusArea()) && std::none_of(m_otherAreas.begin(), m_otherAreas.end(), [&in](const CZWeak<AKNode> &area){ return in(area.get()); }))
            setKeyboardFocus(false);
    }

    return false;
}

void AKCoreTextEditor::keyboardEnterEvent(const CZKeyboardEnterEvent &event)
{
    AKBakeable::keyboardEnterEvent(event);

    // The full text while editing (see setMaxLines()), and the selection in its focused color
    relayout();
    repaint(CHSelection);
    restartBlink();
}

void AKCoreTextEditor::keyboardLeaveEvent(const CZKeyboardLeaveEvent &event)
{
    AKBakeable::keyboardLeaveEvent(event);
    endComposition();
    m_blink.stop();
    m_autoScroll.stop();
    m_dragging = false;
    m_lastEditTyping = false;

    // Read-only text (e.g. a label) drops its selection, like macOS's. Editable text keeps it (drawn
    // unfocused) until it's focused again.
    if (!m_editable && hasSelection())
        setCaret(m_caret);

    relayout();
    repaint(CHSelection);
    onEditingFinished.notify();
}

// Of rich text only. Returns whether it was one.
bool AKCoreTextEditor::richKey(const CZKeyboardKeyEvent &e, bool ctrl) noexcept
{
    if (ctrl && !CZKeymap::ShiftHeld())
        switch (e.code)
        {
        case KEY_B: toggleStyle(&AKCharStyle::bold); return true;
        case KEY_I: toggleStyle(&AKCharStyle::italic); return true;
        case KEY_U: toggleStyle(&AKCharStyle::underline); return true;
        default: break;
        }

    if (ctrl || hasSelection())
        return false;

    const AKLineStyle line { currentLineStyle() };
    const bool start { m_caret == 0 || m_text[m_caret - 1] == '\n' }, end { m_caret == m_text.size() || m_text[m_caret] == '\n' };

    // Enter in an empty item ends its list (or goes back to the one it's in); in an empty quoted line, the quote
    if ((e.symbol == XKB_KEY_Return || e.symbol == XKB_KEY_KP_Enter) && m_multiline && start && end && (line.list != AKLineStyle::List::None || line.quote > 0))
    {
        applyLineStyle([](AKLineStyle &l){
            if (l.list == AKLineStyle::List::None)
                l.quote--;
            else if (l.indent > 0)
                l.indent--;
            else
                l.list = AKLineStyle::List::None;
        });
        return true;
    }

    // Backspace at the start of an item or an indented line: it stops being so
    if (e.symbol == XKB_KEY_BackSpace && start && (line.list != AKLineStyle::List::None || line.indent > 0 || (line.quote > 0 && m_caret == 0)))
    {
        applyLineStyle([](AKLineStyle &l){
            if (l.list != AKLineStyle::List::None)
                l.list = AKLineStyle::List::None;
            else if (l.indent > 0)
                l.indent--;
            else
                l.quote--;
        });
        return true;
    }

    return false;
}

void AKCoreTextEditor::keyboardKeyEvent(const CZKeyboardKeyEvent &e)
{
    AKBakeable::keyboardKeyEvent(e);

    if (!e.isPressed || !selectable())
        return;

    e.accept();

    if (keyFilter && keyFilter(e))
        return;

    const bool ctrl { CZKeymap::CtrlHeld() };

    // By key code: with several keyboard layouts the symbol is the one that switches them
    if (e.code == KEY_SPACE && ctrl && CZKeymap::SuperHeld())
    {
        if (!e.isRepeat)
            showEmojiPicker();
        return;
    }

    const bool shift { CZKeymap::ShiftHeld() };
    const bool vertical { e.symbol == XKB_KEY_Up || e.symbol == XKB_KEY_Down };

    if (!vertical)
        m_preferredX = -1.f;

    if (m_rich && m_editable && richKey(e, ctrl))
        return;

    // Shortcuts (by key code: independent of the keyboard layout)
    if (ctrl)
    {
        switch (e.code)
        {
        case KEY_A: selectAll(); return;
        case KEY_C: copy(e); return;
        case KEY_X: cut(e); return;
        case KEY_V: paste(); return;
        case KEY_Z:
            if (m_editable) { if (shift) redo(); else undo(); }
            return;
        case KEY_Y:
            if (m_editable) redo();
            return;
        default: break;
        }
    }

    switch (e.symbol)
    {
    case XKB_KEY_Left:
    case XKB_KEY_KP_Left:
        if (hasSelection() && !shift)
            moveCaret(ctrl ? prevWordPos(selectionStart()) : selectionStart(), false);
        else
            moveCaret(ctrl ? prevWordPos(m_caret) : prevPos(m_caret), shift);
        return;
    case XKB_KEY_Right:
    case XKB_KEY_KP_Right:
        if (hasSelection() && !shift)
            moveCaret(ctrl ? nextWordPos(selectionEnd()) : selectionEnd(), false);
        else
            moveCaret(ctrl ? nextWordPos(m_caret) : nextPos(m_caret), shift);
        return;
    case XKB_KEY_Up:
    case XKB_KEY_KP_Up:
        moveCaret(verticalPos(m_caret, false), shift);
        return;
    case XKB_KEY_Down:
    case XKB_KEY_KP_Down:
        moveCaret(verticalPos(m_caret, true), shift);
        return;
    case XKB_KEY_Home:
    case XKB_KEY_KP_Home:
        moveCaret(ctrl ? 0 : lineEdge(m_caret, false), shift);
        return;
    case XKB_KEY_End:
    case XKB_KEY_KP_End:
        moveCaret(ctrl ? m_text.size() : lineEdge(m_caret, true), shift);
        return;
    case XKB_KEY_Escape:
        onCancel.notify();
        return;
    case XKB_KEY_Return:
    case XKB_KEY_KP_Enter:
        if (m_editable && m_multiline && !ctrl)
        {
            m_lastEditTyping = false;
            insert("\n");
        }
        else
            onSubmit.notify();
        return;
    default:
        break;
    }

    if (!m_editable)
        return;

    switch (e.symbol)
    {
    case XKB_KEY_BackSpace:
        eraseTo(ctrl ? prevWordPos(m_caret) : prevPos(m_caret));
        return;
    case XKB_KEY_Delete:
    case XKB_KEY_KP_Delete:
        eraseTo(ctrl ? nextWordPos(m_caret) : nextPos(m_caret));
        return;
    case XKB_KEY_Tab:
    case XKB_KEY_ISO_Left_Tab:
        return; // Not typed
    default:
        break;
    }

    // Typing (control characters aren't text)
    if (!ctrl && !e.utf8.empty() && static_cast<unsigned char>(e.utf8[0]) >= 0x20 && e.utf8[0] != 0x7F)
        insert(e.utf8);
}

bool AKCoreTextEditor::FocusNext(AKNode *root, bool backwards) noexcept
{
    if (!root)
        return false;

    // Shown: it and every parent up to root
    const auto shown = [root](const AKNode *node) {
        for (; node; node = node->parent())
        {
            if (!node->visible())
                return false;

            if (node == root)
                return true;
        }

        return true;
    };

    std::vector<AKCoreTextEditor*> all;
    FindNodesWithType(root, &all);
    std::erase_if(all, [&](AKCoreTextEditor *e){ return !e->editable() || e->worldRect().isEmpty() || !shown(e); });
    std::stable_sort(all.begin(), all.end(), [](const AKCoreTextEditor *a, const AKCoreTextEditor *b){
        const SkIRect ra { a->worldRect() }, rb { b->worldRect() };

        // On the same line (overlapping vertically): left to right
        if (ra.fTop < rb.fBottom && rb.fTop < ra.fBottom)
            return ra.fLeft < rb.fLeft;

        return ra.fTop < rb.fTop;
    });

    const auto it { std::find_if(all.begin(), all.end(), [](const AKCoreTextEditor *e){ return e->editing(); }) };

    if (it == all.end() || all.size() < 2)
        return it != all.end();

    const size_t next { (size_t(it - all.begin()) + (backwards ? all.size() - 1 : 1)) % all.size() };
    AKCoreTextEditor *from { *it }, *to { all[next] };
    from->setSelection(from->caret(), from->caret()); // Else its selection stays, gray
    to->setKeyboardFocus(true);
    to->selectAll();

    for (AKNode *node { to->parent() }; node; node = node->parent())
        if (auto *scroll { dynamic_cast<AKScroll*>(node) })
        {
            scroll->reveal(*to, 10.f);
            break;
        }

    return true;
}

void AKCoreTextEditor::showContextMenu(const CZPointerButtonEvent &e) noexcept
{
    if (!e.pressed || e.button != BTN_RIGHT || !selectable() || !m_contextMenu || !ContextMenuHandler)
        return;

    if (e.serial != 0 && e.serial == m_contextMenuSerial)
        return;

    m_contextMenuSerial = e.serial;
    e.accept();

    if (!hasKeyboardFocus())
        setKeyboardFocus(true);

    // Like macOS: the word under the pointer, unless it's in what's selected
    const size_t pos { positionAt(localPointer()) };

    if (!hasSelection() || pos < selectionStart() || pos > selectionEnd())
    {
        size_t start, end;
        wordAt(pos, start, end);

        // Past the end of a word (e.g. after the text): just the caret there
        if (m_password || start == end || pos >= end)
            setCaret(pos);
        else
            setSelection(start, end);
    }

    ContextMenuHandler(*this, e);
}

bool AKCoreTextEditor::showEmojiPicker() noexcept
{
    if (!editing() || m_password || !m_emojiPicker || !EmojiPickerHandler || !scene())
        return false;

    EmojiPickerHandler(*this);
    return true;
}

SkRect AKCoreTextEditor::caretWorldRect() const noexcept
{
    return caretRect(m_caret).makeOffset(SkScalar(worldRect().x()) - m_scrollX, SkScalar(worldRect().y()));
}

void AKCoreTextEditor::pointerButtonEvent(const CZPointerButtonEvent &e)
{
    AKBakeable::pointerButtonEvent(e);

    if (selectable() && e.button == BTN_RIGHT)
        return showContextMenu(e);

    if (!selectable() || e.button != BTN_LEFT)
        return;

    e.accept();

    if (!e.pressed)
    {
        m_dragging = false;
        m_autoScroll.stop();

        if (scene() && scene()->pointerGrab() == this)
            scene()->setPointerGrab(nullptr);

        return;
    }

    if (!hasKeyboardFocus())
        setKeyboardFocus(true);

    const SkPoint local { localPointer() };
    const UInt64 now { CZTime::Ms() };

    if (now - m_lastClickMs <= CZMouseSettings::DoubleClickMs() && SkPoint::Distance(local, m_lastClickPos) <= MultiClickDistance)
        m_clickCount = m_clickCount % 3 + 1;
    else
        m_clickCount = 1;

    m_lastClickMs = now;
    m_lastClickPos = local;
    m_lastEditTyping = false;
    m_preferredX = -1.f;

    const size_t pos { positionAt(local) };

    switch (m_clickCount)
    {
    case 1:
        if (CZKeymap::ShiftHeld())
            setSelection(m_anchor, pos);
        else if (const size_t picture { m_rich ? pictureAt(local) : SIZE_MAX }; picture != SIZE_MAX)
            setSelection(picture, nextPos(picture));
        else
            setCaret(pos);
        m_dragStart = m_dragEnd = m_anchor;
        break;
    case 2:
        wordAt(pos, m_dragStart, m_dragEnd);
        setSelection(m_dragStart, m_dragEnd);
        break;
    default:
        m_dragStart = 0;
        m_dragEnd = m_text.size();
        selectAll();
        break;
    }

    m_dragging = true;

    if (scene())
        scene()->setPointerGrab(this);
}

void AKCoreTextEditor::pointerMoveEvent(const CZPointerMoveEvent &e)
{
    AKBakeable::pointerMoveEvent(e);

    if (!m_dragging)
        return;

    e.accept();

    // Up to the edges: past them, the text scrolls (autoScroll()) and the selection follows it
    const SkScalar width { viewportWidth() };
    SkPoint pos { localPointer() };
    const SkScalar x { pos.x() - m_scrollX };
    pos.fX = std::clamp(x, 0.f, width) + m_scrollX;
    dragTo(pos);

    if ((x < 0.f || x > width) && !m_autoScroll.running())
        m_autoScroll.start(AutoScrollMs);
}

void AKCoreTextEditor::dragTo(SkPoint point) noexcept
{
    const size_t pos { positionAt(point) };

    if (m_clickCount == 1)
        setSelection(m_dragStart, pos);
    else if (m_clickCount == 2)
    {
        // By words, keeping the double-clicked one
        size_t start, end;
        wordAt(pos, start, end);

        if (pos < m_dragStart)
            setSelection(m_dragEnd, start);
        else
            setSelection(m_dragStart, std::max(end, m_dragEnd));
    }
}
