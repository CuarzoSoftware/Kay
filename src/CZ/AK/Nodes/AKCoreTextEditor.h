#ifndef CZ_AKCORETEXTEDITOR_H
#define CZ_AKCORETEXTEDITOR_H

#include <CZ/AK/Nodes/AKBakeable.h>
#include <CZ/AK/Nodes/AKSolidColor.h>
#include <CZ/AK/AKRichText.h>
#include <CZ/Core/CZAdaptive.h>
#include <CZ/Core/CZTimer.h>
#include <CZ/Core/CZSignal.h>
#include <CZ/Core/CZWeak.h>
#include <CZ/skia/modules/skparagraph/include/Paragraph.h>
#include <CZ/skia/modules/skparagraph/include/ParagraphStyle.h>
#include <CZ/skia/modules/skparagraph/include/TextStyle.h>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

/**
 * @brief Text that can be selected and, optionally, edited.
 * @ingroup AKNodes
 *
 * The core of text input: no background, border or padding (wrap it in other nodes for that), just
 * the text, its selection highlight and a blinking caret. Use it to show text the user can select
 * and copy (selectable(), the default), or edit (setEditable()).
 *
 * #### Layout
 * The node is sized to its text. With a wrap width (setWrapWidth()) it's that wide and the text
 * wraps (lines aligned with setTextAlign()); otherwise it's as wide as the longest line. Lines are
 * only broken at `\n` while editing a single-line editor (see setMultiline()).
 * setMaxLines() ellipsizes long text while it's not being edited.
 *
 * #### Interaction
 * - Pointer: click to place the caret, drag to select (Shift+click extends), double click selects
 *   a word (dragging extends by words), triple click selects everything.
 * - Keyboard: arrows (Ctrl: by words, Shift: extending the selection), Home/End (Ctrl: whole text),
 *   Ctrl+A, Ctrl+C. Editable: typing, Backspace/Delete (Ctrl: by words), Ctrl+X, Ctrl+V,
 *   Ctrl+Z / Ctrl+Shift+Z (or Ctrl+Y). Enter emits onSubmit (multiline: inserts a line break,
 *   Ctrl+Enter submits) and Escape emits onCancel. Ctrl+Super+Space shows the emojis (see
 *   showEmojiPicker()).
 * - It takes keyboard focus when clicked, and drops it when a press lands outside it (emitting
 *   onEditingFinished).
 *
 * #### Scrolling
 * Laid out narrower than its text (e.g. AKTextInput's, which shrinks to its box), the text scrolls
 * horizontally while it's edited: the caret is always in view (typing past the right edge moves the
 * text left), and dragging a selection past an edge keeps scrolling that way, faster the further
 * the pointer is. When editing ends it's shown from its start again. Wrapped text (setWrapWidth())
 * never scrolls.
 *
 * #### Rich text
 * With setRich(), parts of the text can have their own style (bold, font, color...), and lines their
 * own alignment, list, indentation and quote level. It may have pictures too. The user changes styles
 * with Ctrl+B, Ctrl+I and Ctrl+U; the rest is for the app's controls: toggleStyle(), applyStyle() and
 * applyLineStyle() work on the selection, or on what's typed next. They're told to update with
 * onSelectionChanged (emitted when styles change as well), see currentStyle() and currentLineStyle().
 *
 * Copy & paste use AKApp::clipboard() (unavailable without one).
 *
 * Positions (selection, caret) are byte offsets into text() (UTF-8), always at code point boundaries.
 */
class CZ::AKCoreTextEditor : public AKBakeable
{
public:
    /** @brief Property change bits consumed on the next AKScene::render(). */
    enum Changes
    {
        CHText = AKBakeable::CHLast, ///< The text or its layout changed.
        CHSelection,                 ///< The selection changed.
        CHLast                       ///< Marker for subclass chaining.
    };

