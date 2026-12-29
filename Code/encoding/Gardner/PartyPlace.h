#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace Gardner
{
// The place a party keeps for a member whose connection ended. Everybody uses the same key to get in, so the name of the
// character and the address are all that tell two players apart. A place never leads to more than an invitation.
struct PartyPlace
{
    std::string Name{};
    std::string Address{};
    uint64_t SeenAt{};     // the last sign of life of the lost connection
    uint64_t ExpiryTick{};
    uint32_t Invited{};    // the connection that was asked to come back
    uint32_t Inviter{};    // the leader who asked

    // Whoever was on the server before that last sign is somebody else with the same name in the same house.
    bool Fits(std::string_view aName, std::string_view aAddress, uint64_t aConnectedAt) const noexcept
    {
        return aName == Name && aAddress == Address && aConnectedAt >= SeenAt;
    }

    // True once for every return, and again when somebody else leads the party by then.
    bool Ask(uint32_t aPlayer, uint32_t aLeader) noexcept
    {
        const bool asked = Invited == aPlayer && Inviter == aLeader;
        Invited = aPlayer;
        Inviter = aLeader;
        return !asked;
    }
};
}
