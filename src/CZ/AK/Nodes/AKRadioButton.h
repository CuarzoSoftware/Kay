#ifndef CZ_AKRADIOBUTTON_H
#define CZ_AKRADIOBUTTON_H

#include <CZ/AK/Nodes/AKContainer.h>
#include <CZ/AK/Nodes/AKRoundSolidColor.h>
#include <CZ/AK/Nodes/AKText.h>
#include <CZ/Core/CZSignal.h>
#include <CZ/Core/CZWeak.h>
#include <vector>

/**
 * @brief One of a set of mutually exclusive choices, like macOS's radio buttons.
 * @ingroup AKNodes
 *
 * [(•)][label]
 *
 * The buttons of a set share a Group, wherever they are (e.g. in a column with other controls next
 * to some of them). Clicking one (the circle or the label) selects it, deselects the others and
 * emits the group's onSelected.
 *
 * @code
 * AKRadioButton::Group position;
 * AKRadioButton bottom { "Bottom", position, &row };
 * AKRadioButton right { "Right", position, &row };
 * position.onSelected.subscribe(this, [](size_t index) { ... }); // 0: bottom, 1: right
 * @endcode
 */
class CZ::AKRadioButton : public AKContainer
{
public:
    /** @brief A set of radio buttons: at most one is selected. It must outlive them. */
    class Group : public CZObject
    {
    public:
        static constexpr size_t None { size_t(-1) };

        /** @brief Selects the button at @p index (in creation order; None: no one) without emitting onSelected. */
        void setSelectedIndex(size_t index) noexcept;
        size_t selectedIndex() const noexcept { return m_selected; }

        /** @brief The user selected another button (its index). */
        CZSignal<size_t> onSelected;

    private:
        friend class AKRadioButton;
        std::vector<CZWeak<AKRadioButton>> m_buttons;
        size_t m_selected { None };
    };

    /** @brief Creates it with @p label (empty: just the circle), the next one of @p group. */
    AKRadioButton(const std::string &label, Group &group, AKNode *parent = nullptr) noexcept;

    static constexpr SkScalar CircleSize { 14.f };
    static constexpr SkScalar DotSize    { 6.f };
    static constexpr SkScalar FontSize   { 13.f };

    /** @brief Whether it's the one selected in its group. */
    bool selected() const noexcept { return m_group.selectedIndex() == m_index; }

    /** @brief Dimmed and not clickable while disabled. */
    void setEnabled(bool enabled) noexcept;
    bool enabled() const noexcept { return m_enabled; }

    /** @brief Sets the label (empty: hidden). */
    void setLabel(const std::string &text) noexcept;

    AKRoundSolidColor circle { 0, CZBorderRadius::Make(Int32(CircleSize) / 2), this };
    AKRoundSolidColor dot { 0, CZBorderRadius::Make(Int32(DotSize) / 2), &circle };
    AKText label { "", this };

protected:
    void pointerButtonEvent(const CZPointerButtonEvent &e) override;
    void pointerLeaveEvent(const CZPointerLeaveEvent &e) override;
    void colorSchemeEvent(const CZColorSchemeEvent &e) override;
    /// @cond INTERNAL
    void updateColors() noexcept;
    Group &m_group;
    size_t m_index;
    bool m_enabled { true }, m_pressed { false };
    /// @endcond
};

#endif // CZ_AKRADIOBUTTON_H
