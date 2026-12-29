#pragma once

#include "Message.h"
#include <Structs/Tableware.h>

struct NotifyTableware final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyTableware;
    NotifyTableware() : ServerMessage(Opcode) {}

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override { PositionData.Serialize(aWriter); }
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ServerMessage::DeserializeRaw(aReader);
        PositionData.Deserialize(aReader);
    }

    bool operator==(const NotifyTableware& acRhs) const noexcept { return PositionData == acRhs.PositionData; }
    Tableware PositionData{};
};
