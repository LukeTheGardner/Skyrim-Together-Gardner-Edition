#pragma once

#include "Message.h"
#include <Gardner/PartyMap.h>

struct RequestRemoveWaypoint final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestRemoveWaypoint;
    RequestRemoveWaypoint() : ClientMessage(Opcode) {}

    uint64_t Membership{}, Sequence{};
    uint32_t Mode{Gardner::PartyMap::Clear};

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;
    bool operator==(const RequestRemoveWaypoint& rhs) const noexcept
    {
        return Membership == rhs.Membership && Sequence == rhs.Sequence && Mode == rhs.Mode;
    }
};
