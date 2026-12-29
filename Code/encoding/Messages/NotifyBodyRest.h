#pragma once

#include "BodyRestWire.h"

struct NotifyBodyRest final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyBodyRest;

    NotifyBodyRest()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override { Gardner::WriteBodyRest(aWriter, Rest); }
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ServerMessage::DeserializeRaw(aReader);
        Gardner::ReadBodyRest(aReader, Rest);
    }

    bool operator==(const NotifyBodyRest& acRhs) const noexcept { return Rest == acRhs.Rest && GetOpcode() == acRhs.GetOpcode(); }

    Gardner::BodyRest Rest{};
};
