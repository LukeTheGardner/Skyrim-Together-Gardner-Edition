#pragma once

#include "Message.h"
#include <Structs/Inventory.h>

struct NotifyDeathStateChange final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyDeathStateChange;

    NotifyDeathStateChange()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyDeathStateChange& acRhs) const noexcept { return Id == acRhs.Id && OwnershipEpoch == acRhs.OwnershipEpoch && IsDead == acRhs.IsDead && KillerPlayerId == acRhs.KillerPlayerId && Raised == acRhs.Raised && RaiserPlayerId == acRhs.RaiserPlayerId && DeathItems == acRhs.DeathItems && GetOpcode() == acRhs.GetOpcode(); }

    uint32_t Id;
    uint32_t OwnershipEpoch{};
    bool IsDead{};
    Inventory DeathItems{};
    // The player whose own blow emptied its health. Zero if it was anybody else, or nobody knows.
    uint32_t KillerPlayerId{};
    // A body that its owner raised, or the end of that spell
    bool Raised{};
    // Whose spell got it up. It fights for them until it falls.
    uint32_t RaiserPlayerId{};
};