    /** @brief Creates a selectable, non-editable text. */
    AKCoreTextEditor(const std::string &text = "", AKNode *parent = nullptr) noexcept;
    ~AKCoreTextEditor() noexcept;

    /* ------------------------------------- Text ------------------------------------- */

    /**
     * @brief Replaces the text (UTF-8).
     *
     * Places the caret at the end and clears the undo history. Emits onTextChanged.
     *
     * @return `true` if the text changed.
     */
    bool setText(const std::string &text) noexcept;
    const std::string &text() const noexcept { return m_text; }

    /* ------------------------------------- Style ------------------------------------- */

    /** @brief The text style (the theme's default text style initially). Its color is ignored, see setTextColor(). */
    void setTextStyle(const skia::textlayout::TextStyle &style) noexcept;
    const skia::textlayout::TextStyle &textStyle() const noexcept { return m_style; }

    void setFontSize(SkScalar size) noexcept;
    void setFontStyle(SkFontStyle style) noexcept;

    /** @brief Color of the text and the caret (AKTheme::Text by default). */
    void setTextColor(CZAdaptiveColor color) noexcept;
    CZAdaptiveColor textColor() const noexcept { return m_textColor; }

    /** @brief Selection highlight while focused (unfocused editable text keeps its selection, gray; read-only text drops it). */
    void setSelectionColor(CZAdaptiveColor color) noexcept;
    CZAdaptiveColor selectionColor() const noexcept { return m_selectionColor; }

    /** @brief Line alignment (left by default). */
    void setTextAlign(skia::textlayout::TextAlign align) noexcept;
    skia::textlayout::TextAlign textAlign() const noexcept { return m_align; }

    /**
     * @brief Width the text wraps at (the node's width), or 0 (the default) to never wrap.
     */
    void setWrapWidth(SkScalar width) noexcept;
    SkScalar wrapWidth() const noexcept { return m_wrapWidth; }

    /**
     * @brief Maximum number of lines shown while not being edited (the last one ellipsized), or 0
     *        (the default) for no limit.
     */
    void setMaxLines(size_t lines) noexcept;
    size_t maxLines() const noexcept { return m_maxLines; }

    /* ----------------------------------- Rich text ----------------------------------- */

    /** @brief Allows styles and pictures in the text, see Rich text. `false` by default. */
    void setRich(bool rich) noexcept;
    bool rich() const noexcept { return m_rich; }

    /** @brief Replaces the text and its styles (rich() only). Like setText(), clears the undo history. */
    void setRichText(AKRichText text) noexcept;

    /** @brief The text from @p from to @p to with its styles. */
    AKRichText richText(size_t from = 0, size_t to = SIZE_MAX) const noexcept;

    /** @brief Replaces the selection with @p text, with its own styles (rich() only). Undoable. */
    void insertRichText(AKRichText text) noexcept;

    /** @brief Replaces the selection with a picture (rich() only). Undoable. */
    void insertPicture(std::shared_ptr<const AKTextPicture> picture) noexcept;

    /** @brief The style at the start of the selection, or what typed text will have. */
    AKCharStyle currentStyle() const noexcept;

    /** @brief Of the line the selection starts in. */
    AKLineStyle currentLineStyle() const noexcept;

    /** @brief Whether all the selection (or what's typed next) has it, e.g. `hasStyle(&AKCharStyle::bold)`. */
    bool hasStyle(bool AKCharStyle::*which) const noexcept;

    /** @brief Sets it in all the selection (or what's typed next), or removes it if all has it. */
    void toggleStyle(bool AKCharStyle::*which) noexcept;

    /** @brief Changes the style of the selection, or of what's typed next. Undoable. */
    void applyStyle(const std::function<void(AKCharStyle &style)> &change) noexcept;

    /** @brief Changes the selected lines (or the one with the caret). Undoable. */
    void applyLineStyle(const std::function<void(AKLineStyle &style)> &change) noexcept;

    /* ----------------------------------- Behavior ----------------------------------- */

