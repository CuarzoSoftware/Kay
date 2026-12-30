#include <CZ/AK/Nodes/AKLevelMeter.h>
#include <CZ/AK/Events/AKRenderEvent.h>
#include <CZ/AK/AKDraw.h>
#include <CZ/Ream/RPainter.h>
#include <CZ/Ream/RPass.h>
#include <CZ/skia/effects/SkGradientShader.h>
#include <algorithm>
#include <cmath>

using namespace CZ;

/* The sheet: the bars empty (their tracks) and, after them, full. What's shown is the first with as much
 * of the second over it as each level says. The held peaks are pieces of the full ones too, tinted. */

static constexpr SkScalar PeakLength { 1.5f };

AKLevelMeter::AKLevelMeter(AKNode *parent) noexcept : AKSheetCanvas(parent)
{
    setPassive();
}

float AKLevelMeter::EvenScale(float db) noexcept
{
    return std::clamp((db + 60.f) / 60.f, 0.f, 1.f);
}

void AKLevelMeter::setAxis(Axis axis) noexcept
{
    if (m_axis == axis)
        return;

    m_axis = axis;
    redrawSheet();
}

void AKLevelMeter::setStyle(const Style &style) noexcept
{
    m_style = style;
    redrawSheet();
}

void AKLevelMeter::setScale(Scale scale) noexcept
{
    m_scale = scale ? scale : &EvenScale;
    redrawSheet();
}

SkScalar AKLevelMeter::length() const noexcept
{
    return SkScalar(m_axis == Axis::Vertical ? worldRect().height() : worldRect().width()) - 2.f * m_style.inset;
}

SkIRect AKLevelMeter::strip(size_t channel, SkScalar from, SkScalar to) const noexcept
{
    // Whole points: the space between two bars goes with the second one
    const bool vertical { m_axis == Axis::Vertical };
    const int across { vertical ? worldRect().width() : worldRect().height() };
    const SkScalar size { (SkScalar(across) + m_style.gap) / SkScalar(std::max<size_t>(1, m_levels.size())) };
    const int a0 { channel == 0 ? 0 : int(std::ceil(SkScalar(channel) * size - m_style.gap)) };
    const int a1 { channel + 1 >= m_levels.size() ? across : int(std::ceil(SkScalar(channel + 1) * size - m_style.gap)) };

    if (vertical)
    {
        const SkScalar bottom { SkScalar(worldRect().height()) - m_style.inset };
        return SkIRect::MakeLTRB(a0, int(std::floor(bottom - to)), a1, int(std::ceil(bottom - from)));
    }

    return SkIRect::MakeLTRB(int(std::floor(m_style.inset + from)), a0, int(std::ceil(m_style.inset + to)), a1);
}

void AKLevelMeter::setLevels(std::span<const float> levels, std::span<const float> peaks) noexcept
{
    // Only when something visible changes: most meters sit still most of the time
    const auto same { [this](std::span<const float> a, const std::vector<float> &b) {
        return std::equal(a.begin(), a.end(), b.begin(), b.end(), [this](float x, float y){ return std::abs(m_scale(x) - m_scale(y)) < 0.002f; });
    } };

    if (same(levels, m_levels) && same(peaks, m_peaks))
        return;

    if (levels.size() != m_levels.size())
        redrawSheet();
    else if (const SkScalar h { length() }; h > 0.f)
    {
        // From the old end of each bar to the new one
        for (size_t i = 0; i < levels.size(); i++)
        {
            const SkScalar a { m_scale(m_levels[i]) * h }, b { m_scale(levels[i]) * h };

            if (a != b)
                addDamage(strip(i, std::min(a, b), std::max(a, b)));
        }

        const auto peakDamage { [&](std::span<const float> values) {
            for (size_t i = 0; i < std::min(values.size(), levels.size()); i++)
            {
                const SkScalar end { m_scale(values[i]) * h };
                addDamage(strip(i, end - PeakLength, end));
            }
        } };

        if (!std::equal(peaks.begin(), peaks.end(), m_peaks.begin(), m_peaks.end()))
        {
            peakDamage(m_peaks);
            peakDamage(peaks);
        }

        repaint();
    }

    m_levels.assign(levels.begin(), levels.end());
    m_peaks.assign(peaks.begin(), peaks.end());
}

SkISize AKLevelMeter::sheetSize() const noexcept
{
    return m_axis == Axis::Vertical ? SkISize { worldRect().width() * 2, worldRect().height() } : SkISize { worldRect().width(), worldRect().height() * 2 };
}

