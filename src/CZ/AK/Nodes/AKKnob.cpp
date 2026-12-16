#include <CZ/AK/Nodes/AKKnob.h>
#include <CZ/skia/effects/SkGradientShader.h>
#include <algorithm>
#include <cmath>

using namespace CZ;

// The ring is open at the bottom
static constexpr SkScalar StartAngle { 135.f }, SweepAngle { 270.f };

AKKnob::AKKnob(SkScalar diameter, AKNode *parent) noexcept : AKValueControl(Axis::Vertical, parent)
{
    layout().setWidth(diameter);
    layout().setHeight(diameter);
    layout().setFlexShrink(0.f);

    onReset.subscribe(this, [this]{
        if (!m_default || value() == *m_default)
            return;

        setValue(*m_default);
        onValueChanged.notify(value());
    });
}

void AKKnob::setStyle(const Style &style) noexcept
{
    m_style = style;
    redraw();
}

SkScalar AKKnob::snapped(SkScalar value) const noexcept
{
    return m_default && std::abs(value - *m_default) < m_detent ? *m_default : value;
}

void AKKnob::draw(SkCanvas &c, const SkSize &s)
{
    const SkScalar range { max() - min() };
    Draw(c, { s.width() * 0.5f, s.height() * 0.5f }, std::min(s.width(), s.height()) * 0.5f,
         range > 0.f ? (value() - min()) / range : 0.f, m_style, colorScheme());
}

void AKKnob::Draw(SkCanvas &c, SkPoint center, SkScalar radius, SkScalar value, const Style &style, CZColorScheme scheme) noexcept
{
    value = std::clamp(value, 0.f, 1.f);
    const SkScalar ring { radius - style.ringWidth * 0.5f };
    const SkScalar cap { ring - style.ringWidth * 0.5f - style.ringGap };
    const SkRect arc { SkRect::MakeLTRB(center.x() - ring, center.y() - ring, center.x() + ring, center.y() + ring) };

    SkPaint p;
    p.setAntiAlias(true);

    // The cap, lit from above
    const SkColor colors[2] { style.capTop.resolve(scheme), style.capBottom.resolve(scheme) };

    if (colors[0] == colors[1])
        p.setColor(colors[0]);
    else
    {
        const SkPoint pts[2] { { 0.f, center.y() - ring }, { 0.f, center.y() + ring } };
        p.setShader(SkGradientShader::MakeLinear(pts, colors, nullptr, 2, SkTileMode::kClamp));
    }

    c.drawCircle(center, cap, p);
    p.setShader(nullptr);

    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeCap(style.roundEnds ? SkPaint::kRound_Cap : SkPaint::kButt_Cap);
    p.setStrokeWidth(style.ringWidth);
    p.setColor(style.track.resolve(scheme));
    c.drawArc(arc, StartAngle, SweepAngle, false, p);

    if (!style.showsValue)
        return;

    // From the start, or from the middle
    const SkScalar from { style.bipolar ? 0.5f : 0.f };
    const SkScalar a { std::min(from, value) }, b { std::max(from, value) };
    p.setColor(style.fill.resolve(scheme));

    if (b - a > 0.0025f)
        c.drawArc(arc, StartAngle + SweepAngle * a, SweepAngle * (b - a), false, p);
    else if (style.bipolar && style.centerMark)
        c.drawArc(arc, 268.f, 4.f, false, p);

    const SkScalar angle { SkDegreesToRadians(StartAngle + SweepAngle * value) };
    const SkVector dir { std::cos(angle), std::sin(angle) };
    p.setStrokeCap(SkPaint::kRound_Cap);
    p.setStrokeWidth(style.pointerWidth);
    p.setColor(style.pointer.resolve(scheme));
    c.drawLine(center + dir * (cap * style.pointerStart), center + dir * (cap * style.pointerEnd), p);
}
