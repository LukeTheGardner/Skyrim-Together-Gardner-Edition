#pragma once
#include "RescueWire.h"

struct NotifyRescue final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyRescue;
    NotifyRescue() : ServerMessage(Opcode) {}
    void SerializeRaw(TiltedPhoques::Buffer::Writer& writer) const noexcept override { Gardner::WriteRescue(writer, Data); }
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& reader) noexcept override
    {
        ServerMessage::DeserializeRaw(reader);
        Gardner::ReadRescue(reader, Data);
    }
    bool operator==(const NotifyRescue& rhs) const noexcept { return Data == rhs.Data; }
    Gardner::RescueSignal Data{};
};
