#pragma once

#include <Gardner/SessionBoundary.h>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

namespace Gardner
{
// What this player has just taken out of a chest or a body that others can reach into, as long as the server may still turn it
// down. When two players reach for the same thing in one moment, both games put it into the bag at once, and the server counts
// only one of them. The other one has to go back. That is certain only if a partner's take was in the way. Whoever is turned
// down for any other reason, for example because the two games had different loot, keeps what they have.
class OpenTakes
{
public:
    using Clock = std::chrono::steady_clock;

    struct Return
    {
        int32_t Count{}; // goes out of the bag
        int32_t InBag{}; // was in there since the take. With less nobody can say whether this one is still among them.
        int32_t Change{}; // what the chest here needs then to hold the same as the server
    };

    // This player's take goes to the server. Before is what the chest held.
    template <class Id> void Sent(const uint32_t aHolder, const Id& acItem, const int32_t aCount, const uint32_t aBefore, const int32_t aInBag, const Clock::time_point aNow = Clock::now()) noexcept
    {
        const auto now = Forget(aNow);
        const Stack stack{aHolder, Key(acItem)};
        // The partner's take is known already, and this one was counted without it.
        const bool late = Find(stack) || std::ranges::any_of(m_takes, [&](const Take& acTake) { return acTake.Of == stack && acTake.Late; });
        m_takes.push_back({stack, g_boundary.Capture(), now, aCount, aInBag, aBefore, late});
    }

    // A partner's take arrives, and Before is what the server counted until then. True if the chest here holds less than that only
    // because this player has reached into it too. Moving is what the game has moved without a report so far.
    template <class Id> bool Meets(const uint32_t aHolder, const Id& acItem, const int32_t aCount, const uint32_t aBefore, const int32_t aHere, const int64_t aMoving, const Clock::time_point aNow = Clock::now()) noexcept
    {
        const auto now = Forget(aNow);
        const Stack stack{aHolder, Key(acItem)};
        if (auto* pOwed = Find(stack))
        {
            // One of this player's later takes can have fitted what was left, and the server says nothing about that.
            int64_t left = pOwed->Left;
            auto counted = m_takes.begin();
            for (auto it = m_takes.begin(); left > aBefore && it != m_takes.end(); ++it)
                if (it->Of == stack)
                {
                    left -= it->Count;
                    counted = std::next(it);
                }
            if (left != aBefore)
                return false;
            m_takes.erase(std::remove_if(m_takes.begin(), counted, [&](const Take& acTake) { return acTake.Of == stack; }), counted);
            pOwed->Count += aCount;
            pOwed->Left = aBefore - aCount;
            return true;
        }
        int64_t before = aHere - aMoving;
        auto late = m_takes.end();
        for (auto it = m_takes.end(); before != aBefore && it != m_takes.begin();)
            if (--it; it->Of == stack)
            {
                before += it->Count;
                late = it;
            }
        if (before != aBefore)
            return false;
        // The server has counted whatever was taken earlier.
        m_takes.erase(std::remove_if(m_takes.begin(), late, [&](const Take& acTake) { return acTake.Of == stack; }), late);
        if (std::ranges::none_of(m_takes, [&](const Take& acTake) { return acTake.Of == stack; }) && aMoving >= 0)
            return false;
        for (Take& take : m_takes)
            take.Late |= take.Of == stack;
        m_owed.push_back({stack, g_boundary.Capture(), now, aCount, aBefore - aCount});
        return true;
    }

    // The server has turned down a take. Here is what the chest holds.
    template <class Id> std::optional<Return> Refused(const uint32_t aHolder, const Id& acItem, const int32_t aCount, const uint32_t aBefore, const int32_t aHere, const Clock::time_point aNow = Clock::now()) noexcept
    {
        Forget(aNow);
        const Stack stack{aHolder, Key(acItem)};
        const auto it = std::ranges::find_if(m_takes, [&](const Take& acTake) { return acTake.Of == stack && acTake.Count == aCount && acTake.Before == aBefore; });
        if (it == m_takes.end())
            return std::nullopt;
        const Take take = *it;
        // The server answers in order, so whatever was sent before this one has been counted.
        m_takes.erase(m_takes.begin(), std::next(it));
        if (!take.Late)
            return std::nullopt;
        for (Take& other : m_takes)
            if (other.Of.Item == stack.Item)
                other.InBag -= aCount;
        Return result{aCount, take.InBag, aCount};
        // The partner may have taken more than one of this player's takes brought. Then the next answer settles it.
        if (const auto* pOwed = Find(stack); pOwed && pOwed->Count <= int64_t{aHere} + aCount)
        {
            result.Change -= pOwed->Count;
            std::erase_if(m_owed, [&](const Owed& acOwed) { return acOwed.Of == stack; });
        }
        return result;
    }

