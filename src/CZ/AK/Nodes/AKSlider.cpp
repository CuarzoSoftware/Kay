#include <CZ/AK/Nodes/AKSlider.h>
#include <CZ/AK/AKScene.h>
#include <CZ/AK/AKApp.h>
#include <CZ/AK/AKTheme.h>
#include <CZ/Core/Events/CZLayoutEvent.h>
#include <CZ/Core/Events/CZPointerButtonEvent.h>
#include <CZ/Core/Events/CZPointerMoveEvent.h>
#include <linux/input-event-codes.h>
#include <algorithm>
#include <cmath>

using namespace CZ;

AKSlider::AKSlider(AKNode *parent) noexcept :
    AKContainer(YGFlexDirectionRow, false, parent),
    m_track(0, CZBorderRadius::Make(0), this),
    m_fill(0, CZBorderRadius::Make(0), this),
    m_icon(this),
    m_knob(0, CZBorderRadius::Make(0), this)
{
    layout().setHeight(22.f);

    // The parts take no input: the slider gets it all.
    for (AKNode *part : std::initializer_list<AKNode*>{ &m_track, &m_fill, &m_icon, &m_knob })
    {
        part->setPassive();
        part->layout().setPositionType(YGPositionTypeAbsolute);
    }

    m_track.layout().setPosition(YGEdgeLeft, 0.f);
    m_track.layout().setPosition(YGEdgeTop, 0.f);
    m_track.layout().setWidthPercent(100.f);
    m_track.layout().setHeightPercent(100.f);
    m_fill.layout().setPosition(YGEdgeLeft, 0.f);
    m_fill.layout().setPosition(YGEdgeTop, 0.f);
    m_fill.layout().setHeightPercent(100.f);
    m_knob.layout().setPosition(YGEdgeTop, 0.f);
    m_knob.layout().setHeightPercent(100.f);

    m_icon.setVisible(false);
    m_icon.setSizeMode(AKImageFrame::SizeMode::Contain);
    m_icon.setAlignment(CZAlignCenter);
    m_icon.enableReplaceImageColor(true);
    m_knob.setStrokeWidth(1);

    updateColors();
    updateGeometry();
}

bool AKSlider::setValue(SkScalar value) noexcept
{
    value = std::clamp(value, 0.f, 1.f);

    if (m_dragging || value == m_value)
        return false;

    m_value = value;
    updateGeometry();
    return true;
}

void AKSlider::setIcon(std::shared_ptr<RImage> icon) noexcept
{
    m_icon.setImage(icon);
    m_hasIcon = icon != nullptr;
    m_icon.setVisible(m_hasIcon && m_style == Style::Pill);
}

void AKSlider::setIconProvider(AKImageFrame::ImageProvider provider) noexcept
{
    m_hasIcon = provider != nullptr;
    m_icon.setVisible(m_hasIcon && m_style == Style::Pill);
    m_icon.setImageProvider(std::move(provider));
}

void AKSlider::setStyle(Style style) noexcept
{
    if (m_style == style)
        return;

    m_style = style;

    // Each style's default colors (unless the user chose them)
    if (!m_customColors)
    {
        if (style == Style::Linear)
        {
            m_trackColor = CZAdaptiveColor(0x1F000000, 0x26FFFFFF);
            m_fillColor = AKTheme::ControlAccent;
        }
        else
        {
            m_trackColor = CZAdaptiveColor(0x1F000000, 0x2EFFFFFF);
            m_fillColor = CZAdaptiveColor(0xFFFFFFFF, 0xFFE8E8E8);
        }
    }

    for (auto &tick : m_ticks)
        tick->setVisible(style == Style::Linear);

    updateColors();
    updateGeometry();
}

void AKSlider::setTicks(const std::vector<SkScalar> &values) noexcept
{
    setTickCount(UInt32(values.size()));
    m_tickValues = values;
    updateGeometry();
}

void AKSlider::setFillOrigin(SkScalar origin) noexcept
{
    m_fillOrigin = std::clamp(origin, 0.f, 1.f);
    updateGeometry();
}

