#ifndef CZ_AKFINEDRAG_H
#define CZ_AKFINEDRAG_H

#include <CZ/AK/AK.h>
#include <CZ/skia/core/SkPoint.h>

/**
 * @brief How far something was dragged, more slowly while a key is held (Shift, usually).
 *
 * The distance is added up as the pointer moves, so the key can be pressed or released in the middle
 * of the drag without what's dragged jumping. Values are then calculated from where they were when
 * the drag started:
 *
 * @code
 * // On press
 * m_from = value();
 * m_drag.start(pointerPos());
 *
 * // On move
 * setValue(m_from + m_drag.move(pointerPos(), Shift()).x() / width);
 * @endcode
 *
 * AKValueControl does this by itself.
 */
class CZ::AKFineDrag
{
public:
    /** @brief @p factor: how much slower it goes while fine. */
    constexpr explicit AKFineDrag(SkScalar factor = 10.f) noexcept : m_factor(factor) {}

    /** @brief The drag starts at @p pos. */
    void start(SkPoint pos) noexcept
    {
        m_last = pos;
        m_offset = {};
    }

    /** @brief The pointer is at @p pos now, @p fine: slower. Returns offset(). */
    SkPoint move(SkPoint pos, bool fine) noexcept
    {
        m_offset += (pos - m_last) * (fine ? 1.f / m_factor : 1.f);
        m_last = pos;
        return m_offset;
    }

    /** @brief How far it was dragged since start(). */
    SkPoint offset() const noexcept { return m_offset; }

    /** @brief The same, along both axes at once: to the right and up it's more (knobs). */
    SkScalar travel() const noexcept { return m_offset.x() - m_offset.y(); }

private:
    SkPoint m_last {}, m_offset {};
    SkScalar m_factor;
};

#endif // CZ_AKFINEDRAG_H
