#pragma once

#include "BossWoundWire.h"

// The boss of a party member who is there has lost health.
struct NotifyBossWound final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyBossWound;

    NotifyBossWound()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override { Gardner::WriteBossWound(aWriter, Wound); }
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ServerMessage::DeserializeRaw(aReader);
        Gardner::ReadBossWound(aReader, Wound);
    }

    bool operator==(const NotifyBossWound& acRhs) const noexcept { return Wound == acRhs.Wound && GetOpcode() == acRhs.GetOpcode(); }

    Gardner::BossWound Wound{};
};
