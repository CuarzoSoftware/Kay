#include <CZ/AK/Nodes/AKLevelMeter.h>
#include <CZ/AK/AKDraw.h>
#include <CZ/skia/effects/SkGradientShader.h>
#include <algorithm>
#include <cmath>

using namespace CZ;

AKLevelMeter::AKLevelMeter(AKNode *parent) noexcept : AKCanvas(parent)
{
    setPassive();
}

float AKLevelMeter::EvenScale(float db) noexcept
{
    return std::clamp((db + 60.f) / 60.f, 0.f, 1.f);
}

void AKLevelMeter::setStyle(const Style &style) noexcept
{
    m_style = style;
    redraw();
}

void AKLevelMeter::setScale(Scale scale) noexcept
{
    m_scale = scale ? scale : &EvenScale;
    redraw();
}

void AKLevelMeter::setLevels(std::span<const float> levels, std::span<const float> peaks) noexcept
{
    // Only when something visible changes: most meters sit still most of the time
    const auto same { [this](std::span<const float> a, const std::vector<float> &b) {
        return std::equal(a.begin(), a.end(), b.begin(), b.end(), [this](float x, float y){ return std::abs(m_scale(x) - m_scale(y)) < 0.002f; });
    } };

    if (same(levels, m_levels) && same(peaks, m_peaks))
        return;

    m_levels.assign(levels.begin(), levels.end());
    m_peaks.assign(peaks.begin(), peaks.end());
    redraw();
}

void AKLevelMeter::draw(SkCanvas &c, const SkSize &s)
{
    const size_t count { m_levels.size() };
    const SkScalar top { m_style.inset }, bottom { s.height() - m_style.inset }, h { bottom - top };

    if (count == 0 || h <= 0.f)
        return setInvisible();

    const CZColorScheme scheme { colorScheme() };
    const SkColor normal { m_style.normal.resolve(scheme) }, loud { m_style.loud.resolve(scheme) };
    const SkScalar w { (s.width() - m_style.gap * SkScalar(count - 1)) / SkScalar(count) };
    const SkPoint pts[2] { { 0.f, bottom }, { 0.f, top } };
    const SkColor colors[] { normal, normal, loud };
    const SkScalar stops[] { 0.f, m_scale(m_style.loudFrom), 1.f };
    SkPaint bar;
    bar.setShader(SkGradientShader::MakeLinear(pts, colors, stops, 3, SkTileMode::kClamp));

    for (size_t i = 0; i < count; i++)
    {
        const SkScalar x { SkScalar(i) * (w + m_style.gap) };
        AKDraw::FillRect(c, SkRect::MakeXYWH(x, top, w, h), m_style.track.resolve(scheme));

        if (const float level { m_scale(m_levels[i]) }; level > 0.f)
            c.drawRect(SkRect::MakeLTRB(x, bottom - level * h, x + w, bottom), bar);

        if (i >= m_peaks.size())
            continue;

        if (const float peak { m_scale(m_peaks[i]) }; peak > 0.01f)
            AKDraw::FillRect(c, SkRect::MakeXYWH(x, std::max(top, bottom - peak * h), w, 1.5f),
                             m_peaks[i] >= 0.f ? m_style.clip.resolve(scheme) : m_peaks[i] > m_style.loudFrom ? loud : normal);
    }
}
