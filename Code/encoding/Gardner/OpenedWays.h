#pragma once

#include <Gardner/Ways.h>
#include <map>

namespace Gardner
{
// What a party has opened in places where nobody of it may be at the moment. Whoever comes later finds the way open as well.
// Session memory only. Every game decides for itself what it does with it. Things and cells are GameIds in one number.
class OpenedWays
{
public:
    // The game puts a dungeon back once nobody has been there for ten days.
    static constexpr double kHoursToReset = 240.;
    static constexpr size_t kMost = 1024;

    // The hours are those that have passed in the world of the party.
    void Record(uint64_t aThing, uint64_t aCell, uint8_t aSign, double aHours) noexcept
    {
        if (aSign == WayRuns)
        {
            m_ways.erase(aThing);
            return;
        }
        if (m_ways.size() >= kMost)
            std::erase_if(m_ways, [aHours](const auto& acWay) { return aHours - acWay.second.At >= kHoursToReset; });
        if (aSign == WayAsk || !ValidWaySign(aSign) || (m_ways.size() >= kMost && !m_ways.contains(aThing)))
            return;
        m_ways[aThing] = {aCell, aSign, aHours};
    }

    template <class T> void Each(uint64_t aCell, double aHours, T&& aTell) const noexcept
    {
        for (const auto& [thing, way] : m_ways)
            if (way.Cell == aCell && aHours - way.At < kHoursToReset)
                aTell(thing, way.Sign);
    }

private:
    struct Way
    {
        uint64_t Cell{};
        uint8_t Sign{};
        double At{};
    };
    std::map<uint64_t, Way> m_ways;
};
}
