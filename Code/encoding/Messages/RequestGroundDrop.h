#pragma once

#include "Message.h"
#include <Structs/GroundDrop.h>

struct RequestGroundDrop final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestGroundDrop;
    RequestGroundDrop() : ClientMessage(Opcode) {}

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override { Drop.Serialize(aWriter); }
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ClientMessage::DeserializeRaw(aReader);
        Drop.Deserialize(aReader);
    }

    bool operator==(const RequestGroundDrop& acRhs) const noexcept { return Drop == acRhs.Drop; }
    GroundDrop Drop{};
};
