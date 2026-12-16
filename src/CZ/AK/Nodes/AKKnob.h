#ifndef CZ_AKKNOB_H
#define CZ_AKKNOB_H

#include <CZ/AK/Nodes/AKValueControl.h>
#include <CZ/Core/CZAdaptive.h>
#include <optional>

/**
 * @brief A knob: a ring open at the bottom, filled up to its value, around a cap with a pointer.
 * @ingroup AKNodes
 *
 * Dragged up and down (Shift: finer, see AKValueControl). A double click or an Alt click sets its
 * default value, if it has one (setDefaultValue()), as if it was dragged there.
 *
 * Views that draw all their controls by themselves can draw one with Draw().
 *
 * @code
 * AKKnob pan { 24.f, &strip };
 * pan.setRange(-1.f, 1.f);
 * pan.setDefaultValue(0.f);
 * pan.setDetent(0.04f);
 * @endcode
 */
class CZ::AKKnob : public AKValueControl
{
public:
    /** @brief How it looks. Sizes are in points. */
    struct Style
    {
        CZAdaptiveColor track   { 0x1F000000, 0x26FFFFFF }; ///< The ring
        CZAdaptiveColor fill    { 0xFF007AFF, 0xFF007AFF }; ///< The ring up to the value
        CZAdaptiveColor capTop  { 0xFFFFFFFF, 0xFF4A4A4C }; ///< The cap's color at the top...
        CZAdaptiveColor capBottom { 0xFFE9E9EB, 0xFF2C2C2E }; ///< ...and at the bottom
        CZAdaptiveColor pointer { 0xFF3C3C43, 0xFFFFFFFF };
        SkScalar ringWidth { 3.f };
        SkScalar ringGap { 1.f };                    ///< Between the ring and the cap
        SkScalar pointerWidth { 2.f };
        SkScalar pointerStart { 0.35f }, pointerEnd { 0.85f }; ///< From the center (0) to the cap's edge (1)
        bool roundEnds { true };                     ///< The ends of the ring
        bool bipolar { false };                      ///< Filled from the top (the middle of the range), not from the start
        bool centerMark { false };                   ///< Bipolar, in the middle: a small mark instead of nothing
        bool showsValue { true };                    ///< The fill and the pointer (e.g. not while disabled)
    };

    /** @brief Creates it, as wide and tall as @p diameter. */
    AKKnob(SkScalar diameter, AKNode *parent = nullptr) noexcept;

    /** @brief Changes how it looks. */
    void setStyle(const Style &style) noexcept;
    const Style &style() const noexcept { return m_style; }

    /** @brief The value of a double click or an Alt click (none by default). */
    void setDefaultValue(std::optional<SkScalar> value) noexcept { m_default = value; }
    std::optional<SkScalar> defaultValue() const noexcept { return m_default; }

    /** @brief Sticks to the default value while it's dragged closer than @p distance to it (0, the default: never). */
    void setDetent(SkScalar distance) noexcept { m_detent = distance; }

    /** @brief How far the pointer goes from one end of the range to the other, in points (150 by default). */
    void setTravel(SkScalar travel) noexcept { m_travel = travel; }

    /**
     * @brief Draws a knob in a canvas.
     *
     * @param center Its center.
     * @param radius From the center to its outer edge.
     * @param value  From 0 to 1.
     * @param scheme The colors of @p style used.
     */
    static void Draw(SkCanvas &canvas, SkPoint center, SkScalar radius, SkScalar value, const Style &style,
                     CZColorScheme scheme = CZColorScheme::Dark) noexcept;

protected:
    void draw(SkCanvas &canvas, const SkSize &size) override;
    SkScalar travel() const noexcept override { return m_travel; }
    SkScalar snapped(SkScalar value) const noexcept override;

private:
    /// @cond INTERNAL
    Style m_style;
    std::optional<SkScalar> m_default;
    SkScalar m_detent { 0.f }, m_travel { 150.f };
    /// @endcond
};

#endif // CZ_AKKNOB_H
