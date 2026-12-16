#ifndef CZ_AKPRESSABLE_H
#define CZ_AKPRESSABLE_H

#include <CZ/AK/Nodes/AKRoundSolidColor.h>
#include <CZ/Core/CZSignal.h>

/**
 * @brief A rounded area that can be clicked: the base of borderless buttons and clickable rows.
 * @ingroup AKNodes
 *
 * It keeps the hovered, pressed and enabled states and emits onClick when the left button is
 * released over it after being pressed there. Leaving it while pressed cancels the click.
 *
 * By default it's transparent, with AKTheme::ControlHoverFill while hovered and
 * AKTheme::ControlPressedFill while pressed. Subclasses override updateState() to show the states
 * some other way, and clicked() to do something before (or instead of) emitting onClick.
 *
 * Nodes added to it on which clicks should count as its own (e.g. its icon) must be passive, see
 * AKNode::setPassive().
 *
 * For a bordered or filled push button see AKButton.
 */
class CZ::AKPressable : public AKRoundSolidColor
{
public:
    /** @brief Creates it, with its corners rounded by @p borderRadius. */
    AKPressable(CZBorderRadius borderRadius, AKNode *parent = nullptr) noexcept;

    /** @brief Disabled, it doesn't highlight nor emit onClick. Enabled by default. */
    void setEnabled(bool enabled) noexcept;
    /** @brief Whether it can be clicked, see setEnabled(). */
    bool enabled() const noexcept { return m_enabled; }

    /** @brief Whether the pointer is over it (always false while disabled). */
    bool hovered() const noexcept { return m_hovered; }

    /** @brief Whether the left button is down, pressed over it. */
    bool pressed() const noexcept { return m_pressed; }

    /** @brief Clicked: the release event (e.g. to grab a menu's popup with it). It can destroy the node. */
    CZSignal<const CZPointerButtonEvent&> onClick;

protected:
    /** @brief One of enabled(), hovered() or pressed() changed. Sets the fill by default. */
    virtual void updateState() noexcept;

    /** @brief enabled() changed, called before updateState(). E.g. to dim the content. */
    virtual void enabledChanged() noexcept {}

    /** @brief Whether the press @p event starts a click. True by default. */
    virtual bool acceptsPress(const CZPointerButtonEvent &event) noexcept;

    /** @brief It was clicked. Emits onClick by default. */
    virtual void clicked(const CZPointerButtonEvent &event) noexcept;

    void pointerEnterEvent(const CZPointerEnterEvent &e) override;
    void pointerLeaveEvent(const CZPointerLeaveEvent &e) override;
    void pointerButtonEvent(const CZPointerButtonEvent &e) override;

private:
    bool m_enabled { true }, m_hovered { false }, m_pressed { false };
};

#endif // CZ_AKPRESSABLE_H
