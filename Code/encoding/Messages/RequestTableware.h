#pragma once

#include "Message.h"
#include <Structs/Tableware.h>

struct RequestTableware final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestTableware;
    RequestTableware() : ClientMessage(Opcode) {}

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override { PositionData.Serialize(aWriter); }
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ClientMessage::DeserializeRaw(aReader);
        PositionData.Deserialize(aReader);
    }

    bool operator==(const RequestTableware& acRhs) const noexcept { return PositionData == acRhs.PositionData; }
    Tableware PositionData{};
};
