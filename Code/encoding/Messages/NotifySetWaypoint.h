#pragma once

#include "Message.h"
#include <Gardner/PartyMap.h>

// Full replacement, including empty frames. Addresses a single membership
// and acknowledges its sharing command, never the native Skyrim waypoint.
struct NotifySetWaypoint final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifySetWaypoint;
    NotifySetWaypoint() : ServerMessage(Opcode) {}

    uint64_t Membership{}, Sequence{}, Acknowledged{}, Tick{};
    Gardner::PartyMap::Peers Peers{};

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;
    bool operator==(const NotifySetWaypoint& rhs) const noexcept
    {
        return Membership == rhs.Membership && Sequence == rhs.Sequence && Acknowledged == rhs.Acknowledged &&
               Tick == rhs.Tick && Peers == rhs.Peers;
    }
};
