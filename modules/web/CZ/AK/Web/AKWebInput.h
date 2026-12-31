#ifndef CZ_AKWEBINPUT_H
#define CZ_AKWEBINPUT_H

#include <CZ/AK/AKTextInputClient.h>
#include <wpe/webkit.h>

namespace CZ
{
/**
 * @brief The input method of a page, as WebKit sees it: AKWebView's side of AKTextInputClient. Not installed.
 *
 * WebKit tells it about the field being edited (in its own time, after the page changed), and gets from it what the
 * compositor's input method writes.
 */
class AKWebInput
{
public:
    AKWebInput(WebKitWebView *web) noexcept;
    ~AKWebInput() noexcept;
    AKWebInput(const AKWebInput &) = delete;
    AKWebInput &operator=(const AKWebInput &) = delete;

    AKTextInputClient::InputPurpose purpose() const noexcept;
    AKTextInputClient::InputContext context(size_t maxSize) const noexcept;
    void apply(const AKTextInputClient::InputEdit &edit) noexcept;
    void endComposition() noexcept;

    /* Told by WebKit */
    bool editing { false };
    SkIRect caret { SkIRect::MakeEmpty() }; // In the view
    std::string text;                       // Around the caret
    size_t cursor { 0 }, selection { 0 };   // In text, in bytes
    UInt32 compositionsEnded { 0 };
    bool changedByInput { false };

    /* Being composed */
    std::string preedit;
    guint preeditCaret { 0 }; // In characters

private:
    void setPreedit(const std::string &text, Int32 caret) noexcept;
    WebKitInputMethodContext *m_context;
};
}

#endif // CZ_AKWEBINPUT_H
