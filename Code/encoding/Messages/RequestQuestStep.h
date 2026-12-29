#pragma once

#include "QuestStepWire.h"

// This player's quest has gone on. The server tells the party members who are there.
struct RequestQuestStep final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestQuestStep;

    RequestQuestStep()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override { Step.Serialize(aWriter); }
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override
    {
        ClientMessage::DeserializeRaw(aReader);
        Step.Deserialize(aReader);
    }

    bool operator==(const RequestQuestStep& acRhs) const noexcept { return Step == acRhs.Step && GetOpcode() == acRhs.GetOpcode(); }

    Gardner::QuestStep Step{};
};
