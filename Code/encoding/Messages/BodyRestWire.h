#pragma once

#include "Message.h"
#include <Structs/Vector3_NetQuantize.h>

namespace Gardner
{
// Where the body of an NPC has come to rest in its owner's game
struct BodyRest
{
    uint32_t Id{};
    uint32_t OwnershipEpoch{};
    Vector3_NetQuantize Position{};

    bool operator==(const BodyRest& acRhs) const noexcept { return Id == acRhs.Id && OwnershipEpoch == acRhs.OwnershipEpoch && Position == acRhs.Position; }
};

inline void WriteBodyRest(TiltedPhoques::Buffer::Writer& aWriter, const BodyRest& acRest) noexcept
{
    Serialization::WriteVarInt(aWriter, acRest.Id);
    Serialization::WriteVarInt(aWriter, acRest.OwnershipEpoch);
    acRest.Position.Serialize(aWriter);
}

inline void ReadBodyRest(TiltedPhoques::Buffer::Reader& aReader, BodyRest& aRest) noexcept
{
    aRest.Id = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    aRest.OwnershipEpoch = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    aRest.Position.Deserialize(aReader);
}
}