void AKLevelMeter::drawSheet(SkCanvas &c, const SkISize &)
{
    const size_t count { m_levels.size() };
    const SkScalar h { length() };

    if (count == 0 || h <= 0.f)
    {
        invisibleRegion.setRect(SkIRect::MakeSize(worldRect().size()));
        return;
    }

    invisibleRegion.setEmpty();
    const bool vertical { m_axis == Axis::Vertical };
    const SkScalar across { SkScalar(vertical ? worldRect().width() : worldRect().height()) };
    const SkScalar start { m_style.inset }, end { start + h };
    const CZColorScheme scheme { colorScheme() };
    const SkColor normal { m_style.normal.resolve(scheme) }, loud { m_style.loud.resolve(scheme) };
    const SkScalar w { (across - m_style.gap * SkScalar(count - 1)) / SkScalar(count) };
    const SkPoint pts[2] { vertical ? SkPoint { 0.f, end } : SkPoint { start, 0.f }, vertical ? SkPoint { 0.f, start } : SkPoint { end, 0.f } };
    const SkColor colors[] { normal, normal, loud };
    const SkScalar stops[] { 0.f, m_scale(m_style.loudFrom), 1.f };
    SkPaint bar;
    bar.setShader(SkGradientShader::MakeLinear(pts, colors, stops, 3, SkTileMode::kClamp));

    for (size_t i = 0; i < count; i++)
    {
        const SkScalar x { SkScalar(i) * (w + m_style.gap) };
        const auto rect { [&](SkScalar offset) {
            return vertical ? SkRect::MakeLTRB(offset + x, start, offset + x + w, end) : SkRect::MakeLTRB(start, offset + x, end, offset + x + w);
        } };
        AKDraw::FillRect(c, rect(0.f), m_style.track.resolve(scheme));
        c.drawRect(rect(across), bar);
    }
}

void AKLevelMeter::drawBar(const AKRenderEvent &e, size_t channel, SkScalar from, SkScalar to) const noexcept
{
    const bool vertical { m_axis == Axis::Vertical };
    const SkIPoint full { vertical ? worldRect().width() : 0, vertical ? 0 : worldRect().height() };
    const auto draw { [&](const SkIRect &r){ drawPiece(e, r.topLeft() + full, r); } };
    auto *painter { e.pass->getPainter() };
    const SkScalar opacity { painter->state().opacity };
    const SkIRect all { strip(channel, from, to) };

    // Pieces are whole points: its ends, if they aren't, are drawn as faint as the part they cover
    const SkScalar base { vertical ? SkScalar(worldRect().height()) - m_style.inset : m_style.inset };
    const SkScalar p0 { vertical ? base - to : base + from }, p1 { vertical ? base - from : base + to };
    int i0 { vertical ? all.top() : all.left() }, i1 { vertical ? all.bottom() : all.right() };
    const auto span { [&](int a, int b){ return vertical ? SkIRect::MakeLTRB(all.left(), a, all.right(), b) : SkIRect::MakeLTRB(a, all.top(), b, all.bottom()); } };
    const auto faint { [&](int at) {
        const SkScalar covered { std::min(p1, SkScalar(at + 1)) - std::max(p0, SkScalar(at)) };

        // Where the bars themselves start in the middle of a point the sheet is already that faint
        if (covered >= 0.99f || covered <= 0.01f || (from <= 0.f && at == (vertical ? i1 - 1 : i0) && i1 - i0 > 1))
            return covered > 0.01f ? false : true;

        painter->setOpacity(opacity * covered);
        draw(span(at, at + 1));
        painter->setOpacity(opacity);
        return true;
    } };

    if (i0 < i1 && faint(i0))
        i0++;

    if (i0 < i1 && faint(i1 - 1))
        i1--;

    if (i0 < i1)
        draw(span(i0, i1));
}

void AKLevelMeter::renderEvent(const AKRenderEvent &e)
{
    const SkScalar h { length() };

    if (m_levels.empty() || h <= 0.f)
        return;

    const CZColorScheme scheme { colorScheme() };
    auto *painter { e.pass->getPainter() };

    if (SkColorGetA(m_style.track.resolve(scheme)) > 0)
        drawPiece(e, { 0, 0 }, SkIRect::MakeSize(worldRect().size()));

    for (size_t i = 0; i < m_levels.size(); i++)
        if (const float level { m_scale(m_levels[i]) }; level > 0.f)
            drawBar(e, i, 0.f, level * h);

    painter->setOption(RPainter::ReplaceImageColor, true);

    for (size_t i = 0; i < std::min(m_peaks.size(), m_levels.size()); i++)
    {
        const float peak { m_scale(m_peaks[i]) };

        if (peak <= 0.01f)
            continue;

        painter->setColor((m_peaks[i] >= 0.f ? m_style.clip : m_peaks[i] > m_style.loudFrom ? m_style.loud : m_style.normal).resolve(scheme));
        drawBar(e, i, std::max(0.01f, peak * h - PeakLength), peak * h);
    }

    painter->setOption(RPainter::ReplaceImageColor, false);
}
