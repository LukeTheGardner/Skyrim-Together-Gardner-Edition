#pragma once

#include "Message.h"
#include <Structs/GameId.h>

// This player's own one of an NPC is somewhere else in their save. They want to see the one of the partner's game.
struct RequestStandIn final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestStandIn;

    RequestStandIn()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override
    {
        Serialization::WriteVarInt(aWriter, ServerId);
        FormId.Serialize(aWriter);
    }
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ClientMessage::DeserializeRaw(aReader);
        ServerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
        FormId.Deserialize(aReader);
    }

    bool operator==(const RequestStandIn& acRhs) const noexcept
    {
        return ServerId == acRhs.ServerId && FormId == acRhs.FormId && GetOpcode() == acRhs.GetOpcode();
    }

    uint32_t ServerId{};
    // Used instead when their own one has just left. Then nobody has told this game the number of the partner's one.
    GameId FormId{};
};