    /** @brief Whether the user can select (and copy) the text. `true` by default. */
    void setSelectable(bool selectable) noexcept;
    bool selectable() const noexcept { return m_selectable || m_editable; }

    /**
     * @brief Presses on @p area (or its children) keep the keyboard focus; ones elsewhere drop it.
     *
     * The editor itself by default (nullptr). E.g. AKTextInput sets its box, so clicking its padding
     * or its visibility toggle doesn't drop the focus for a moment.
     */
    void setFocusArea(AKNode *area) noexcept { m_focusArea.reset(area); }
    /** @brief Another one, e.g. a bar with the controls of its styles. It can be in another window (e.g. a popup). */
    void addFocusArea(AKNode *area) noexcept { removeFocusArea(area); m_otherAreas.emplace_back(area); }
    /** @brief Undoes addFocusArea(). Areas destroyed are removed by themselves. */
    void removeFocusArea(AKNode *area) noexcept { std::erase_if(m_otherAreas, [area](const CZWeak<AKNode> &a){ return !a || a.get() == area; }); }
    AKNode *focusArea() const noexcept { return m_focusArea ? m_focusArea.get() : const_cast<AKCoreTextEditor*>(this); }

    /** @brief Whether the user can edit the text (implies selectable()). `false` by default. */
    void setEditable(bool editable) noexcept;
    bool editable() const noexcept { return m_editable; }

    /** @brief Whether Enter inserts line breaks (Ctrl+Enter then submits). `false` by default. */
    void setMultiline(bool multiline) noexcept { m_multiline = multiline; }
    bool multiline() const noexcept { return m_multiline; }

    /**
     * @brief Shows each character as a bullet (•), e.g. for passwords.
     *
     * The text itself is kept as typed (text()), but it can't be copied or cut.
     */
    void setPasswordMode(bool enabled) noexcept;

    /** @brief See setPasswordMode(). */
    bool passwordMode() const noexcept { return m_password; }

    /** @brief Being edited: editable() and with keyboard focus. */
    bool editing() const noexcept;

    /**
     * @brief Moves the keyboard focus from the field being edited to the next editable one under
     *        @p root (the previous one if @p backwards), as they're read: top to bottom, then left
     *        to right. Wraps around, skips hidden ones, selects the text of the one focused and
     *        scrolls it into view (in the AKScroll it's in).
     *
     * What Tab and Shift+Tab do in a form: windows and dialogs call it from their keyboardKeyEvent().
     *
     * @return false if no field under @p root is being edited (nothing changed).
     */
    static bool FocusNext(AKNode *root, bool backwards = false) noexcept;

    /* ----------------------------------- Selection ----------------------------------- */

    /**
     * @brief Selects from @p anchor to @p caret (in any order; equal: no selection, just the caret).
     *
     * Clamped to the text and snapped to code point boundaries. Emits onSelectionChanged.
     */
    void setSelection(size_t anchor, size_t caret) noexcept;
    void setCaret(size_t pos) noexcept { setSelection(pos, pos); }
    void selectAll() noexcept { setSelection(0, m_text.size()); }

    size_t anchor() const noexcept { return m_anchor; }
    size_t caret() const noexcept { return m_caret; }
    bool hasSelection() const noexcept { return m_anchor != m_caret; }
    size_t selectionStart() const noexcept { return std::min(m_anchor, m_caret); }
    size_t selectionEnd() const noexcept { return std::max(m_anchor, m_caret); }
    std::string selectedText() const noexcept;

    /* ------------------------------------ Editing ------------------------------------ */

    /**
     * @brief Replaces the selection with @p text (inserts it at the caret), as if typed.
     *
     * Works even if not editable(). Line breaks become spaces unless multiline(). Undoable.
     */
    void insert(const std::string &text) noexcept;

    /** @brief Copies the selection to the clipboard. @p triggeringEvent: e.g. the key press. */
    virtual bool copy(const CZInputEvent &triggeringEvent) noexcept;

