#pragma once

#include <Gardner/SessionBoundary.h>
#include <Structs/Inventory.h>
#include <algorithm>
#include <cstdint>
#include <mutex>
#include <vector>

namespace Gardner
{
// What this game has put into its own people as they died, for example the bones of a dragon. It is told together with the death.
class OwnDeaths
{
public:
    // The game ends lives on several threads.
    void Note(const uint32_t aBody, Inventory aItems) noexcept
    {
        const std::scoped_lock lock(m_lock);
        std::erase_if(m_deaths, [aBody](const Death& acDeath) { return acDeath.Body == aBody || !g_boundary.Current(acDeath.Session); });
        if (aItems.Entries.empty())
            return;
        if (m_deaths.size() >= kMost)
            m_deaths.erase(m_deaths.begin());
        m_deaths.push_back({aBody, g_boundary.Capture(), std::move(aItems)});
    }

    Inventory Of(const uint32_t aBody) noexcept
    {
        const std::scoped_lock lock(m_lock);
        const auto it = std::find_if(m_deaths.begin(), m_deaths.end(), [aBody](const Death& acDeath) { return acDeath.Body == aBody; });
        return it != m_deaths.end() && g_boundary.Current(it->Session) ? it->Items : Inventory{};
    }

private:
    struct Death
    {
        uint32_t Body{};
        SessionBoundary::Stamp Session{};
        Inventory Items{};
    };

    static constexpr size_t kMost = 64;
    std::mutex m_lock;
    std::vector<Death> m_deaths;
};

inline OwnDeaths g_ownDeaths;
}
