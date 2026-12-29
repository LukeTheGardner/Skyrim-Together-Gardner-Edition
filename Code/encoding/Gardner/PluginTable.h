#pragma once

#include <Structs/GameId.h>
#include <Structs/Mods.h>
#include <array>
#include <bitset>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace Gardner
{
inline constexpr uint32_t kTempMod = std::numeric_limits<uint32_t>::max();
inline constexpr uint32_t kUnmapped = kTempMod - 1;
inline constexpr uint32_t kLightStart = 256;
inline constexpr uint32_t kSlots = kLightStart + 4096;

inline std::string PluginName(std::string_view aName)
{
    std::string result(aName);
    for (char& c : result)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c + ('a' - 'A'));
    if (result == "skyrim.esm")
        return "Skyrim.esm";
    return result;
}

inline bool ValidManifest(const Mods& acMods)
{
    // The base master owns the player and other well-known engine references.
    if (acMods.ModList.empty() || acMods.ModList.size() > 4096)
        return false;

    std::bitset<kSlots> used;
    std::unordered_set<std::string> names;
    size_t bytes = 0;
    for (const auto& mod : acMods.ModList)
    {
        const auto name = PluginName({mod.Filename.data(), mod.Filename.size()});
        if (name.empty() || name.size() > 103 || name.find_first_of("/\\:") != std::string::npos ||
            name.find('\0') != std::string::npos || !names.emplace(name).second)
            return false;
        bytes += name.size() + 8;
        if (bytes > 48000 || mod.Id >= (mod.IsLite ? 4096u : 254u))
            return false;
        const auto local = (mod.IsLite ? kLightStart : 0) + mod.Id;
        if (used.test(local) || (names.size() == 1 && local != 0) || (local == 0) != (name == "Skyrim.esm"))
            return false;
        used.set(local);
    }
    return true;
}

// One immutable lookup table per successful authentication. Holes are distinct from master ID zero.
class PluginTable
{
public:
    PluginTable() { m_forward.fill(kUnmapped); }

    bool Add(uint32_t aLocal, bool aLight, uint32_t aServer)
    {
        if (aServer > 65535 || aLocal >= (aLight ? 4096u : 254u))
            return false;
        const uint32_t slot = (aLight ? kLightStart : 0) + aLocal;
        if ((slot == 0) != (aServer == 0) || m_forward[slot] != kUnmapped)
            return false;
        if (aServer >= m_reverse.size())
            m_reverse.resize(aServer + 1, kUnmapped);
        if (m_reverse[aServer] != kUnmapped)
            return false;
        m_forward[slot] = aServer;
        m_reverse[aServer] = slot;
        return true;
    }

    bool Ready() const noexcept { return m_forward[0] == 0; }

    bool Encode(uint32_t aForm, uint32_t& aMod, uint32_t& aBase) const noexcept
    {
        aMod = aBase = 0;
        if (!Ready())
            return false;
        const uint32_t prefix = aForm >> 24;
        if (prefix == 0xff)
        {
            aMod = kTempMod;
            aBase = aForm & 0x00ffffffu;
            return true;
        }
        const bool light = prefix == 0xfe;
        const auto slot = light ? kLightStart + ((aForm >> 12) & 0xfffu) : prefix;
        if (m_forward[slot] == kUnmapped)
            return false;
        aMod = m_forward[slot];
        aBase = aForm & (light ? 0xfffu : 0x00ffffffu);
        return true;
    }

    uint32_t Decode(uint32_t aServer, uint32_t aBase) const noexcept
    {
        // Temporary IDs are only meaningful to the original process.
        if (!Ready() || aServer >= m_reverse.size())
            return 0;
        const uint32_t slot = m_reverse[aServer];
        if (slot == kUnmapped)
            return 0;
        if (slot >= kLightStart)
            return aBase <= 0xfffu ? 0xfe000000u | ((slot - kLightStart) << 12) | aBase : 0;
        return aBase <= 0x00ffffffu ? (slot << 24) | aBase : 0;
    }

private:
    std::array<uint32_t, kSlots> m_forward{};
    std::vector<uint32_t> m_reverse;
};
}
