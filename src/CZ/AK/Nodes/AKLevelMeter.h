#ifndef CZ_AKLEVELMETER_H
#define CZ_AKLEVELMETER_H

#include <CZ/AK/Nodes/AKCanvas.h>
#include <CZ/Core/CZAdaptive.h>
#include <span>
#include <vector>

/**
 * @brief An audio level meter: a vertical bar per channel, in dB, with their held peaks.
 * @ingroup AKNodes
 *
 * [▮▮]
 *
 * Green, turning yellow from Style::loudFrom up; a peak that reached 0 dB is red. It doesn't hold nor
 * let levels fall by itself: it shows the ones it's given, and it's only drawn again when they change
 * visibly. It takes no input.
 *
 * For a row of segments, like macOS's input level, see AKLevelIndicator.
 */
class CZ::AKLevelMeter : public AKCanvas
{
public:
    /** @brief How it looks. */
    struct Style
    {
        CZAdaptiveColor track  { 0x1F000000, 0xFF1A1A1A }; ///< Behind the bars
        CZAdaptiveColor normal { 0xFF34C759, 0xFF30D158 };
        CZAdaptiveColor loud   { 0xFFFFCC00, 0xFFFFD60A };
        CZAdaptiveColor clip   { 0xFFFF3B30, 0xFFFF453A }; ///< A peak at 0 dB or more
        float loudFrom { -12.f };                          ///< dB where the bars start to turn loud
        SkScalar gap { 1.f };                              ///< Between bars
        SkScalar inset { 0.f };                            ///< Left empty above and below the bars
    };

    /** @brief Where a level in dB is on a meter: from 0 (the bottom) to 1 (the top). */
    using Scale = float (*)(float db);

    /** @brief The default scale: even, from -60 to 0 dB. */
    static float EvenScale(float db) noexcept;

    AKLevelMeter(AKNode *parent = nullptr) noexcept;

    void setStyle(const Style &style) noexcept;
    const Style &style() const noexcept { return m_style; }

    /** @brief Where each level goes (EvenScale() by default). */
    void setScale(Scale scale) noexcept;

    /**
     * @brief The level of each channel, in dBFS, and their held peaks (empty: not shown).
     *
     * As many bars as @p levels are shown.
     */
    void setLevels(std::span<const float> levels, std::span<const float> peaks = {}) noexcept;

protected:
    void draw(SkCanvas &canvas, const SkSize &size) override;

private:
    /// @cond INTERNAL
    Style m_style;
    Scale m_scale { &EvenScale };
    std::vector<float> m_levels, m_peaks;
    /// @endcond
};

#endif // CZ_AKLEVELMETER_H
