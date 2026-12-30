#ifndef CZ_AKVALUECONTROL_H
#define CZ_AKVALUECONTROL_H

#include <CZ/AK/Nodes/AKCanvas.h>

/**
 * @brief Base of the controls drawn by the app whose value is dragged (faders, knobs…).
 *
 * Subclasses draw() value() and say how far the pointer goes from one end to the other (travel()).
 * The value is dragged from wherever it's pressed, without jumping there, and more slowly with
 * Shift, pressed or released at any moment. A double click or an Alt click emits onReset.
 *
 * For a standard slider, see AKSlider.
 *
 * @ingroup AKNodes
 */
class CZ::AKValueControl : public AKCanvas
{
public:
    /** @brief What it's dragged along. */
    enum class Axis
    {
        Horizontal, ///< To the right, more
        Vertical    ///< Up, more
    };

    AKValueControl(Axis axis, AKNode *parent = nullptr) noexcept : AKCanvas(parent), m_axis(axis) {}

    /** @brief The values at both ends (0 to 1 by default). */
    void setRange(SkScalar min, SkScalar max) noexcept;
    SkScalar min() const noexcept { return m_min; }
    SkScalar max() const noexcept { return m_max; }

    /** @brief Sets the value (clamped to the range), without emitting onValueChanged. */
    void setValue(SkScalar value) noexcept;
    SkScalar value() const noexcept { return m_value; }

    /** @brief How much slower it goes with Shift held (5 times by default). */
    void setFineFactor(SkScalar factor) noexcept { m_fine = factor; }

    /** @brief Whether the user is dragging it. */
    bool dragging() const noexcept { return m_dragging; }

    /** @brief The user changed the value. */
    CZSignal<SkScalar> onValueChanged;

    /** @brief Taken hold of (true) and let go (false), e.g. to write automation or a single undo step meanwhile. */
    CZSignal<bool> onTouch;

    /** @brief A double click or an Alt click: the app sets its default value. */
    CZSignal<> onReset;

protected:
    /** @brief The distance, in points, the pointer is dragged from one end of the range to the other. */
    virtual SkScalar travel() const noexcept = 0;

    /** @brief The value set when @p value is dragged to, e.g. to make it stick to a center. */
    virtual SkScalar snapped(SkScalar value) const noexcept { return value; }

    /** @brief The value changed, whoever changed it. Calls redraw() by default: for controls that show it some other way. */
    virtual void valueChanged() noexcept { redraw(); }

    void pointerButtonEvent(const CZPointerButtonEvent &e) override;
    void pointerMoveEvent(const CZPointerMoveEvent &e) override;

private:
    /// @cond INTERNAL
    SkScalar position() const noexcept;
    Axis m_axis;
    SkScalar m_min { 0.f }, m_max { 1.f }, m_value { 0.f }, m_fine { 5.f };
    SkScalar m_dragValue { 0.f }, m_dragPos { 0.f }; // What's dragged (finer than the value set), and where from
    bool m_dragging { false };
    /// @endcond
};

#endif // CZ_AKVALUECONTROL_H
