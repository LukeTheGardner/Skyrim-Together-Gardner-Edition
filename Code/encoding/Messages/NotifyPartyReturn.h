#pragma once

#include "Message.h"

// A member lost the connection and is back. Their old party reads who it is, and they read who leads it now.
// The invitation itself is an ordinary one and was sent before.
struct NotifyPartyReturn final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyPartyReturn;
    NotifyPartyReturn() : ServerMessage(Opcode) {}

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override { Serialization::WriteVarInt(aWriter, PlayerId); }
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ServerMessage::DeserializeRaw(aReader);
        PlayerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    }

    bool operator==(const NotifyPartyReturn& acRhs) const noexcept { return PlayerId == acRhs.PlayerId; }
    uint32_t PlayerId{};
};
