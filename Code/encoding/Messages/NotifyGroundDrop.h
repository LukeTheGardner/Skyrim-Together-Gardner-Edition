#pragma once

#include "Message.h"
#include <Structs/GroundDrop.h>

struct NotifyGroundDrop final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyGroundDrop;
    NotifyGroundDrop() : ServerMessage(Opcode) {}

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override { Drop.Serialize(aWriter); }
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ServerMessage::DeserializeRaw(aReader);
        Drop.Deserialize(aReader);
    }

    bool operator==(const NotifyGroundDrop& acRhs) const noexcept { return Drop == acRhs.Drop; }
    GroundDrop Drop{};
};
