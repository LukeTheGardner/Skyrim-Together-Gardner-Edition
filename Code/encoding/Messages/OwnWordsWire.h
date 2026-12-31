#pragma once

#include "Message.h"
#include <Gardner/Words.h>
#include <Structs/GameId.h>

namespace Gardner
{
// A player has moved their own quest on in a talk that counts for nobody else.
struct OwnWords
{
    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
    {
        Quest.Serialize(aWriter);
        Speaker.Serialize(aWriter);
        Serialization::WriteVarInt(aWriter, Stage);
        Serialization::WriteVarInt(aWriter, Before);
        Serialization::WriteString(aWriter, Said);
    }

    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
    {
        Quest.Deserialize(aReader);
        Speaker.Deserialize(aReader);
        Stage = static_cast<uint16_t>(Serialization::ReadVarInt(aReader));
        Before = static_cast<uint16_t>(Serialization::ReadVarInt(aReader));
        Said = Serialization::ReadString(aReader);
    }

    [[nodiscard]] bool Valid() const noexcept { return Quest && Speaker && Said.size() <= OwnTalk::kMost; }

    bool operator==(const OwnWords&) const noexcept = default;

    GameId Quest{};
    GameId Speaker{};
    uint16_t Stage{};
    uint16_t Before{}; // how far the quest was
    TiltedPhoques::String Said{}; // empty if nobody can tell for sure which words it were
};
}