SkScalar AKSlider::tickValue(size_t i) const noexcept
{
    const size_t n { m_ticks.size() };
    return i < m_tickValues.size() ? m_tickValues[i] : n == 1 ? 0.5f : SkScalar(i) / SkScalar(n - 1);
}

void AKSlider::setTickCount(UInt32 count) noexcept
{
    m_tickValues.clear();

    if (count == m_ticks.size())
        return updateGeometry();

    while (m_ticks.size() > count)
        m_ticks.pop_back();

    while (m_ticks.size() < count)
    {
        auto &tick { m_ticks.emplace_back(std::make_unique<AKRoundSolidColor>(0, CZBorderRadius::Make(1), this)) };
        tick->setPassive();
        tick->layout().setPositionType(YGPositionTypeAbsolute);
        tick->setVisible(m_style == Style::Linear);
    }

    updateColors();
    updateGeometry();
}

void AKSlider::setTrackColor(CZAdaptiveColor color) noexcept { m_trackColor = color; m_customColors = true; updateColors(); }
void AKSlider::setFillColor(CZAdaptiveColor color) noexcept { m_fillColor = color; m_customColors = true; updateColors(); }
void AKSlider::setTickColor(CZAdaptiveColor color) noexcept { m_tickColor = color; updateColors(); }
void AKSlider::setKnobColor(CZAdaptiveColor color) noexcept { m_knobColor = color; updateColors(); }
void AKSlider::setIconColor(CZAdaptiveColor color) noexcept { m_iconColor = color; updateColors(); }

void AKSlider::updateColors() noexcept
{
    m_track.setBackgroundColor(m_trackColor);
    m_fill.setBackgroundColor(m_fillColor);
    m_knob.setBackgroundColor(m_knobColor);
    m_knob.setStrokeColor(m_knobStroke);
    m_icon.setColor(m_iconColor);

    for (auto &tick : m_ticks)
        tick->setBackgroundColor(m_tickColor);
}

void AKSlider::updateGeometry() noexcept
{
    const SkScalar w { layout().calculatedWidth() }, h { layout().calculatedHeight() };

    if (!(w > 0.f) || !(h > 0.f))
        return;

    if (m_style == Style::Linear)
    {
        // A thin track through the knob's middle, from its center at 0 to its center at 1
        constexpr SkScalar TrackHeight { 4.f }, TickWidth { 2.f };
        const SkScalar knobX { std::round(m_value * (w - h)) };
        const SkScalar trackY { std::round((h - TrackHeight) / 2.f) };
        const Int32 radius { Int32(TrackHeight / 2.f) };

        m_track.setBorderRadius(CZBorderRadius::Make(radius));
        m_fill.setBorderRadius(CZBorderRadius::Make(radius));
        m_knob.setBorderRadius(CZBorderRadius::Make(Int32(h / 2.f)));
        m_track.layout().setPosition(YGEdgeLeft, h / 2.f - radius);
        m_track.layout().setPosition(YGEdgeTop, trackY);
        m_track.layout().setWidth(w - h + 2.f * radius);
        m_track.layout().setHeight(TrackHeight);
        const SkScalar originX { std::round(m_fillOrigin * (w - h)) };
        m_fill.layout().setPosition(YGEdgeLeft, h / 2.f - radius + std::min(originX, knobX));
        m_fill.layout().setPosition(YGEdgeTop, trackY);
        m_fill.layout().setWidth(std::abs(knobX - originX) + 2.f * radius);
        m_fill.layout().setHeight(TrackHeight);
        m_knob.layout().setPosition(YGEdgeLeft, knobX);
        m_knob.layout().setWidth(h);
        m_icon.setVisible(false);

        // Ticks across the track, under the knob
        const SkScalar tickHeight { std::round(h * 0.45f) };
        const size_t n { m_ticks.size() };

        for (size_t i = 0; i < n; i++)
        {
            const SkScalar x { h / 2.f - TickWidth / 2.f + (w - h) * tickValue(i) };
            m_ticks[i]->layout().setPosition(YGEdgeLeft, std::round(x));
            m_ticks[i]->layout().setPosition(YGEdgeTop, std::round((h - tickHeight) / 2.f));
            m_ticks[i]->layout().setWidth(TickWidth);
            m_ticks[i]->layout().setHeight(tickHeight);
            m_ticks[i]->insertBefore(&m_knob);
        }

        return;
    }

    // Pill: back to the full size parts (e.g. it was Linear)
    m_track.layout().setPosition(YGEdgeLeft, 0.f);
    m_track.layout().setPosition(YGEdgeTop, 0.f);
    m_track.layout().setWidthPercent(100.f);
    m_track.layout().setHeightPercent(100.f);
    m_fill.layout().setPosition(YGEdgeLeft, 0.f);
    m_fill.layout().setPosition(YGEdgeTop, 0.f);
    m_fill.layout().setHeightPercent(100.f);
    m_icon.setVisible(m_hasIcon);

    // The knob travels over [0, w - h]; the fill reaches its right end (never shorter than the knob).
    const SkScalar knobX { std::round(m_value * (w - h)) };
    const Int32 radius { Int32(h / 2.f) };

    m_track.setBorderRadius(CZBorderRadius::Make(radius));
    m_fill.setBorderRadius(CZBorderRadius::Make(radius));
    m_knob.setBorderRadius(CZBorderRadius::Make(radius));
    m_fill.layout().setWidth(knobX + h);
    m_knob.layout().setPosition(YGEdgeLeft, knobX);
    m_knob.layout().setWidth(h);

    // The icon at the left end, inside the knob-sized area (under the knob when the value is 0).
    const SkScalar iconSize { std::round(h * 0.6f) };
    m_icon.layout().setPosition(YGEdgeLeft, std::round((h - iconSize) / 2.f) + 2.f);
    m_icon.layout().setPosition(YGEdgeTop, std::round((h - iconSize) / 2.f));
    m_icon.layout().setWidth(iconSize);
    m_icon.layout().setHeight(iconSize);
    m_icon.insertBefore(&m_knob);
}

