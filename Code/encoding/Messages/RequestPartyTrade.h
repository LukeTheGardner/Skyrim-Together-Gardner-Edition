#pragma once

#include "Message.h"
#include <Structs/TradeOffer.h>

struct RequestPartyTrade final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestPartyTrade;
    RequestPartyTrade() : ClientMessage(Opcode) {}

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override
    {
        Terms.Serialize(aWriter);
        aWriter.WriteBits(Sequence, 64);
        aWriter.WriteBits(static_cast<uint8_t>(Action), 8);
        aWriter.WriteBits(static_cast<uint32_t>(Item), 32);
    }

    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ClientMessage::DeserializeRaw(aReader);
        Terms.Deserialize(aReader);
        aReader.ReadBits(Sequence, 64);
        uint64_t value{};
        aReader.ReadBits(value, 8);
        Action = static_cast<TradeAction>(value);
        aReader.ReadBits(value, 32);
        Item = static_cast<TradeItem>(value);
    }

    bool operator==(const RequestPartyTrade& acRhs) const noexcept
    {
        return Terms == acRhs.Terms && Sequence == acRhs.Sequence && Action == acRhs.Action && Item == acRhs.Item;
    }

    TradeOffer Terms{};
    uint64_t Sequence{};
    TradeAction Action{};
    TradeItem Item{};
};