    /** @brief Copies the selection and removes it (editable() only). */
    bool cut(const CZInputEvent &triggeringEvent) noexcept;

    /** @brief Inserts the clipboard's text (editable() only, asynchronous). */
    virtual void paste() noexcept;

    bool undo() noexcept;
    bool redo() noexcept;

    /* ----------------------------------- Geometry ----------------------------------- */

    /** @brief The text position closest to @p pos (text coordinates: node coordinates plus scrollX()). */
    size_t positionAt(SkPoint pos) const noexcept;

    /** @brief Where the caret is drawn for @p pos (text coordinates, see positionAt()). */
    SkRect caretRect(size_t pos) const noexcept;

    /** @brief Bounds of the laid-out text (text coordinates, e.g. to fit a background to it). */
    SkRect textBounds() const noexcept;

    /** @brief How far the text is scrolled to the left (see Scrolling), 0 if it isn't. */
    SkScalar scrollX() const noexcept { return m_scrollX; }

    /* ------------------------------------ Signals ------------------------------------ */

    /** @brief The text changed (by the user or setText()). */
    CZSignal<> onTextChanged;

    /** @brief The selection or the caret moved. */
    CZSignal<> onSelectionChanged;

    /** @brief Enter was pressed (Ctrl+Enter if multiline()). */
    CZSignal<> onSubmit;

    /** @brief Escape was pressed. */
    CZSignal<> onCancel;

    /** @brief Keyboard focus was lost (e.g. a click elsewhere). */
    CZSignal<> onEditingFinished;

    /**
     * @brief Asked about each key pressed before the editor uses it: `true` if it was used, so the
     *        editor ignores it (e.g. Up and Down changing a number, see AKNumberField).
     */
    std::function<bool(const CZKeyboardKeyEvent&)> keyFilter;

    /* ---------------------------------- Context menu ---------------------------------- */

    /**
     * @brief Shows the menu of a right click on selectable text (Cut, Copy, Paste, Select All, as
     *        they apply), from the toolkit that has menus: Marco sets it.
     *
     * Called with the editor and the press once the press selected the word under the pointer
     * (unless it was in the selection). Empty: no menu.
     */
    static inline std::function<void(AKCoreTextEditor &editor, const CZPointerButtonEvent &press)> ContextMenuHandler;

    /** @brief Whether a right click shows ContextMenuHandler's menu (`true` by default), e.g. off where the app shows its own. */
    void setContextMenuEnabled(bool enabled) noexcept { m_contextMenu = enabled; }
    bool contextMenuEnabled() const noexcept { return m_contextMenu; }

    /**
     * @brief Shows the context menu for the right press @p e (selecting the word under the pointer
     *        first), if it's enabled and selectable(). Right presses on the editor do it; boxes
     *        around one (AKTextInput, AKSearchField) call it for presses on them.
     */
    void showContextMenu(const CZPointerButtonEvent &e) noexcept;

    /* ---------------------------------- Input methods ---------------------------------- */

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

    /**
     * @brief Applies what an input method did. Only while it's editing().
     *
     * Marco calls it, with the compositor's input method. A composition is undone as a whole. Text being composed is part
     * of text(), and stays there if the editing ends or the user does something else (e.g. a click), see
     * compositionsEnded().
     */
    void applyInput(const InputEdit &edit) noexcept;

    /** @brief Whether some text is being composed, see InputEdit::preedit. */
    bool composing() const noexcept { return m_composeEnd > m_composeStart; }

    /**
     * @brief How many compositions were ended by something else than the input method (e.g. a click), while editing().
     *
     * The input method has to be told to start again when it changes.
     */
    UInt32 compositionsEnded() const noexcept { return m_compositionsEnded; }

    /** @brief The text being composed, if any, becomes definitive (e.g. the input method is gone). */
    void endComposition() noexcept;