void AKSlider::setValueByPointer() noexcept
{
    const SkIRect r { worldRect() };
    const SkScalar h { SkScalar(r.height()) };
    const SkScalar range { SkScalar(r.width()) - h };

    if (range <= 0.f)
        return;

    // The knob's center follows the cursor.
    const SkScalar x { AKApp::Get()->pointer().pos().x() - r.x() - h / 2.f };
    changeValue(x / range);
}

void AKSlider::changeValue(SkScalar value) noexcept
{
    value = std::clamp(value, 0.f, 1.f);

    if (value == m_value)
        return;

    m_value = value;
    m_changedWhileDragging = true;
    updateGeometry();
    onValueChanged.notify(m_value);
}

void AKSlider::layoutEvent(const CZLayoutEvent &e)
{
    AKContainer::layoutEvent(e);

    if (e.changes.has(CZLayoutChangeSize))
        updateGeometry();
}

void AKSlider::pointerButtonEvent(const CZPointerButtonEvent &e)
{
    AKContainer::pointerButtonEvent(e);

    if (e.button != BTN_LEFT)
        return;

    if (e.pressed)
    {
        m_dragging = true;
        m_changedWhileDragging = false;

        grabPointer(true);

        // Back to its default value: dragging goes on once the pointer moves
        if (m_default && m_doubleClick.press())
            changeValue(*m_default);
        else
            setValueByPointer();
    }
    else if (m_dragging)
    {
        if (m_snaps && m_ticks.size() > 1)
        {
            SkScalar closest { tickValue(0) };

            for (size_t i = 1; i < m_ticks.size(); i++)
                if (std::abs(tickValue(i) - m_value) < std::abs(closest - m_value))
                    closest = tickValue(i);

            changeValue(closest);
        }

        m_dragging = false;
        grabPointer(false);

        if (m_changedWhileDragging)
            onReleased.notify(m_value);
    }
}

void AKSlider::pointerMoveEvent(const CZPointerMoveEvent &e)
{
    AKContainer::pointerMoveEvent(e);

    if (m_dragging)
        setValueByPointer();
}
