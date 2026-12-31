#pragma once

#include "MissionSyncWire.h"

struct RequestMissionSync final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestMissionSync;
    RequestMissionSync() : ClientMessage(Opcode) {}

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override { Frame.Serialize(aWriter); }
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ClientMessage::DeserializeRaw(aReader);
        Frame.Deserialize(aReader);
    }

    bool operator==(const RequestMissionSync& acRhs) const noexcept { return Frame == acRhs.Frame && GetOpcode() == acRhs.GetOpcode(); }

    Gardner::MissionFrame Frame{};
};
