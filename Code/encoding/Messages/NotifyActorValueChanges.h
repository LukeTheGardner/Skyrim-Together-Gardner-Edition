#pragma once

#include "Message.h"
#include <Gardner/NpcHealth.h>

struct NotifyActorValueChanges final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyActorValueChanges;

    NotifyActorValueChanges()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyActorValueChanges& acRhs) const noexcept { return Id == acRhs.Id && OwnershipEpoch == acRhs.OwnershipEpoch && Condition == acRhs.Condition && Values == acRhs.Values && GetOpcode() == acRhs.GetOpcode(); }

    uint32_t Id{};
    Gardner::NpcCondition Condition{Gardner::NpcCondition::Unknown};
    uint32_t OwnershipEpoch{};
    bool ValuesDecoded{true};
    TiltedPhoques::Map<uint32_t, float> Values;
};
