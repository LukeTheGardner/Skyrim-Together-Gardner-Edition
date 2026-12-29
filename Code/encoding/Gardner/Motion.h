#pragma once

#include <cmath>
#include <cstdint>

namespace Gardner
{
// Vector3_NetQuantize carries 20 magnitude bits and a separate sign bit per coordinate.
// Reject values which would wrap during packing. Never normalize NaNs into a teleport.
[[nodiscard]] inline bool ValidPose(float aX, float aY, float aZ, float aPitch, float aYaw, float aDirection) noexcept
{
    constexpr float kMaxCoordinate = 1048575.f;
    return std::isfinite(aX) && std::isfinite(aY) && std::isfinite(aZ) &&
           std::abs(aX) <= kMaxCoordinate && std::abs(aY) <= kMaxCoordinate && std::abs(aZ) <= kMaxCoordinate &&
           std::isfinite(aPitch) && std::isfinite(aYaw) && std::isfinite(aDirection);
}

enum class Sample : uint8_t { Drop, PlaybackOnly, Current };

// A sample may be this far ahead of the time of whoever receives it.
inline constexpr uint64_t kMaxLead = 1000;

[[nodiscard]] constexpr Sample ClassifySample(uint64_t aNow, uint64_t aTick, uint64_t aLast, bool aSameSpace) noexcept
{
    if (!aTick || (aTick > aNow && aTick - aNow > kMaxLead) || (aTick < aNow && aNow - aTick > 5000) || aTick == aLast)
        return Sample::Drop;
    if (aTick < aLast)
        return aSameSpace && aLast - aTick <= 250 ? Sample::PlaybackOnly : Sample::Drop;
    return Sample::Current;
}

// The network layer keeps one line per player and empties it at a fixed rate, 128 KB a second to somebody far away. Movement
// that has to wait for more than a quarter of a second is out of date when it arrives, and holds up what has to arrive.
// It is left out then, the next sample takes its place. From half of that on a lot decides, because everybody's movement
// comes in the same order every time, and it would always be the same ones who stand still.
[[nodiscard]] constexpr bool LineIsBehind(int64_t aWaitingBytes, int64_t aBytesPerSecond, uint32_t aLot) noexcept
{
    return aWaitingBytes * 1000 > aBytesPerSecond * (125 + aLot % 126);
}

// In bytes. Whatever does not fit into that line is lost without a word, even if it has to arrive. The library's own limit
// is 512 KB, and two hundred people who are announced at once take twice as much.
inline constexpr int32_t kLongestLine = 16 * 1024 * 1024;

[[nodiscard]] constexpr bool LineHasRoom(int64_t aWaitingBytes, int64_t aBytes) noexcept
{
    return aWaitingBytes + aBytes <= kLongestLine;
}

// The server's time as a game stamps it on all it sends. The network layer sets its clock by one message every ten seconds.
// A message that was held up on the way sets it back, and whoever this game runs would stop or jump for the others. So a
// step back is not followed, this time only runs 2 ms a second slower until the clock has caught up. Being ahead does no
// harm as long as samples are still accepted. Beyond that the clock may be right, and it is followed at once.
struct SteadyTick
{
    double Value{};
    double At{};

    [[nodiscard]] double Read(double aNow, uint64_t aServer) const noexcept
    {
        if (!aServer)
            return 0.0;
        const double server = static_cast<double>(aServer);
        const double own = Value + (aNow - At) * 0.998;
        return own > server && own - server <= static_cast<double>(kMaxLead) ? own : server;
    }

    void Keep(double aNow, uint64_t aServer) noexcept
    {
        Value = Read(aNow, aServer);
        At = aNow;
    }
};
}
