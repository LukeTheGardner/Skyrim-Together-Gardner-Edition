#pragma once

#include "ShelvesWire.h"

// This player asks a party member for the books on the shelves in their homes, or answers that question.
struct RequestShelves final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestShelves;

    RequestShelves()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override { News.Serialize(aWriter); }
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ClientMessage::DeserializeRaw(aReader);
        News.Deserialize(aReader);
    }

    bool operator==(const RequestShelves& acRhs) const noexcept { return News == acRhs.News && GetOpcode() == acRhs.GetOpcode(); }

    Gardner::ShelfNews News{};
};
