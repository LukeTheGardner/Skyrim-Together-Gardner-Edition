#pragma once

#include "BossWoundWire.h"

// This player's own boss has lost health. The server tells the party members who are there.
struct RequestBossWound final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestBossWound;

    RequestBossWound()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override { Gardner::WriteBossWound(aWriter, Wound); }
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ClientMessage::DeserializeRaw(aReader);
        Gardner::ReadBossWound(aReader, Wound);
    }

    bool operator==(const RequestBossWound& acRhs) const noexcept { return Wound == acRhs.Wound && GetOpcode() == acRhs.GetOpcode(); }

    Gardner::BossWound Wound{};
};