    // How many are left of what a list of the server names. It can be older than the newest takes, and their things must not come back.
    template <class Id> int32_t Left(const uint32_t aHolder, const Id& acItem, int32_t aCount, const Clock::time_point aNow = Clock::now()) noexcept
    {
        Forget(aNow);
        for (const Take& take : m_takes)
            if (take.Of == Stack{aHolder, Key(acItem)} && int64_t{take.Before} == aCount)
                aCount -= take.Count;
        return aCount;
    }

    // A partner was faster, and the server is about to turn one of this player's takes down. The chest here waits for that.
    bool Awaits(const uint32_t aHolder, const Clock::time_point aNow = Clock::now()) noexcept
    {
        Forget(aNow);
        return std::ranges::any_of(m_owed, [&](const Owed& acOwed) { return acOwed.Of.Holder == aHolder; });
    }

    // Every frame. While a game hangs, the server's answers wait in line, so that time does not count.
    void Breathe(const Clock::time_point aNow = Clock::now()) noexcept
    {
        const auto hung = m_seen == Clock::time_point{} ? Clock::duration{} : aNow - m_seen - kFrame;
        m_seen = aNow;
        if (hung <= Clock::duration{})
            return;
        for (Take& take : m_takes)
            take.At += hung;
        for (Owed& owed : m_owed)
            owed.At += hung;
    }

    // Nobody can tell these things apart in the bag any longer, so all of them stay there. The chest still follows the server.
    template <class Id> void Keep(const uint32_t aHolder, const Id& acItem) noexcept
    {
        for (Take& take : m_takes)
            if (take.Of == Stack{aHolder, Key(acItem)})
                take.InBag = std::numeric_limits<int32_t>::max();
    }

    void Clear() noexcept
    {
        m_takes.clear();
        m_owed.clear();
    }

private:
    struct Stack
    {
        uint32_t Holder{};
        uint64_t Item{};
        bool operator==(const Stack&) const = default;
    };
    struct Take
    {
        Stack Of{};
        SessionBoundary::Stamp Session{};
        Clock::time_point At{};
        int32_t Count{};
        int32_t InBag{};
        uint32_t Before{};
        bool Late{}; // A partner was faster, so the server will turn it down.
    };
    // What partners took from a stack that this player had already reached for. The chest here has yet to lose it.
    struct Owed
    {
        Stack Of{};
        SessionBoundary::Stamp Session{};
        Clock::time_point At{};
        int32_t Count{};
        uint32_t Left{};
    };

    template <class Id> static uint64_t Key(const Id& acItem) noexcept { return uint64_t{acItem.ModId} << 32 | acItem.BaseId; }

    Owed* Find(const Stack& acStack) noexcept
    {
        const auto it = std::ranges::find_if(m_owed, [&](const Owed& acOwed) { return acOwed.Of == acStack; });
        return it == m_owed.end() ? nullptr : &*it;
    }

    // The server only answers if it turns something down. After this time it has counted the rest. Returns the time without a hang that
    // the frame has yet to see, so that Breathe doesn't add it a second time.
    Clock::time_point Forget(Clock::time_point aNow) noexcept
    {
        // The first messages after a hang come before the frame's own look at the clock.
        if (m_seen != Clock::time_point{})
            aNow = std::min(aNow, m_seen + kFrame);
        const auto old = [aNow](const auto& acEntry) { return !g_boundary.Current(acEntry.Session) || aNow - acEntry.At > std::chrono::seconds(10); };
        std::erase_if(m_takes, old);
        std::erase_if(m_owed, old);
        return aNow;
    }

    static constexpr auto kFrame = std::chrono::milliseconds(250);
    Clock::time_point m_seen{}; // the last frame
    std::vector<Take> m_takes;
    std::vector<Owed> m_owed;
};
}
