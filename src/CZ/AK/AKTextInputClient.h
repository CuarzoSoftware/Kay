#ifndef CZ_AKTEXTINPUTCLIENT_H
#define CZ_AKTEXTINPUTCLIENT_H

#include <CZ/AK/AK.h>
#include <CZ/skia/core/SkRect.h>
#include <string>

/**
 * @brief A node with text that input methods can write in (e.g. for Japanese, or the emojis of the compositor).
 *
 * Marco gives the text of the compositor's input method to the node with the keyboard focus if it's one of these, as
 * AKCoreTextEditor (so every text field) and AKWebView. Only needed to make another kind of editor.
 */
class CZ::AKTextInputClient
{
public:
    /** @brief What's expected in the field, e.g. for an on-screen keyboard. */
    enum class InputPurpose { Normal, Digits, Number, Phone, URL, Email, Password };

    /**
     * @brief What an input method (e.g. for Japanese) does to the text, see applyInput().
     *
     * In this order: what was being composed is removed, then the text around the caret, then @ref commit is
     * inserted and at last @ref preedit is shown.
     */
    struct InputEdit
    {
        std::string commit;       ///< Text to insert.
        std::string preedit;      ///< Text being composed, underlined until it's replaced by the definitive one.
        Int32 preeditBegin { 0 }; ///< Of the caret or selection in it, in bytes. -1 in both to hide the caret.
        Int32 preeditEnd { 0 };   ///< The other end.
        size_t deleteBefore { 0 }; ///< Bytes to remove before the caret.
        size_t deleteAfter { 0 }; ///< Bytes to remove after the caret.
    };

    /** @brief The text around the caret for an input method, without what's being composed. */
    struct InputContext
    {
        std::string text; ///< Part of the whole text, up to the size asked for.
        size_t caret { 0 }, anchor { 0 }; ///< In @ref text.
        bool operator==(const InputContext &) const = default;
    };

    /** @brief Whether some text is being edited: nothing else is asked otherwise. */
    virtual bool editing() const noexcept = 0;

    /** @brief Whether the text can have line breaks. */
    virtual bool multiline() const noexcept = 0;

    /** @brief Whether it's a password: its text isn't told to the input method. */
    virtual bool passwordMode() const noexcept = 0;

    /** @brief See InputPurpose. */
    virtual InputPurpose inputPurpose() const noexcept { return passwordMode() ? InputPurpose::Password : InputPurpose::Normal; }

    /** @brief See InputContext. @p maxSize is in bytes. */
    virtual InputContext inputContext(size_t maxSize) const noexcept = 0;

    /** @brief Whether the last change of inputContext() was made by applyInput(), for those that apply it later. */
    virtual bool changedByInput() const noexcept { return false; }

    /** @brief Applies what an input method did. Only while it's editing(). */
    virtual void applyInput(const InputEdit &edit) noexcept = 0;

    /**
     * @brief How many compositions were ended by something else than the input method (e.g. a click), while editing().
     *
     * The input method has to be told to start again when it changes.
     */
    virtual UInt32 compositionsEnded() const noexcept = 0;

    /** @brief The text being composed, if any, becomes definitive (e.g. the input method is gone). */
    virtual void endComposition() noexcept = 0;

    /** @brief Where the caret is, in scene coordinates. */
    virtual SkRect caretWorldRect() const noexcept = 0;

protected:
    ~AKTextInputClient() = default;
};

#endif // CZ_AKTEXTINPUTCLIENT_H
