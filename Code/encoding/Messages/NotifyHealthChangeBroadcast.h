#pragma once

#include "Message.h"

struct NotifyHealthChangeBroadcast final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyHealthChangeBroadcast;

    NotifyHealthChangeBroadcast()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyHealthChangeBroadcast& acRhs) const noexcept { return Id == acRhs.Id && OwnershipEpoch == acRhs.OwnershipEpoch && Sequence == acRhs.Sequence &&
        AttackerPlayerId == acRhs.AttackerPlayerId && DirectPlayerHit == acRhs.DirectPlayerHit && DeltaHealth == acRhs.DeltaHealth && GetOpcode() == acRhs.GetOpcode(); }

    uint32_t Id{};
    uint32_t OwnershipEpoch{};
    uint64_t Sequence{};
    uint32_t AttackerPlayerId{};
    bool DirectPlayerHit{};
    float DeltaHealth{};
};