    /** @brief The text around the caret for an input method, without what's being composed. */
    struct InputContext
    {
        std::string text; ///< Part of text(), up to @p maxSize bytes.
        size_t caret { 0 }, anchor { 0 }; ///< In @ref text.
        bool operator==(const InputContext &) const = default;
    };

    /** @brief See InputContext. */
    InputContext inputContext(size_t maxSize) const noexcept;

    /* ------------------------------------- Emojis ------------------------------------- */

    /**
     * @brief Shows the emojis to insert one, next to the caret (see caretWorldRect()), from the toolkit
     *        that has popups: Marco sets it (see AKEmojiPicker).
     *
     * Called with the editor being edited. Empty: nothing is shown.
     */
    static inline std::function<void(AKCoreTextEditor &editor)> EmojiPickerHandler;

    /** @brief Whether showEmojiPicker() does something (`true` by default). */
    void setEmojiPickerEnabled(bool enabled) noexcept { m_emojiPicker = enabled; }
    bool emojiPickerEnabled() const noexcept { return m_emojiPicker; }

    /**
     * @brief Shows EmojiPickerHandler's picker, as Ctrl+Super+Space does (macOS's ⌃⌘Space).
     *
     * Only while it's editing(), not for passwords (see setPasswordMode()).
     *
     * @return Whether it could be shown.
     */
    bool showEmojiPicker() noexcept;

    /** @brief Where the caret is, in scene coordinates. */
    SkRect caretWorldRect() const noexcept;

protected:
    void bakeEvent(const AKBakeEvent &event) override;
    SkISize bakeSize() const noexcept override;
    void layoutEvent(const CZLayoutEvent &event) override;
    void keyboardEnterEvent(const CZKeyboardEnterEvent &event) override;
    void keyboardKeyEvent(const CZKeyboardKeyEvent &event) override;
    void keyboardLeaveEvent(const CZKeyboardLeaveEvent &event) override;
    void pointerButtonEvent(const CZPointerButtonEvent &event) override;
    void pointerMoveEvent(const CZPointerMoveEvent &event) override;
    bool eventFilter(const CZEvent &event, CZObject &target) noexcept override;

private:
    struct UndoState
    {
        std::string text;
        size_t anchor, caret;
        std::vector<AKRichText::Run> runs;
        std::vector<AKLineStyle> lines;
    };

    // What's laid out on its own: each line if rich, otherwise the whole text
    struct Block
    {
        size_t start { 0 }, end { 0 }; // Without its line break
        std::string text;
        std::vector<AKRichText::Run> runs;
        AKLineStyle line;
        size_t number { 0 };    // In its list
        SkScalar width { 0.f }; // Laid out for
        std::unique_ptr<skia::textlayout::Paragraph> paragraph, marker;
        std::vector<std::shared_ptr<const AKTextPicture>> pictures;
        SkScalar x { 0.f }, y { 0.f };
    };

    // A part of a text too long for a single texture
    class Tile;

    void paint(SkCanvas &canvas, SkScalar top, SkScalar bottom) const noexcept;
    void repaint(Changes change) noexcept;
    void updateTiles() noexcept;

    UndoState undoState() const noexcept;
    void restore(UndoState &&state) noexcept;
    void pushUndo() noexcept;
    void edited() noexcept;
    skia::textlayout::TextStyle resolvedStyle(const AKCharStyle &style, const AKLineStyle &line) const noexcept;
    SkColor quoteColor(UInt8 level) const noexcept;
    void layoutPlain() noexcept;
    void layoutRich(bool reuse) noexcept;
    void buildBlock(Block &block) const noexcept;
    const Block &blockAt(size_t pos) const noexcept;
    size_t lineAt(size_t pos) const noexcept;
    size_t splitRun(size_t pos) noexcept;
    void mergeRuns() noexcept;
    AKCharStyle styleAt(size_t pos) const noexcept;
    AKCharStyle typingStyle(size_t pos) const noexcept;
    bool richKey(const CZKeyboardKeyEvent &e, bool ctrl) noexcept;
    size_t pictureAt(SkPoint pos) const noexcept;

