#pragma once

#include "MissionSyncWire.h"

struct NotifyMissionSync final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyMissionSync;
    NotifyMissionSync() : ServerMessage(Opcode) {}

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override
    {
        aWriter.WriteBits(PlayerId, 32);
        aWriter.WriteBits(Recipient, 64);
        Frame.Serialize(aWriter);
    }

    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ServerMessage::DeserializeRaw(aReader);
        uint64_t player{}, membership{};
        Frame = {};
        PlayerId = 0;
        Recipient = 0;
        if (!aReader.ReadBits(player, 32) || !aReader.ReadBits(membership, 64) || !membership)
            return;
        Frame.Deserialize(aReader);
        if (!Frame.Valid())
            return;
        PlayerId = static_cast<uint32_t>(player);
        Recipient = membership;
    }

    bool operator==(const NotifyMissionSync& acRhs) const noexcept
    {
        return PlayerId == acRhs.PlayerId && Recipient == acRhs.Recipient && Frame == acRhs.Frame && GetOpcode() == acRhs.GetOpcode();
    }

    Gardner::MissionFrame Frame{};
    uint32_t PlayerId{};
    uint64_t Recipient{}; // party membership of the receiving connection, assigned at relay time
};
