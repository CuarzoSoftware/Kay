#ifndef CZ_AKCOLORSWATCH_H
#define CZ_AKCOLORSWATCH_H

#include <CZ/AK/Nodes/AKFontIcon.h>
#include <CZ/AK/Nodes/AKRoundSolidColor.h>
#include <functional>

/**
 * @brief A color to choose, e.g. in a grid of them in a popover.
 * @ingroup AKNodes
 *
 * A circle, with a ring when it's the one in use (setSelected()). SK_ColorTRANSPARENT stands for
 * "none": white, with a red slashed circle.
 */
class CZ::AKColorSwatch : public AKRoundSolidColor
{
public:
    /** @brief Creates it for @p color (shown opaque). */
    AKColorSwatch(SkColor color, AKNode *parent = nullptr) noexcept;

    static constexpr SkScalar Size { 22.f };

    void setSelected(bool selected) noexcept;
    SkColor color() const noexcept { return m_color; }

    /** @brief Clicked: its color. */
    std::function<void(SkColor)> onClick;

    /** @brief What's shown over "none". */
    AKFontIcon none { "block", 18, this };

protected:
    void pointerButtonEvent(const CZPointerButtonEvent &e) override;
    void pointerLeaveEvent(const CZPointerLeaveEvent &e) override;

private:
    SkColor m_color;
    bool m_pressed { false };
};

#endif // CZ_AKCOLORSWATCH_H
