#pragma once

#include "Message.h"
#include <Structs/Vector3_NetQuantize.h>
#include <Structs/GameId.h>

struct RequestSetWaypoint final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestSetWaypoint;
    RequestSetWaypoint() : ClientMessage(Opcode) {}

    uint64_t Membership{}, Sequence{};
    Vector3_NetQuantize Position{};
    GameId WorldSpaceFormID{};

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;
    bool operator==(const RequestSetWaypoint& rhs) const noexcept
    {
        return Membership == rhs.Membership && Sequence == rhs.Sequence &&
               Position == rhs.Position && WorldSpaceFormID == rhs.WorldSpaceFormID;
    }
};
