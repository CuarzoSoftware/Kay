#include <CZ/AK/Nodes/AKProgressBar.h>
#include <CZ/AK/AKTheme.h>
#include <algorithm>
#include <cmath>

using namespace CZ;

static constexpr UInt32 StepMs { 16 };
static constexpr SkScalar StepPhase { SkScalar(StepMs) / 1600.f }; // From one side to the other and back
static constexpr SkScalar PieceWidth { 0.3f };                     // Of the bar

AKProgressBar::AKProgressBar(AKNode *parent) noexcept :
    AKContainer(YGFlexDirectionRow, false, parent),
    track(AKTheme::SystemFill, CZBorderRadius::Make(Int32(Height) / 2), this),
    fill(AKTheme::ControlAccent, CZBorderRadius::Make(Int32(Height) / 2), this)
{
    setPassive();
    track.setPassive();
    fill.setPassive();
    layout().setHeight(Height);
    layout().setFlexShrink(0.f);

    for (AKNode *node : { static_cast<AKNode*>(&track), static_cast<AKNode*>(&fill) })
    {
        node->layout().setPositionType(YGPositionTypeAbsolute);
        node->layout().setPosition(YGEdgeLeft, 0.f);
        node->layout().setPosition(YGEdgeTop, 0.f);
        node->layout().setHeight(Height);
    }

    track.layout().setWidthPercent(100.f);
    m_timer.setCallback([this](CZTimer*){ step(); });
    updateFill();
}

void AKProgressBar::setValue(SkScalar value) noexcept
{
    value = std::isfinite(value) ? std::clamp(value, 0.f, 1.f) : 0.f;

    if (value == m_value)
        return;

    m_value = value;
    updateFill();
}

void AKProgressBar::setIndeterminate(bool indeterminate) noexcept
{
    if (indeterminate == m_indeterminate)
        return;

    m_indeterminate = indeterminate;
    m_phase = 0.f;
    indeterminate ? m_timer.start(StepMs) : m_timer.stop();
    updateFill();
}

void AKProgressBar::layoutEvent(const CZLayoutEvent &e)
{
    AKContainer::layoutEvent(e);
    updateFill();
}

void AKProgressBar::updateFill() noexcept
{
    const SkScalar calculated { layout().calculatedWidth() };
    const SkScalar width { std::isfinite(calculated) ? calculated : 0.f };
    SkScalar x { 0.f }, w { 0.f };

    if (m_indeterminate)
    {
        // Slower near the sides
        w = std::round(width * PieceWidth);
        x = std::round((width - w) * (0.5f - 0.5f * std::cos(m_phase * 2.f * SK_ScalarPI)));
    }
    else if (m_value > 0.f)
        w = std::max(Height, std::round(width * m_value)); // Round from the start

    fill.setVisible(w > 0.f);
    fill.layout().setPosition(YGEdgeLeft, x);
    fill.layout().setWidth(w);
}

void AKProgressBar::step() noexcept
{
    if (!m_indeterminate)
        return;

    if (visible())
    {
        m_phase = std::fmod(m_phase + StepPhase, 1.f);
        updateFill();
    }

    m_timer.start(StepMs);
}
