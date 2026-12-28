#include <CZ/AK/Nodes/AKTextInput.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/AK/AKScene.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <linux/input-event-codes.h>

using namespace CZ;
using namespace skia::textlayout;

static constexpr SkScalar PaddingX { 6.f };

AKTextInput::AKTextInput(const std::string &placeholderText, AKNode *parent) noexcept :
    AKRoundSolidColor(0, CZBorderRadius::Make(5), parent)
{
    layout().setFlexDirection(YGFlexDirectionRow);
    layout().setAlignItems(YGAlignCenter);
    layout().setHeight(Height);
    layout().setPadding(YGEdgeHorizontal, PaddingX);
    layout().setFlexShrink(0.f);
    enableChildrenClipping(true);
    setStrokeWidth(1);
    setCursor(CZCursorShape::Text);

    TextStyle style { theme()->DefaultTextStyle };
    style.setFontSize(FontSize);
    style.resetShadows();
    editor.setTextStyle(style);
    editor.setEditable(true);
    editor.setMaxLines(1);
    editor.layout().setFlex(1.f);
    editor.layout().setFlexShrink(1.f); // Longer text than fits: as wide as the box, and it scrolls
    editor.layout().setMinWidth(0.f);
    editor.setFocusArea(this); // Presses on the box (its padding, the toggle) keep the focus

    placeholder.setPassive();
    placeholder.setFontSize(FontSize);
    placeholder.layout().setPositionType(YGPositionTypeAbsolute);
    placeholder.layout().setPosition(YGEdgeLeft, PaddingX);
    placeholder.setText(placeholderText);

    // Closer to the right edge than the text is to the left one
    visibilityToggle.layout().setMargin(YGEdgeRight, -4.f);
    visibilityToggle.setCursor(CZCursorShape::Default);
    visibilityToggle.setVisible(false);
    visibilityToggle.onClick.subscribe(this, [this](const CZPointerButtonEvent &){
        setPasswordMode(!passwordMode());
        focus(); // If it wasn't (it keeps it if it was, see AKCoreTextEditor::setFocusArea())
    });

    editor.onTextChanged.subscribe(this, [this]{
        placeholder.setVisible(editor.text().empty());
        onTextChanged.notify(editor.text());
    });
    editor.onSubmit.subscribe(this, [this]{ onSubmit.notify(editor.text()); });
    editor.onCancel.subscribe(this, [this]{ onCancel.notify(); });
    editor.onEditingFinished.subscribe(this, [this]{ updateColors(); });
    editor.onSelectionChanged.subscribe(this, [this]{ updateColors(); }); // Focused: the caret moved there

    editor.setTextColor(AKTheme::Text);
    editor.setSelectionColor(AKTheme::SelectedTextBackground);
    placeholder.setTextColor(AKTheme::PlaceholderText);
    updateColors();
}

void AKTextInput::setText(const std::string &text) noexcept
{
    editor.setText(text);
    editor.setCaret(text.size());
    placeholder.setVisible(text.empty());
}

void AKTextInput::focus() noexcept
{
    editor.setKeyboardFocus(true);
    updateColors();
}

void AKTextInput::setPlain(bool plain) noexcept
{
    m_plain = plain;
    updateColors();
}

void AKTextInput::setBorderless() noexcept
{
    m_borderless = true;
    layout().setAlignItems(YGAlignStretch);
    layout().setHeightAuto();
    layout().setPadding(YGEdgeHorizontal, 0.f);
    layout().setFlexShrink(1.f);
    enableChildrenClipping(false);
    editor.setMaxLines(0);
    editor.layout().setMinWidth(4.f); // The caret, at least
    editor.setTextColor(AKTheme::Label);
    placeholder.setTextColor(AKTheme::TertiaryLabel);
    placeholder.layout().setPosition(YGEdgeLeft, 0.f);
    placeholder.layout().setPosition(YGEdgeTop, 0.f);
    updateColors();
}

void AKTextInput::setReadOnly(bool readOnly) noexcept
{
    if (readOnly)
    {
        setPassive();
        editor.setPassive();
    }
    else
    {
        setInputRegion(nullptr);
        editor.setInputRegion(nullptr);
    }

    editor.setEditable(!readOnly);
}

void AKTextInput::setFontSize(SkScalar size) noexcept
{
    editor.setFontSize(size);
    placeholder.setFontSize(size);
}

void AKTextInput::setPasswordMode(bool enabled) noexcept
{
    editor.setPasswordMode(enabled);
    updateVisibilityToggle();
}

void AKTextInput::updateVisibilityToggle() noexcept
{
    // Hidden: the eye, shown: the crossed-out eye
    visibilityToggle.icon.setIconFromName(passwordMode() ? "visibility" : "visibility_off");
}

void AKTextInput::pointerButtonEvent(const CZPointerButtonEvent &e)
{
    AKRoundSolidColor::pointerButtonEvent(e);

    // On the box around the text (the editor shows it for presses on itself)
    if (e.button == BTN_RIGHT && scene() && scene()->pointerFocus() != &editor)
        return editor.showContextMenu(e);

    if (e.button == BTN_LEFT && e.pressed)
    {
        editor.setKeyboardFocus(true);
        updateColors();
    }
}

void AKTextInput::updateColors() noexcept
{
    if (m_borderless)
    {
        setBackgroundColor(SK_ColorTRANSPARENT);
        setStrokeWidth(0);
        return;
    }

    const bool focused { editor.editing() };
    const bool box { focused || !m_plain };
    setBackgroundColor(box ? AKTheme::TextBackground : SK_ColorTRANSPARENT);
    setStrokeColor(focused ? AKTheme::KeyboardFocusIndicator : box ? AKTheme::OpaqueSeparator : SK_ColorTRANSPARENT);
    setStrokeWidth(focused ? 2 : 1);
}
