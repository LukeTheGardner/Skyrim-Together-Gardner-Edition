#pragma once

#include "ShelvesWire.h"

// A party member asks for the books on this player's shelves, or tells what is on theirs.
struct NotifyShelves final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyShelves;

    NotifyShelves()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override { News.Serialize(aWriter); }
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ServerMessage::DeserializeRaw(aReader);
        News.Deserialize(aReader);
    }

    bool operator==(const NotifyShelves& acRhs) const noexcept { return News == acRhs.News && GetOpcode() == acRhs.GetOpcode(); }

    Gardner::ShelfNews News{};
};
