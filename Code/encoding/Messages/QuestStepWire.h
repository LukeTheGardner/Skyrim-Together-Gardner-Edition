#pragma once

#include "Message.h"
#include <Structs/GameId.h>
#include <algorithm>

namespace Gardner
{
// What a player has just done in a quest: accepted it, or taken it further. The lists hold completed stages in ascending
// order, those from before and those that are new. Every game decides for itself what that means for its own save.
struct QuestStep
{
    static constexpr size_t kMost = 128;

    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
    {
        Quest.Serialize(aWriter);
        Speaker.Serialize(aWriter);
        Serialization::WriteVarInt(aWriter, Goals.size());
        for (const uint32_t goal : Goals)
            Serialization::WriteVarInt(aWriter, goal);
        Serialization::WriteBool(aWriter, Accepted);
        Serialization::WriteBool(aWriter, Late);
        Serialization::WriteVarInt(aWriter, Round);
        Serialization::WriteBool(aWriter, Loaded);
        for (const auto* pStages : {&Before, &Since})
        {
            Serialization::WriteVarInt(aWriter, pStages->size());
            for (const uint16_t stage : *pStages)
                Serialization::WriteVarInt(aWriter, stage);
        }
    }

    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
    {
        Quest.Deserialize(aReader);
        Speaker.Deserialize(aReader);
        // One too many is enough to see that a list is wrong.
        Goals.resize(std::min<uint64_t>(Serialization::ReadVarInt(aReader), kMost + 1));
        for (uint32_t& goal : Goals)
            goal = static_cast<uint32_t>(Serialization::ReadVarInt(aReader));
        Accepted = Serialization::ReadBool(aReader);
        Late = Serialization::ReadBool(aReader);
        Round = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
        Loaded = Serialization::ReadBool(aReader);
        for (auto* pStages : {&Before, &Since})
        {
            const uint64_t count = std::min<uint64_t>(Serialization::ReadVarInt(aReader), kMost + 1);
            pStages->clear();
            for (uint64_t i = 0; i < count; ++i)
                pStages->push_back(static_cast<uint16_t>(Serialization::ReadVarInt(aReader)));
        }
    }

    [[nodiscard]] bool Valid() const noexcept
    {
        const auto listed = [](const TiltedPhoques::Vector<uint16_t>& acStages)
        {
            return acStages.size() <= kMost && std::adjacent_find(acStages.begin(), acStages.end(), std::greater_equal<>{}) == acStages.end();
        };
        return Quest && (Accepted || !Since.empty()) != Loaded && listed(Before) && listed(Since) && Goals.size() <= kMost;
    }

    bool operator==(const QuestStep&) const noexcept = default;

    GameId Quest{};
    GameId Speaker{}; // whom the player talked to
    bool Accepted{};  // the quest has just come into the journal
    bool Late{};      // only seen after a door or a journey, so whoever has stayed behind was there as well
    uint32_t Round{}; // how often the quest has ended and begun anew here since a save was loaded
    bool Loaded{};    // Nothing new. This is where the quest stands after the player has loaded a save.
    TiltedPhoques::Vector<uint16_t> Before{}, Since{};
    // Where the quest leads this player, a number for each role that every game gives to somebody of its own choice. 0 is unknown.
    // Empty if every game leads to the same place.
    TiltedPhoques::Vector<uint32_t> Goals{};
};
}
