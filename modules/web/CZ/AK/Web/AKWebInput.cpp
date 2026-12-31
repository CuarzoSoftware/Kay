#include <CZ/AK/Web/AKWebInput.h>
#include <algorithm>

using namespace CZ;

struct CZWebInputContext
{
    WebKitInputMethodContext parent;
    AKWebInput *input; // nullptr once the view is gone
};

struct CZWebInputContextClass { WebKitInputMethodContextClass parent; };

G_DEFINE_TYPE(CZWebInputContext, cz_web_input_context, WEBKIT_TYPE_INPUT_METHOD_CONTEXT)

static AKWebInput *InputOf(WebKitInputMethodContext *context) noexcept { return reinterpret_cast<CZWebInputContext*>(context)->input; }

static void GetPreedit(WebKitInputMethodContext *context, gchar **text, GList **underlines, guint *cursor)
{
    const AKWebInput *input { InputOf(context) };

    if (text)
        *text = g_strdup(input ? input->preedit.c_str() : "");

    if (underlines)
        *underlines = nullptr; // All of it

    if (cursor)
        *cursor = input ? input->preeditCaret : 0;
}

static void FocusIn(WebKitInputMethodContext *context)
{
    if (auto *input { InputOf(context) })
        input->editing = true;
}

static void FocusOut(WebKitInputMethodContext *context)
{
    if (auto *input { InputOf(context) })
    {
        input->editing = false;
        input->text.clear();
        input->cursor = input->selection = 0;
    }
}

static void CursorArea(WebKitInputMethodContext *context, int x, int y, int width, int height)
{
    if (auto *input { InputOf(context) })
        input->caret = SkIRect::MakeXYWH(x, y, width, height);
}

static void Surrounding(WebKitInputMethodContext *context, const gchar *text, guint length, guint cursor, guint selection)
{
    if (auto *input { InputOf(context) })
    {
        input->text.assign(text ? text : "", text ? length : 0);
        input->cursor = std::min<size_t>(cursor, input->text.size());
        input->selection = std::min<size_t>(selection, input->text.size());
    }
}

// The page left what was being composed (e.g. a click)
static void Reset(WebKitInputMethodContext *context)
{
    if (auto *input { InputOf(context) })
    {
        input->preedit.clear();
        input->preeditCaret = 0;
        input->compositionsEnded++;
    }
}

static void cz_web_input_context_class_init(CZWebInputContextClass *c)
{
    c->parent.get_preedit = &GetPreedit;
    c->parent.filter_key_event = [](WebKitInputMethodContext *, gpointer) -> gboolean { return FALSE; }; // The compositor's gets them first
    c->parent.notify_focus_in = &FocusIn;
    c->parent.notify_focus_out = &FocusOut;
    c->parent.notify_cursor_area = &CursorArea;
    c->parent.notify_surrounding = &Surrounding;
    c->parent.reset = &Reset;
}

static void cz_web_input_context_init(CZWebInputContext *) {}

AKWebInput::AKWebInput(WebKitWebView *web) noexcept :
    m_context(WEBKIT_INPUT_METHOD_CONTEXT(g_object_new(cz_web_input_context_get_type(), nullptr)))
{
    reinterpret_cast<CZWebInputContext*>(m_context)->input = this;
    webkit_web_view_set_input_method_context(web, m_context);
}

AKWebInput::~AKWebInput() noexcept
{
    reinterpret_cast<CZWebInputContext*>(m_context)->input = nullptr;
    g_object_unref(m_context);
}

AKTextInputClient::InputPurpose AKWebInput::purpose() const noexcept
{
    using enum AKTextInputClient::InputPurpose;

    switch (webkit_input_method_context_get_input_purpose(m_context))
    {
    case WEBKIT_INPUT_PURPOSE_DIGITS:   return Digits;
    case WEBKIT_INPUT_PURPOSE_NUMBER:   return Number;
    case WEBKIT_INPUT_PURPOSE_PHONE:    return Phone;
    case WEBKIT_INPUT_PURPOSE_URL:      return URL;
    case WEBKIT_INPUT_PURPOSE_EMAIL:    return Email;
    case WEBKIT_INPUT_PURPOSE_PASSWORD: return Password;
    default:                            return Normal;
    }
}

static bool IsBoundary(const std::string &text, size_t i) noexcept
{
    return i >= text.size() || (static_cast<unsigned char>(text[i]) & 0xC0) != 0x80;
}

AKTextInputClient::InputContext AKWebInput::context(size_t maxSize) const noexcept
{
    if (text.size() <= maxSize)
        return { text, cursor, selection };

    // Around the caret, without the other end of the selection if it's too far
    size_t begin { std::min(cursor - std::min(cursor, maxSize / 2), text.size() - maxSize) };
    size_t end { begin + maxSize };

    while (!IsBoundary(text, begin))
        begin++;

    while (!IsBoundary(text, end))
        end--;

    return { text.substr(begin, end - begin), cursor - begin, std::clamp(selection, begin, end) - begin };
}

// In UTF-16 units, as WebKit counts them
static Int64 Units(const std::string &text, size_t begin, size_t end) noexcept
{
    Int64 units { 0 };

    for (size_t i = begin; i < end; i++)
        if (const auto c { static_cast<unsigned char>(text[i]) }; (c & 0xC0) != 0x80)
            units += c >= 0xF0 ? 2 : 1;

    return units;
}

void AKWebInput::setPreedit(const std::string &newText, Int32 caretByte) noexcept
{
    if (newText.empty())
    {
        if (preedit.empty())
            return;

        preedit.clear();
        preeditCaret = 0;
        g_signal_emit_by_name(m_context, "preedit-changed");
        g_signal_emit_by_name(m_context, "preedit-finished");
        return;
    }

    if (preedit.empty())
        g_signal_emit_by_name(m_context, "preedit-started");

    preedit = newText;
    preeditCaret = guint(Units(preedit, 0, caretByte < 0 ? preedit.size() : std::min<size_t>(caretByte, preedit.size())));
    g_signal_emit_by_name(m_context, "preedit-changed");
}

void AKWebInput::apply(const AKTextInputClient::InputEdit &edit) noexcept
{
    changedByInput = true;

    if (edit.deleteBefore > 0 || edit.deleteAfter > 0)
    {
        setPreedit("", 0);
        const size_t first { std::min(cursor, selection) }, last { std::max(cursor, selection) };
        const Int64 before { Units(text, first - std::min(first, edit.deleteBefore), first) };
        const Int64 after { Units(text, last, std::min(text.size(), last + edit.deleteAfter)) };

        // From the start of the selection, which goes too: it'd be replaced by what's inserted anyway
        if (const Int64 count { before + Units(text, first, last) + after }; count > 0)
            g_signal_emit_by_name(m_context, "delete-surrounding", int(-before), guint(count));
    }

    if (!edit.commit.empty())
    {
        preedit.clear(); // It takes its place
        preeditCaret = 0;
        g_signal_emit_by_name(m_context, "committed", edit.commit.c_str());
    }

    setPreedit(edit.preedit, edit.preeditEnd);
}

void AKWebInput::endComposition() noexcept
{
    if (preedit.empty())
        return;

    const std::string composed { std::move(preedit) };
    preedit.clear();
    preeditCaret = 0;
    g_signal_emit_by_name(m_context, "committed", composed.c_str());
}
