#pragma once

#include "BodyRestWire.h"

struct RequestBodyRest final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestBodyRest;

    RequestBodyRest()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override { Gardner::WriteBodyRest(aWriter, Rest); }
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ClientMessage::DeserializeRaw(aReader);
        Gardner::ReadBodyRest(aReader, Rest);
    }

    bool operator==(const RequestBodyRest& acRhs) const noexcept { return Rest == acRhs.Rest && GetOpcode() == acRhs.GetOpcode(); }

    Gardner::BodyRest Rest{};
};
