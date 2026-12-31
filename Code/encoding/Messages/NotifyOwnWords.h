#pragma once

#include "OwnWordsWire.h"

// Only party members who are there hear of it. For everybody else it would be no use.
struct NotifyOwnWords final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyOwnWords;

    NotifyOwnWords()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override
    {
        Serialization::WriteVarInt(aWriter, PlayerId);
        Talk.Serialize(aWriter);
    }
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ServerMessage::DeserializeRaw(aReader);
        PlayerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
        Talk.Deserialize(aReader);
    }

    bool operator==(const NotifyOwnWords& acRhs) const noexcept { return PlayerId == acRhs.PlayerId && Talk == acRhs.Talk && GetOpcode() == acRhs.GetOpcode(); }

    uint32_t PlayerId{};
    Gardner::OwnWords Talk{};
};
