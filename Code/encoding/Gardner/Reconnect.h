#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace Gardner
{
// When a lost connection is tried again without anybody asking for it. Whoever leaves on purpose, is turned away by the server or
// loads another save stays where they are. The server can need a while until it gives the old place free, and a router until it is
// back, so the waits grow. After the last one the player has to press Connect themselves.
struct Reconnect
{
    static constexpr std::array<uint32_t, 7> kWaits{2'000, 4'000, 8'000, 12'000, 20'000, 30'000, 40'000};
    static constexpr uint64_t kFresh = 60'000; // this long after coming back the party's invitation is taken without asking

    [[nodiscard]] bool Active() const noexcept { return m_active; }

    // The connection has broken off in the middle of the game.
    // If it does so again right after coming back, the waits go on growing, so that nobody knocks at the same door for ever.
    bool Lost(uint64_t aNow) noexcept
    {
        m_tries = Fresh(aNow) ? m_tries : 0;
        m_freshUntil = 0;
        m_active = m_tries < kWaits.size();
        if (m_active)
            m_next = aNow + kWaits[m_tries];
        return m_active;
    }

    // An attempt has come to nothing. Tells whether there will be another one.
    bool Failed(uint64_t aNow) noexcept
    {
        if (!m_active || ++m_tries >= kWaits.size())
        {
            Stop();
            return false;
        }
        m_next = aNow + kWaits[m_tries];
        return true;
    }

    [[nodiscard]] bool Due(uint64_t aNow) const noexcept { return m_active && aNow >= m_next; }

    void Online(uint64_t aNow) noexcept
    {
        const size_t tries = m_active ? m_tries + 1 : 0;
        Stop();
        m_tries = tries;
        m_freshUntil = tries ? aNow + kFresh : 0;
    }

    void Stop() noexcept { *this = {}; }

    // Whether this player is in the game again only because a broken connection was restored
    [[nodiscard]] bool Fresh(uint64_t aNow) const noexcept { return aNow < m_freshUntil; }

    uint64_t m_next{};
    uint64_t m_freshUntil{};
    size_t m_tries{};
    bool m_active{};
};
}
