#pragma once

#include <Gardner/LabPolicy.h>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <string_view>

namespace Gardner
{
inline constexpr uint16_t kFamilyPort = 10578;
inline constexpr uint32_t kHome = 0x7F000001;

[[nodiscard]] constexpr bool LifetimeExpired(uint32_t aLimit, int64_t aElapsedMs) noexcept
{
    return aLimit != 0 && aElapsedMs >= aLimit * 1000LL;
}

// Emit at most one notice per threshold. A delayed frame skips obsolete notices.
[[nodiscard]] constexpr uint8_t ExpiryWarning(uint32_t aLimit, int64_t aElapsedMs, uint8_t aPrevious) noexcept
{
    if (aLimit < 1800 || aElapsedMs < 0)
        return 0;
    const int64_t left = static_cast<int64_t>(aLimit) * 1000 - aElapsedMs;
    if (left <= 0)
        return 0;
    const uint8_t level = left <= 15000 ? 4 : left <= 60000 ? 3 : left <= 300000 ? 2 : left <= 900000 ? 1 : 0;
    return level > aPrevious ? level : 0;
}

enum class SessionMode : uint8_t { Local, Host, Guest, Rehearsal, Invalid };

struct FamilySession
{
    SessionMode Mode{SessionMode::Invalid};
    uint32_t Address{kHome};
    std::array<char, 33> Pass{};

    [[nodiscard]] constexpr bool Family() const noexcept
    {
        return Mode == SessionMode::Host || Mode == SessionMode::Guest || Mode == SessionMode::Rehearsal;
    }

    [[nodiscard]] constexpr uint16_t Port() const noexcept { return Family() ? kFamilyPort : kLabPort; }

    // Hosts have no deadline, including installs with an old lab timer in STServer.ini.
    [[nodiscard]] constexpr uint32_t LifetimeSeconds(uint32_t aLabSeconds) const noexcept
    {
        if (Mode == SessionMode::Host || (Mode == SessionMode::Rehearsal && aLabSeconds == 0))
            return 0;
        return std::clamp(aLabSeconds, 1u, 7200u);
    }

    [[nodiscard]] constexpr bool CanHost(uint32_t aPort, bool aAnnounce, bool aStockPasswords, uint32_t aSlots) const noexcept
    {
        if (Mode == SessionMode::Local)
            return IsLabEndpointAllowed(aPort, aAnnounce);
        return (Mode == SessionMode::Host || Mode == SessionMode::Rehearsal) &&
               !aAnnounce && !aStockPasswords && aPort == kFamilyPort && aSlots == 3;
    }
};

[[nodiscard]] constexpr FamilySession ParseFamily(std::string_view aMode, std::string_view aHost, std::string_view aKey) noexcept
{
    FamilySession value;
    if (aMode.empty() && aHost.empty() && aKey.empty())
    {
        value.Mode = SessionMode::Local;
        return value;
    }
    if (aKey.size() != 32)
        return {};
    for (size_t i = 0; i < 32; ++i)
    {
        const char c = aKey[i];
        if ((c < '0' || c > '9') && (c < 'a' || c > 'f'))
            return {};
        value.Pass[i] = c;
    }
    if ((aMode == "host" || aMode == "rehearsal") && aHost.empty())
    {
        value.Mode = aMode == "host" ? SessionMode::Host : SessionMode::Rehearsal;
        return value;
    }
    if (aMode != "join" || aHost.empty() || aHost.size() > 15)
        return {};

    // Literal, canonical IPv4 only. An invite cannot supply a port, domain, file or command.
    uint32_t address = 0;
    size_t idx = 0;
    for (int octet = 0; octet < 4; ++octet)
    {
        const size_t start = idx;
        unsigned part = 0;
        while (idx < aHost.size() && aHost[idx] >= '0' && aHost[idx] <= '9')
        {
            part = part * 10 + (aHost[idx++] - '0');
            if (part > 255)
                return {};
        }
        if (idx == start || (idx > start + 1 && aHost[start] == '0'))
            return {};
        if (octet < 3 && (idx >= aHost.size() || aHost[idx++] != '.'))
            return {};
        address = (address << 8) | part;
    }
    const uint32_t first = address >> 24;
    if (idx != aHost.size() || first == 0 || first >= 224 || (first == 127 && address != kHome) ||
        address >> 16 == 0xA9FE || (address & 255) == 255)
        return {};
    value.Mode = SessionMode::Guest;
    value.Address = address;
    return value;
}

inline const FamilySession& SelectedSession() noexcept
{
    static const FamilySession selected = []() noexcept
    {
        const auto read = [](const char* apName) noexcept -> std::string_view
        {
            const char* p = std::getenv(apName);
            return p ? p : "";
        };
        return ParseFamily(read("GARDNER_SESSION_MODE"), read("GARDNER_SESSION_HOST"), read("GARDNER_SESSION_KEY"));
    }();
    return selected;
}
}
