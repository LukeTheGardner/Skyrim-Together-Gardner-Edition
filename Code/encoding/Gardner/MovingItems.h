#pragma once

#include <Gardner/SessionBoundary.h>
#include <algorithm>
#include <cstdint>
#include <mutex>
#include <vector>

namespace Gardner
{
// Takes and deposits that the game has begun and that this client has yet to report. A report looks at what is left when its
// turn comes. By then more of the same stack may have moved, and the server needs to know how much there was before each one.
class MovingItems
{
public:
    // The game moves things on several threads.
    template <class Id> uint64_t Begin(const uint32_t aHolder, const Id& acItem, const int32_t aCount) noexcept
    {
        const std::scoped_lock lock(m_lock);
        if (m_moves.size() >= kMost)
            m_moves.erase(m_moves.begin());
        m_moves.push_back({++m_last, g_boundary.Capture(), Key(acItem), aHolder, aCount});
        return m_last;
    }

    // Takes one off the list. Returns how much of the same stack has moved without a report so far.
    template <class Id> int64_t Report(const uint64_t aMove, const uint32_t aHolder, const Id& acItem) noexcept
    {
        const std::scoped_lock lock(m_lock);
        // What was on its way when a save was loaded or a session ended is never reported.
        std::erase_if(m_moves, [aMove](const Move& acMove) { return acMove.Id == aMove || !g_boundary.Current(acMove.Session); });
        int64_t left = 0;
        for (const Move& move : m_moves)
            if (move.Holder == aHolder && move.Item == Key(acItem))
                left += move.Count;
        return left;
    }

    // How much of a stack has moved and is still to be reported
    template <class Id> int64_t Waiting(const uint32_t aHolder, const Id& acItem) noexcept { return Report(0, aHolder, acItem); }

    // Whether anything of a chest or a body is still to be reported
    bool Busy(const uint32_t aHolder) noexcept
    {
        const std::scoped_lock lock(m_lock);
        return std::any_of(m_moves.begin(), m_moves.end(), [aHolder](const Move& acMove) { return acMove.Holder == aHolder && g_boundary.Current(acMove.Session); });
    }

private:
    struct Move
    {
        uint64_t Id{};
        SessionBoundary::Stamp Session{};
        uint64_t Item{};
        uint32_t Holder{};
        int32_t Count{};
    };

    template <class Id> static uint64_t Key(const Id& acItem) noexcept { return uint64_t{acItem.ModId} << 32 | acItem.BaseId; }

    static constexpr size_t kMost = 4096;
    std::mutex m_lock;
    std::vector<Move> m_moves;
    uint64_t m_last{};
};

inline MovingItems g_movingItems;
}
