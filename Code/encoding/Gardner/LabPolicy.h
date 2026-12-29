#pragma once

#include <cstdint>
#include <string_view>

namespace Gardner
{
inline constexpr uint16_t kLabPort = 31584;

// The native transport always supplies a literal IPv4 address, never a DNS result.
[[nodiscard]] constexpr bool IsLabDestination(std::string_view aHost, int aPort) noexcept
{
    return (aHost == "127.0.0.1" || aHost == "localhost") && aPort == kLabPort;
}

// Production and test servers must never contend for the household endpoint.
[[nodiscard]] constexpr bool IsLabEndpointAllowed(uint32_t aPort, bool aAnnounce) noexcept
{
    return !aAnnounce && aPort > 0 && aPort <= UINT16_MAX && aPort != 10578;
}
}
