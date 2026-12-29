#pragma once

#include "Message.h"
#include <Gardner/NpcHealth.h>

struct RequestActorValueChanges final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestActorValueChanges;

    RequestActorValueChanges()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestActorValueChanges& acRhs) const noexcept { return Id == acRhs.Id && OwnershipEpoch == acRhs.OwnershipEpoch && LastHealthSequence == acRhs.LastHealthSequence && Condition == acRhs.Condition && Values == acRhs.Values && GetOpcode() == acRhs.GetOpcode(); }

    uint32_t Id{};
    Gardner::NpcCondition Condition{Gardner::NpcCondition::Unknown};
    uint32_t OwnershipEpoch{};
    uint64_t LastHealthSequence{};
    bool ValuesDecoded{true};
    TiltedPhoques::Map<uint32_t, float> Values;
};
