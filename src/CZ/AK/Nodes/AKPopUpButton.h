#ifndef CZ_AKPOPUPBUTTON_H
#define CZ_AKPOPUPBUTTON_H

#include <CZ/AK/Nodes/AKPressable.h>
#include <CZ/AK/Nodes/AKFontIcon.h>
#include <CZ/AK/Nodes/AKImageFrame.h>
#include <CZ/AK/Nodes/AKText.h>
#include <CZ/Core/CZAdaptive.h>
#include <set>
#include <string>
#include <vector>

/**
 * @brief A drop-down list: shows the selected item and lists them all when clicked, like macOS's
 *        pop-up buttons.
 * @ingroup AKNodes
 *
 * [selected item's text][up/down chevrons]
 *
 * Borderless, highlighted while hovered or pressed (AKTheme::ControlHoverFill and
 * AKTheme::ControlPressedFill), e.g. at the trailing side of an AKFormRow. In a form of labels and
 * controls, setBordered() gives it a fill of its own. Clicking it while its
 * menu is open just closes the menu (it isn't opened again).
 * Dimmed while disabled (setEnabled()).
 *
 * It holds the items (setItems()) and the selected one (selectedIndex()), but Kay can't open
 * popup windows: clicking it calls openMenu(), which emits onMenuRequested. Toolkits override it
 * to show the list (e.g. Marco's MPopUpButton, as an MMenu) and call select() with the user's
 * choice, which emits onSelected.
 */
class CZ::AKPopUpButton : public AKPressable
{
public:
    /** @brief Creates it with @p items, the first one selected (if any). */
    AKPopUpButton(const std::vector<std::string> &items = {}, AKNode *parent = nullptr) noexcept;

    static constexpr SkScalar Height   { 22.f };
    static constexpr SkScalar FontSize { 13.f };

    /// No item selected, see selectedIndex().
    static constexpr size_t None { SIZE_MAX };

    /**
     * @brief Replaces the items, selecting @p selected (None: none). Doesn't emit onSelected.
     *
     * It forgets the groups and the items disabled, see startGroup() and setItemEnabled().
     */
    void setItems(const std::vector<std::string> &items, size_t selected = 0) noexcept;
    const std::vector<std::string> &items() const noexcept { return m_items; }

    /**
     * @brief Icons for the items, by index (an empty provider or a shorter list: none for those),
     *        e.g. folders. The selected one is shown before the text, and the menu shows them all
     *        (MPopUpButton). setItems() removes them.
     */
    void setItemIcons(std::vector<AKImageFrame::ImageProvider> icons) noexcept;

    /** @brief Like the other setItemIcons(), with icons that may be ready later (see AKImageFrame::setAsyncImageProvider()). */
    void setItemIcons(std::vector<AKImageFrame::AsyncImageProvider> icons) noexcept;

    /** @brief The async icon of the item at @p index, an empty provider if it has none. */
    const AKImageFrame::AsyncImageProvider &itemAsyncIcon(size_t index) const noexcept;

    /** @brief The icon of the item at @p index, an empty provider if it has none (or it's async, see itemAsyncIcon()). */
    const AKImageFrame::ImageProvider &itemIcon(size_t index) const noexcept;

    /** @brief Where a group of items starts, see startGroup(). */
    struct Group
    {
        size_t index;      ///< Its first item
        std::string title; ///< Empty: none
    };

    /** @brief Separates the item at @p index and the next ones from the ones before, under @p title if it isn't empty. */
    void startGroup(size_t index, const std::string &title = "") noexcept;
    const std::vector<Group> &groups() const noexcept { return m_groups; }

    /** @brief Whether the item at @p index can be chosen (all can by default), e.g. a device that isn't connected. */
    void setItemEnabled(size_t index, bool enabled) noexcept;
    bool itemEnabled(size_t index) const noexcept { return !m_disabledItems.contains(index); }

    /** @brief Selects the item at @p index (None: none) without emitting onSelected. */
    void setSelectedIndex(size_t index) noexcept;

    /** @brief The selected item, None if none. */
    size_t selectedIndex() const noexcept { return m_selected; }

    /** @brief The selected item's text, empty if none. */
    const std::string &selectedText() const noexcept;

    /** @brief Selects the item at @p index as the user would (emits onSelected if it changes). */
    void select(size_t index) noexcept;

    /**
     * @brief Highlighted as if pressed, e.g. while its menu is open (see MPopUpButton).
     *
     * Set it from openMenu() as soon as the menu is requested (not once it's shown): the button
     * goes from pressed to open with the same fill, without a frame of hover in between.
     */
    void setMenuOpen(bool open) noexcept;
    bool menuOpen() const noexcept { return m_menuOpen; }

    /**
     * @brief Whether it has a fill also while it isn't hovered, and its chevrons are on the accent
     *        color, like the ones of macOS's dialogs. False by default.
     */
    void setBordered(bool bordered) noexcept;
    bool bordered() const noexcept { return m_bordered; }

    /** @brief Color of the text (AKTheme::Label by default). */
    void setLabelColor(CZAdaptiveColor color) noexcept;

    /** @brief The user selected another item (its index), see select(). */
    CZSignal<size_t> onSelected;

    /** @brief Clicked: the list should be shown (see openMenu()). */
    CZSignal<const CZPointerButtonEvent&> onMenuRequested;

    AKImageFrame icon { this }; ///< The selected item's icon (see setItemIcons()), hidden if none
    AKText label { "", this };
    AKFontIcon chevron { "unfold_more", 14, this };

protected:
    /**
     * @brief Shows the list (clicked). Emits onMenuRequested by default.
     *
     * @param event The click (the button release) that opened it (e.g. for a popup grab).
     */
    virtual void openMenu(const CZPointerButtonEvent &event) noexcept;

    void updateState() noexcept override;
    void enabledChanged() noexcept override;
    bool acceptsPress(const CZPointerButtonEvent &event) noexcept override;
    void clicked(const CZPointerButtonEvent &event) noexcept override;
    /// @cond INTERNAL
    std::vector<std::string> m_items;
    std::vector<AKImageFrame::ImageProvider> m_icons;
    std::vector<AKImageFrame::AsyncImageProvider> m_asyncIcons; // Either these or the others
    AKRoundSolidColor m_tile { 0, CZBorderRadius::Make(4), this }; // Behind the chevrons, if bordered
    std::vector<Group> m_groups; // In order
    std::set<size_t> m_disabledItems;
    size_t m_selected { None };
    CZAdaptiveColor m_labelColor;
    bool m_menuOpen { false }, m_bordered { false };
    UInt64 m_menuClosedMs { 0 }; // When the menu was closed (see acceptsPress())
    /// @endcond
};

#endif // CZ_AKPOPUPBUTTON_H
