#pragma once

#include <atomic>
#include <cstdint>

namespace Gardner
{
// Skyrim wants to put a copy somewhere else, mostly for a script of this save, and HookSetPosition does not let it. That can come from
// any thread, and the newest one counts. A space is an interior or a land, or zero if nobody has told.
struct MoveQueue
{
    struct Order
    {
        bool Moved{};
        bool Back{};  // after that, the place where the copy is was named again
        bool Exact{}; // with its own numbers, so it can also be the engine that repeats them
        float X{}, Y{}, Z{};
        uint32_t Space{}, BackSpace{};
        uint32_t Number{}; // how many the game has asked for so far
    };

    // From where the copy is to where it shall be, and when (in milliseconds)
    void Note(float aX, float aY, float aZ, uint32_t aSpace, float aToX, float aToY, float aToZ, uint32_t aToSpace, double aNow) noexcept
    {
        const auto beyond = [](float x, float y, float z, float aFar) { return x * x + y * y + z * z >= aFar * aFar; };
        const bool stays = (!aToSpace || aToSpace == aSpace) && !beyond(aToX - aX, aToY - aY, aToZ - aZ, 512.f);
        // The engine sets a position for many reasons, so a small step only means something if it names the place.
        if (stays && !aToSpace)
            return;
        Lock();
        if (stays)
        {
            // Two in one moment that name the same space are one move that comes by twice. Nobody reads this while a copy sleeps or
            // falls, so the first one can also be from long ago.
            if (!m_order.Moved || m_order.Space != aToSpace || aNow > m_movedAt + 5.)
            {
                m_order.Back = true;
                m_order.Exact = !beyond(aToX - aX, aToY - aY, aToZ - aZ, 8.f);
                m_order.BackSpace = aToSpace;
            }
        }
        else
        {
            // One move can come by here twice, and only once with the space.
            if (!m_order.Moved || aToSpace || beyond(aToX - m_order.X, aToY - m_order.Y, aToZ - m_order.Z, 512.f))
                m_order.Space = aToSpace;
            m_order.Moved = true;
            m_order.Back = false;
            m_order.X = aToX;
            m_order.Y = aToY;
            m_order.Z = aToZ;
            ++m_order.Number;
            m_movedAt = aNow;
        }
        Unlock();
    }

    [[nodiscard]] Order Take() noexcept
    {
        Lock();
        const Order order = m_order;
        m_order.Moved = m_order.Back = false;
        Unlock();
        return order;
    }

private:
    // Nobody holds it for longer than a few lines.
    void Lock() noexcept { while (std::atomic_ref(m_lock).exchange(true, std::memory_order_acquire)) {} }
    void Unlock() noexcept { std::atomic_ref(m_lock).store(false, std::memory_order_release); }

    bool m_lock{};
    double m_movedAt{};
    Order m_order{};
};
}