    void relayout(bool reuse = false) noexcept;
    void updateMaps() noexcept;
    void updateCaret() noexcept;
    SkScalar viewportWidth() const noexcept;
    void setScrollX(SkScalar x) noexcept;
    void scrollToCaret() noexcept;
    void dragTo(SkPoint pos) noexcept;
    void autoScroll() noexcept;
    void restartBlink() noexcept;
    void replace(size_t from, size_t to, const std::string &with, bool typing, const AKRichText *styled = nullptr) noexcept;
    void splice(size_t from, size_t to, const std::string &with, const AKRichText *styled = nullptr) noexcept;
    void moveCaret(size_t pos, bool extend) noexcept;
    void eraseTo(size_t pos) noexcept;

    size_t toU16(size_t u8) const noexcept;
    size_t toU8(size_t u16) const noexcept;
    size_t snap(size_t pos) const noexcept;
    size_t prevPos(size_t pos) const noexcept;
    size_t nextPos(size_t pos) const noexcept;
    size_t prevWordPos(size_t pos) const noexcept;
    size_t nextWordPos(size_t pos) const noexcept;
    void wordAt(size_t pos, size_t &start, size_t &end) const noexcept;
    size_t lineEdge(size_t pos, bool end) const noexcept;
    size_t verticalPos(size_t pos, bool down) noexcept;
    SkScalar alignedX(const Block &block) const noexcept;
    SkPoint localPointer() const noexcept; // In text coordinates

    std::string m_text;
    std::vector<size_t> m_u8ToU16, m_u16ToU8;
    std::vector<Block> m_blocks; // At least one, once laid out
    skia::textlayout::TextStyle m_style;

    bool m_rich { false };
    std::vector<AKRichText::Run> m_runs;
    std::vector<AKLineStyle> m_lines;
    std::optional<AKCharStyle> m_typing; // What's typed next, if it was chosen

    CZAdaptiveColor m_textColor;
    CZAdaptiveColor m_selectionColor;
    skia::textlayout::TextAlign m_align { skia::textlayout::TextAlign::kLeft };
    SkScalar m_wrapWidth { 0.f };
    SkISize m_size {};
    size_t m_maxLines { 0 };

    size_t m_anchor { 0 }, m_caret { 0 };
    SkScalar m_preferredX { -1.f }; // Kept while moving up/down
    bool m_selectable { true }, m_editable { false }, m_multiline { false }, m_password { false };
    bool m_contextMenu { true }, m_emojiPicker { true };
    UInt32 m_contextMenuSerial { 0 }; // Of the press that showed it (the box around also gets the press)

    // Pointer selection: 1 = characters, 2 = words, 3 = everything
    bool m_dragging { false };
    int m_clickCount { 0 };
    UInt64 m_lastClickMs { 0 };
    SkPoint m_lastClickPos {};
    size_t m_dragStart { 0 }, m_dragEnd { 0 };

    // Scrolling (see the class's docs): the text's x at the node's left edge, and the timer that
    // keeps scrolling while a selection is dragged past an edge
    SkScalar m_scrollX { 0.f };
    CZTimer m_autoScroll;

    std::vector<UndoState> m_undo, m_redo;
    bool m_lastEditTyping { false };
    size_t m_composeStart { 0 }, m_composeEnd { 0 }; // Text being composed, see applyInput()
    bool m_composeCaretHidden { false };
    UInt32 m_compositionsEnded { 0 };
    CZWeak<AKNode> m_focusArea;
    std::vector<CZWeak<AKNode>> m_otherAreas;

    AKSolidColor m_caretNode;
    std::vector<std::unique_ptr<AKNode>> m_tiles; // If it's long, see Tile
    CZTimer m_blink;
};

#endif // CZ_AKCORETEXTEDITOR_H
