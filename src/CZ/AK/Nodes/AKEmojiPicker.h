#ifndef CZ_AKEMOJIPICKER_H
#define CZ_AKEMOJIPICKER_H

#include <CZ/AK/AKEmojiCatalog.h>
#include <CZ/AK/Nodes/AKContainer.h>
#include <CZ/AK/Nodes/AKIconButton.h>
#include <CZ/AK/Nodes/AKListView.h>
#include <CZ/AK/Nodes/AKSearchField.h>
#include <CZ/AK/Nodes/AKText.h>
#include <CZ/Core/CZSignal.h>
#include <CZ/Core/CZTimer.h>
#include <memory>
#include <string>
#include <vector>

/**
 * @brief Chooses an emoji, like the popover of macOS's text fields: a search field, the emojis by
 *        category (the most used first) and a bar that goes to each one.
 * @ingroup AKNodes
 *
 * It has a fixed size. Clicking an emoji emits onPicked, as many times as wanted. Holding the button (or a right click) on one
 * that can have a skin tone shows them, and the one picked is used from then on.
 *
 * Keys are for the search field, except the arrows, which move among the emojis, Enter (picks the
 * one selected, and emits onDone) and Escape (emits onDone). The field needs the keyboard focus of the scene: reset()
 * gives it. If the window with the picker doesn't get the keyboard, send it the keys with key().
 *
 * Text fields show it by themselves with Ctrl+Super+Space, see AKCoreTextEditor::showEmojiPicker().
 */
class CZ::AKEmojiPicker : public AKContainer
{
public:
    /** @brief Creates it. The catalog is loaded with the first one. */
    AKEmojiPicker(AKNode *parent = nullptr) noexcept;
    ~AKEmojiPicker() noexcept;

    static constexpr size_t Columns { 8 };
    static constexpr SkScalar CellSize { 36.f };
    static constexpr SkScalar EmojiSize { 25.f };  ///< Font size
    static constexpr SkScalar ListHeight { 270.f };

    /** @brief As if just made: nothing searched, scrolled to the top, and the field focused. */
    void reset() noexcept;

    /** @brief Uses a key that went to another window (see the class description). */
    void key(const CZKeyboardKeyEvent &event) noexcept;

    /** @brief The user chose this one (UTF-8, with its skin tone). It already counts as used. */
    CZSignal<const std::string&> onPicked;

    /** @brief The user is done with it: Escape, the shortcut that shows it, or Enter (after onPicked). Clicking an emoji isn't. */
    CZSignal<> onDone;

    AKSearchField search { "Search", this };
    AKListView list { this };
    AKText empty { "No Emoji Found", this };
    AKContainer bar { YGFlexDirectionRow, false, this }; ///< The categories

private:
    /// @cond INTERNAL
    static constexpr size_t None { SIZE_MAX };

    class Row;
    class ToneBubble;

    // A title (count 0) or some emojis
    struct Line
    {
        size_t section { 0 }, first { 0 }, count { 0 };
    };

    struct Section
    {
        std::string title;
        size_t line { 0 };
        AKIconButton *button { nullptr };
    };

    void addSection(std::string title, const std::vector<const AKEmojiCatalog::Emoji*> &emojis, AKIconButton *button) noexcept;
    void rebuild() noexcept;
    void goTo(AKIconButton *button) noexcept;
    void updateBar() noexcept;
    size_t lineOf(size_t item) const noexcept;
    void select(size_t item, bool reveal) noexcept;
    void hover(size_t item) noexcept;
    void ignorePointer() noexcept;
    bool move(int columns, int lines) noexcept;
    bool navigate(const CZKeyboardKeyEvent &event) noexcept;
    void pick(size_t item) noexcept;
    void showTones(size_t item) noexcept;
    void hideTones() noexcept;

    std::vector<const AKEmojiCatalog::Emoji*> m_items; // All the ones shown, in order
    std::vector<Line> m_lines;
    std::vector<Section> m_sections;
    std::vector<std::unique_ptr<AKIconButton>> m_buttons; // The most used, and each category
    size_t m_selected { None }, m_pressed { None };
    size_t m_goTo { None };                               // A line to scroll to once there's room for it
    SkPoint m_restingPointer { -1.f, -1.f };              // It selects nothing while it's here
    CZTimer m_hold;
    std::unique_ptr<ToneBubble> m_tones;
    /// @endcond
};

#endif // CZ_AKEMOJIPICKER_H
