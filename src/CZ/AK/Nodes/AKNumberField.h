#ifndef CZ_AKNUMBERFIELD_H
#define CZ_AKNUMBERFIELD_H

#include <CZ/AK/Nodes/AKContainer.h>
#include <CZ/AK/Nodes/AKPressable.h>
#include <CZ/AK/Nodes/AKTextInput.h>
#include <CZ/Core/CZTimer.h>
#include <functional>
#include <optional>

/**
 * @brief A number that can be typed or changed step by step, like macOS's fields with a stepper.
 * @ingroup AKNodes
 *
 * [ 120.0 ][⌃⌄]
 *
 * - The arrows (repeating while they're held) and the Up and Down keys change it by a step, or by the
 *   coarse or fine one with Shift (setStep()).
 * - A number typed is set with Enter, or once the field loses the keyboard. Escape leaves it as it
 *   was. Both give the keyboard back to the closest parent that takes it (e.g. the window).
 * - Emptied, or with an Alt click on an arrow, it goes to its default value, if it has one
 *   (setDefaultValue()).
 */
class CZ::AKNumberField : public AKContainer
{
public:
    /** @brief Creates it, from @p min to @p max, with @p decimals shown. Its value is @p min. */
    AKNumberField(double min, double max, int decimals = 0, AKNode *parent = nullptr) noexcept;

    static constexpr SkScalar DefaultWidth { 60.f }; ///< Of the field

    /** @brief The smallest and the greatest value. */
    void setRange(double min, double max) noexcept;
    double min() const noexcept { return m_min; }
    double max() const noexcept { return m_max; }

    /** @brief Sets the value (in the range, rounded to the decimals shown), without emitting onValueChanged. */
    void setValue(double value) noexcept;
    double value() const noexcept { return m_value; }

    /** @brief How much the arrows change it, and how much with Shift (both 1 by default). */
    void setStep(double step, double shiftStep) noexcept { m_step = step; m_shiftStep = shiftStep; }

    /**
     * @brief Shows the value as other text than a number, and reads it back when it's typed.
     *
     * E.g. a time of the day as minutes (from 0 to 1439), shown as "07:30": @p parse returns
     * nullopt for text it can't read (the value then stays). Both empty: a number again.
     */
    void setFormat(std::function<std::string(double value)> format,
                   std::function<std::optional<double>(const std::string &text)> parse) noexcept;

    /**
     * @brief The arrows and keys go around the range instead of stopping at its ends (off by
     *        default): past the greatest value comes the smallest (e.g. 23:45, 00:00 of a time).
     */
    void setWraps(bool wraps) noexcept { m_wraps = wraps; }
    bool wraps() const noexcept { return m_wraps; }

    /** @brief See the class description (none by default). */
    void setDefaultValue(std::optional<double> value) noexcept { m_default = value; }
    std::optional<double> defaultValue() const noexcept { return m_default; }

    /** @brief The width of the field, without the arrows. */
    void setFieldWidth(SkScalar width) noexcept { input.layout().setWidth(width); }

    /** @brief Dimmed and doesn't take input while disabled. */
    void setEnabled(bool enabled) noexcept;
    bool enabled() const noexcept { return m_enabled; }

    /** @brief Sets what's being typed, if anything, as Enter does (it keeps the keyboard). */
    void commit() noexcept;

    /** @brief The user changed it. */
    CZSignal<double> onValueChanged;

    /** @brief Enter, once the number typed was set (e.g. to do what the dialog's default button does). */
    CZSignal<> onSubmit;

    AKTextInput input { "", this };
    AKContainer stepper { YGFlexDirectionColumn, false, this };

private:
    /// @cond INTERNAL
    class Arrow final : public AKPressable
    {
    public:
        Arrow(AKNumberField &field, bool up) noexcept;

    protected:
        void updateState() noexcept override;
        void pointerButtonEvent(const CZPointerButtonEvent &e) override;

    private:
        AKNumberField &m_field;
        AKFontIcon m_icon;
        CZTimer m_repeat;
        bool m_up;
    };

    void change(double value) noexcept; // By the user
    void step(bool up) noexcept;
    void reset() noexcept;
    void leave() noexcept;
    void focusParent() noexcept;
    void updateText() noexcept;
    double normalized(double value) const noexcept;

    double m_min, m_max, m_value, m_step { 1.0 }, m_shiftStep { 1.0 };
    std::optional<double> m_default;
    std::function<std::string(double)> m_format;
    std::function<std::optional<double>(const std::string&)> m_parse;
    int m_decimals;
    bool m_enabled { true }, m_typed { false }, m_wraps { false };
    Arrow m_up { *this, true }, m_down { *this, false };
    /// @endcond
};

#endif // CZ_AKNUMBERFIELD_H
