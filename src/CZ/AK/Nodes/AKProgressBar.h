#ifndef CZ_AKPROGRESSBAR_H
#define CZ_AKPROGRESSBAR_H

#include <CZ/AK/Nodes/AKContainer.h>
#include <CZ/AK/Nodes/AKRoundSolidColor.h>
#include <CZ/Core/CZTimer.h>

/**
 * @brief How much of a task is done, like macOS's progress bars.
 * @ingroup AKNodes
 *
 * [━━━━━━━──────────]
 *
 * It fills from the left as value() goes from 0 to 1. While how much is left isn't known, a piece
 * of it goes from side to side instead (see setIndeterminate()). It takes the width it's given
 * (e.g. of the column it's in).
 */
class CZ::AKProgressBar : public AKContainer
{
public:
    AKProgressBar(AKNode *parent = nullptr) noexcept;

    static constexpr SkScalar Height { 6.f };

    /** @brief How much is done, clamped to [0, 1]. */
    void setValue(SkScalar value) noexcept;
    SkScalar value() const noexcept { return m_value; }

    /** @brief How much is left isn't known (false by default). The value is kept meanwhile. */
    void setIndeterminate(bool indeterminate) noexcept;
    bool indeterminate() const noexcept { return m_indeterminate; }

    /** @brief The filled part's color (the accent color by default). */
    void setFillColor(CZAdaptiveColor color) noexcept { fill.setBackgroundColor(color); }

    /** @brief The rest's color. */
    void setTrackColor(CZAdaptiveColor color) noexcept { track.setBackgroundColor(color); }

    AKRoundSolidColor track;
    AKRoundSolidColor fill;

protected:
    void layoutEvent(const CZLayoutEvent &e) override;

private:
    /// @cond INTERNAL
    void updateFill() noexcept;
    void step() noexcept;
    CZTimer m_timer;
    SkScalar m_value { 0.f }, m_phase { 0.f };
    bool m_indeterminate { false };
    /// @endcond
};

#endif // CZ_AKPROGRESSBAR_H
