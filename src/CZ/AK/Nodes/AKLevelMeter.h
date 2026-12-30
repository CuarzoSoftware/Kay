#ifndef CZ_AKLEVELMETER_H
#define CZ_AKLEVELMETER_H

#include <CZ/AK/Nodes/AKSheetCanvas.h>
#include <CZ/Core/CZAdaptive.h>
#include <span>
#include <vector>

/**
 * @brief An audio level meter: a bar per channel, in dB, with their held peaks.
 * @ingroup AKNodes
 *
 * [▮▮]
 *
 * Green, turning yellow from Style::loudFrom up; a peak that reached 0 dB is red. It doesn't hold nor
 * let levels fall by itself: it shows the ones it's given, and only what changes visibly is drawn again.
 * It takes no input.
 *
 * For a row of segments, like macOS's input level, see AKLevelIndicator.
 */
class CZ::AKLevelMeter : public AKSheetCanvas
{
public:
    /** @brief Where the bars grow. */
    enum class Axis
    {
        Vertical,  ///< Up, side by side (the default)
        Horizontal ///< To the right, one under the other
    };

    /** @brief How it looks. */
    struct Style
    {
        CZAdaptiveColor track  { 0x1F000000, 0xFF1A1A1A }; ///< Behind the bars (transparent: not drawn)
        CZAdaptiveColor normal { 0xFF34C759, 0xFF30D158 };
        CZAdaptiveColor loud   { 0xFFFFCC00, 0xFFFFD60A };
        CZAdaptiveColor clip   { 0xFFFF3B30, 0xFFFF453A }; ///< A peak at 0 dB or more
        float loudFrom { -12.f };                          ///< dB where the bars start to turn loud
        SkScalar gap { 1.f };                              ///< Between bars
        SkScalar inset { 0.f };                            ///< Left empty at both ends of the bars
    };

    /** @brief Where a level in dB is on a meter: from 0 (where the bars start) to 1 (their other end). */
    using Scale = float (*)(float db);

    /** @brief The default scale: even, from -60 to 0 dB. */
    static float EvenScale(float db) noexcept;

    AKLevelMeter(AKNode *parent = nullptr) noexcept;

    void setAxis(Axis axis) noexcept;
    Axis axis() const noexcept { return m_axis; }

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
    SkISize sheetSize() const noexcept override;
    void drawSheet(SkCanvas &canvas, const SkISize &size) override;
    void renderEvent(const AKRenderEvent &event) override;

private:
    /// @cond INTERNAL
    SkScalar length() const noexcept;                                               // Of the bars
    SkIRect strip(size_t channel, SkScalar from, SkScalar to) const noexcept;       // Part of a bar, from where it starts
    void drawBar(const AKRenderEvent &event, size_t channel, SkScalar from, SkScalar to) const noexcept;
    Axis m_axis { Axis::Vertical };
    Style m_style;
    Scale m_scale { &EvenScale };
    std::vector<float> m_levels, m_peaks;
    /// @endcond
};

#endif // CZ_AKLEVELMETER_H
