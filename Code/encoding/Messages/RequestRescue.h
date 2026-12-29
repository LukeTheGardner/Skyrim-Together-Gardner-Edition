#pragma once
#include "RescueWire.h"

struct RequestRescue final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestRescue;
    RequestRescue() : ClientMessage(Opcode) {}
    void SerializeRaw(TiltedPhoques::Buffer::Writer& writer) const noexcept override { Gardner::WriteRescue(writer, Data); }
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& reader) noexcept override
    {
        ClientMessage::DeserializeRaw(reader);
        Gardner::ReadRescue(reader, Data);
    }
    bool operator==(const RequestRescue& rhs) const noexcept { return Data == rhs.Data; }
    Gardner::RescueSignal Data{};
};
