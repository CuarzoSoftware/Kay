#include <CZ/AK/Nodes/AKNumberField.h>
#include <CZ/AK/Nodes/AKCanvas.h>
#include <CZ/AK/AKScene.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/Core/Events/CZKeyboardKeyEvent.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include <algorithm>
#include <charconv>
#include <cmath>

using namespace CZ;

static constexpr UInt32 RepeatDelayMs { 400 }, RepeatMs { 60 };
static constexpr SkScalar ArrowWidth { 16.f };

// Whatever the locale is: "1.5", "1,5", "+2", "−3" (the typographic minus), "120 bpm"
static std::optional<double> Parse(std::string text) noexcept
{
    for (size_t i; (i = text.find("−")) != std::string::npos; )
        text.replace(i, 3, "-");

    std::replace(text.begin(), text.end(), ',', '.');
    const size_t first { text.find_first_not_of(" +") };

    if (first == std::string::npos)
        return {};

    double value;
    const auto result { std::from_chars(text.data() + first, text.data() + text.size(), value) };
    return result.ec == std::errc() && std::isfinite(value) ? std::optional(value) : std::nullopt;
}

static std::string Text(double value, int decimals) noexcept
{
    char text[64];
    const auto result { std::to_chars(text, text + sizeof(text), value, std::chars_format::fixed, decimals) };
    return result.ec == std::errc() ? std::string(text, result.ptr) : std::string();
}

/* -------------------------------------------- Arrow -------------------------------------------- */

AKNumberField::Arrow::Arrow(AKNumberField &field, bool up) noexcept :
    AKPressable(up ? CZBorderRadius(4, 4, 0, 0) : CZBorderRadius(0, 0, 4, 4), &field.stepper),
    m_field(field),
    m_icon(up ? "expand_less" : "expand_more", 12, this),
    m_up(up)
{
    layout().setWidth(ArrowWidth);
    layout().setHeight(AKTextInput::Height * 0.5f);
    layout().setAlignItems(YGAlignCenter);
    layout().setJustifyContent(YGJustifyCenter);
    m_icon.setPassive();
    m_icon.setColor(AKTheme::Label);

    m_repeat.setCallback([this](CZTimer *timer){
        // Let go, or the pointer left it
        if (!pressed())
            return;

        timer->start(RepeatMs);
        m_field.step(m_up);
    });

    updateState();
}

void AKNumberField::Arrow::updateState() noexcept
{
    setBackgroundColor(pressed() ? AKTheme::ControlPressedFill : AKTheme::ControlHoverFill);
}

void AKNumberField::Arrow::pointerButtonEvent(const CZPointerButtonEvent &e)
{
    AKPressable::pointerButtonEvent(e);

    if (e.button != BTN_LEFT || !e.pressed || !pressed())
        return;

    if (AKCanvas::Alt())
        return m_field.reset();

    m_repeat.start(RepeatDelayMs);
    m_field.step(m_up);
}

/* ----------------------------------------- AKNumberField --------------------------------------- */

AKNumberField::AKNumberField(double min, double max, int decimals, AKNode *parent) noexcept :
    AKContainer(YGFlexDirectionRow, false, parent),
    m_min(min), m_max(std::max(min, max)), m_value(min), m_decimals(std::max(0, decimals))
{
    layout().setAlignItems(YGAlignCenter);
    layout().setGap(YGGutterColumn, 3.f);
    layout().setFlexShrink(0.f);
    stepper.layout().setFlexShrink(0.f);
    input.layout().setWidth(DefaultWidth);

    input.onTextChanged.subscribe(this, [this](const std::string &){ m_typed = input.editor.editing(); });
    input.onSubmit.subscribe(this, [this](const std::string &){
        commit();
        leave();
        onSubmit.notify();
    });
    input.onCancel.subscribe(this, [this]{
        m_typed = false;
        updateText();
        leave();
    });
    input.editor.onEditingFinished.subscribe(this, [this]{
        commit();

        // Not if it went to something else, or the window lost it
        if (scene() && !scene()->keyboardFocus())
            focusParent();
    });
    input.editor.keyFilter = [this](const CZKeyboardKeyEvent &e) {
        const bool up { e.symbol == XKB_KEY_Up || e.symbol == XKB_KEY_KP_Up };

        if (!up && e.symbol != XKB_KEY_Down && e.symbol != XKB_KEY_KP_Down)
            return false;

        step(up);
        return true;
    };

    updateText();
}

double AKNumberField::normalized(double value) const noexcept
{
    const double scale { std::pow(10.0, m_decimals) };
    value = std::clamp(std::round(value * scale) / scale, m_min, m_max);
    return value == 0.0 ? 0.0 : value; // Never -0
}

void AKNumberField::setRange(double min, double max) noexcept
{
    m_min = min;
    m_max = std::max(min, max);
    setValue(m_value);
}

void AKNumberField::setValue(double value) noexcept
{
    value = normalized(value);

    if (value == m_value)
        return;

    m_value = value;

    // What's being typed stays
    if (!m_typed)
        updateText();
}

void AKNumberField::updateText() noexcept
{
    const std::string text { m_format ? m_format(m_value) : Text(m_value, m_decimals) };

    if (input.text() != text)
        input.setText(text);

    m_typed = false;
}

void AKNumberField::setFormat(std::function<std::string(double)> format,
                              std::function<std::optional<double>(const std::string&)> parse) noexcept
{
    m_format = std::move(format);
    m_parse = std::move(parse);
    m_typed = false;
    updateText();
}

void AKNumberField::setEnabled(bool enabled) noexcept
{
    if (m_enabled == enabled)
        return;

    m_enabled = enabled;
    setTreeOpacity(enabled ? 1.f : 0.4f);
    input.setReadOnly(!enabled);
    m_up.setEnabled(enabled);
    m_down.setEnabled(enabled);
}

void AKNumberField::change(double value) noexcept
{
    value = normalized(value);
    const bool changed { value != m_value };
    m_value = value;
    updateText();

    if (changed)
        onValueChanged.notify(m_value);
}

void AKNumberField::commit() noexcept
{
    if (!m_typed)
        return;

    if (input.text().find_first_not_of(' ') == std::string::npos)
        reset();
    else
        change((m_parse ? m_parse(input.text()) : Parse(input.text())).value_or(m_value));
}

void AKNumberField::reset() noexcept
{
    change(m_default.value_or(m_value));
}

void AKNumberField::step(bool up) noexcept
{
    commit();
    const double by { AKCanvas::Shift() ? m_shiftStep : m_step };
    double value { m_value + (up ? by : -by) };

    if (m_wraps)
    {
        // The range is m_min to m_max inclusive, at the precision shown
        const double period { m_max - m_min + std::pow(10.0, -m_decimals) };

        if (period > 0.0)
            value = m_min + std::fmod(std::fmod(value - m_min, period) + period, period);
    }

    change(value);
}

void AKNumberField::leave() noexcept
{
    // The parents get the key after this: they must still find the field focused to know it was for it
    CZTimer::OneShot(0, [editor = CZWeak<AKCoreTextEditor>(&input.editor)](CZTimer*){
        if (editor)
            editor->setKeyboardFocus(false);
    });
}

void AKNumberField::focusParent() noexcept
{
    for (AKNode *node = parent(); node; node = node->parent())
        if (node->isKeyboardFocusable())
            return node->setKeyboardFocus(true);
}
