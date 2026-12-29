#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

struct PartyComponent
{
    struct Invite
    {
        uint64_t Token{};
        uint64_t ExpiryTick{};
        uint64_t LeaderMembership{};
        uint64_t RecipientMembership{};
        bool Returns{}; // the one who invites lost the connection to the recipient's party and comes back into it
    };

    std::optional<uint32_t> JoinedPartyId;
    uint64_t MembershipId{};
    TiltedPhoques::Map<uint32_t, Invite> Invitations;
};
