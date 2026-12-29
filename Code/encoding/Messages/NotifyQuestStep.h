#pragma once

#include "QuestStepWire.h"

// A party member's quest has gone on. Whoever was not there hears of it too, and their own game decides whether they want that.
struct NotifyQuestStep final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyQuestStep;

    NotifyQuestStep()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override
    {
        Serialization::WriteVarInt(aWriter, PlayerId);
        Serialization::WriteBool(aWriter, Far);
        Serialization::WriteBool(aWriter, Old);
        Serialization::WriteBool(aWriter, Again);
        Step.Serialize(aWriter);
    }
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ServerMessage::DeserializeRaw(aReader);
        PlayerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
        Far = Serialization::ReadBool(aReader);
        Old = Serialization::ReadBool(aReader);
        Again = Serialization::ReadBool(aReader);
        Step.Deserialize(aReader);
    }

    bool operator==(const NotifyQuestStep& acRhs) const noexcept
    {
        return PlayerId == acRhs.PlayerId && Far == acRhs.Far && Old == acRhs.Old && Again == acRhs.Again && Step == acRhs.Step && GetOpcode() == acRhs.GetOpcode();
    }

    uint32_t PlayerId{};
    bool Far{}; // The receiver was somewhere else.
    bool Old{}; // They have told something newer of this quest, and that comes as well.
    bool Again{}; // The receiver has asked for everything that was told before.
    Gardner::QuestStep Step{};
};
