#pragma once

#include "OwnWordsWire.h"

struct RequestOwnWords final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestOwnWords;

    RequestOwnWords()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override { Talk.Serialize(aWriter); }
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ClientMessage::DeserializeRaw(aReader);
        Talk.Deserialize(aReader);
    }

    bool operator==(const RequestOwnWords& acRhs) const noexcept { return Talk == acRhs.Talk && GetOpcode() == acRhs.GetOpcode(); }

    Gardner::OwnWords Talk{};
};
