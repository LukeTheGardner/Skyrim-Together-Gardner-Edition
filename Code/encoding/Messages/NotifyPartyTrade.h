#pragma once

#include "Message.h"
#include <Structs/TradeOffer.h>

struct NotifyPartyTrade final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyPartyTrade;
    NotifyPartyTrade() : ServerMessage(Opcode) {}

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override
    {
        Terms.Serialize(aWriter);
        aWriter.WriteBits(Sequence, 64);
        aWriter.WriteBits(static_cast<uint8_t>(Phase), 8);
        aWriter.WriteBits(Ready, 8);
    }

    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ServerMessage::DeserializeRaw(aReader);
        Terms.Deserialize(aReader);
        aReader.ReadBits(Sequence, 64);
        uint64_t value{};
        aReader.ReadBits(value, 8);
        Phase = static_cast<TradePhase>(value);
        aReader.ReadBits(value, 8);
        Ready = static_cast<uint8_t>(value);
    }

    bool operator==(const NotifyPartyTrade& acRhs) const noexcept
    {
        return Terms == acRhs.Terms && Sequence == acRhs.Sequence && Phase == acRhs.Phase && Ready == acRhs.Ready;
    }

    TradeOffer Terms{};
    uint64_t Sequence{};
    TradePhase Phase{};
    uint8_t Ready{};
};
