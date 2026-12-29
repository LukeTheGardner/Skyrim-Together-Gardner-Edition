#pragma once

#include "Message.h"

// Two games need this NPC. The one that runs them keeps them, the receiver goes on with their own.
struct NotifyNpcApart final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyNpcApart;

    NotifyNpcApart()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override { Serialization::WriteVarInt(aWriter, ServerId); }
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ServerMessage::DeserializeRaw(aReader);
        ServerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    }

    bool operator==(const NotifyNpcApart& acRhs) const noexcept { return ServerId == acRhs.ServerId && GetOpcode() == acRhs.GetOpcode(); }

    uint32_t ServerId{};
};
