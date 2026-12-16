#ifndef CZ_AKTEXTINPUT_H
#define CZ_AKTEXTINPUT_H

#include <CZ/AK/Nodes/AKRoundSolidColor.h>
#include <CZ/AK/Nodes/AKCoreTextEditor.h>
#include <CZ/AK/Nodes/AKText.h>
#include <CZ/AK/Nodes/AKIconButton.h>
#include <CZ/Core/CZSignal.h>

/**
 * @brief A single-line text field: a bordered box with a placeholder, like macOS's.
 * @ingroup AKNodes
 *
 * Built on AKCoreTextEditor (editor). setPasswordMode() shows bullets instead of the text, and
 * setShowsVisibilityToggle() adds an eye button at the right that shows or hides it. Clicking
 * anywhere on the box focuses it; it's outlined with the accent color while focused.
 */
class CZ::AKTextInput : public AKRoundSolidColor
{
public:
    /** @brief Creates the field with @p placeholder. */
    AKTextInput(const std::string &placeholder = "", AKNode *parent = nullptr) noexcept;

    static constexpr SkScalar Height   { 24.f };
    static constexpr SkScalar FontSize { 13.f };

    const std::string &text() const noexcept { return editor.text(); }
    void setText(const std::string &text) noexcept;
    void setPlaceholder(const std::string &text) noexcept { placeholder.setText(text); }

    /**
     * @brief Without its box until it's being edited (e.g. the fields of a form that reads like a
     *        page, like the cards of macOS's Contacts). Off by default.
     */
    void setPlain(bool plain) noexcept;
    bool plain() const noexcept { return m_plain; }

    /**
     * @brief Never with a box nor padding, as tall as its text, which wraps if it has a width to
     *        (AKCoreTextEditor::setWrapWidth()): e.g. the title and notes of an event in its popover.
     *
     * Meant to be set once, when it's made. For fields with a box only while they're edited, see setPlain().
     */
    void setBorderless() noexcept;
    bool borderless() const noexcept { return m_borderless; }

    /** @brief Only shows the text: it can't be edited, selected nor clicked. */
    void setReadOnly(bool readOnly) noexcept;

    /** @brief Size of the text and the placeholder (FontSize by default). */
    void setFontSize(SkScalar size) noexcept;

    /** @brief Shows each character as a bullet (see AKCoreTextEditor::setPasswordMode()). */
    void setPasswordMode(bool enabled) noexcept;
    bool passwordMode() const noexcept { return editor.passwordMode(); }

    /**
     * @brief Shows an eye button (visibilityToggle) at the right that turns setPasswordMode() off
     *        and on, so the password can be checked while typed. Hidden by default.
     */
    void setShowsVisibilityToggle(bool shows) noexcept { visibilityToggle.setVisible(shows); }
    bool showsVisibilityToggle() const noexcept { return visibilityToggle.visible(); }

    /** @brief Gives it the keyboard focus. */
    void focus() noexcept { editor.setKeyboardFocus(true); }

    CZSignal<const std::string&> onTextChanged;
    CZSignal<const std::string&> onSubmit;   ///< Enter
    CZSignal<> onCancel;                     ///< Escape

    AKCoreTextEditor editor { "", this };
    AKText placeholder { "", this };
    AKIconButton visibilityToggle { "visibility", 20, this }; ///< See setShowsVisibilityToggle()

protected:
    void pointerButtonEvent(const CZPointerButtonEvent &e) override;
    /// @cond INTERNAL
    void updateColors() noexcept;
    void updateVisibilityToggle() noexcept;
    bool m_plain { false }, m_borderless { false };
    /// @endcond
};

#endif // CZ_AKTEXTINPUT_H
