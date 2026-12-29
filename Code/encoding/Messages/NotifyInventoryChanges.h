#pragma once

#include "Message.h"

#include <Structs/Inventory.h>

struct NotifyInventoryChanges final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyInventoryChanges;

    NotifyInventoryChanges()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyInventoryChanges& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && ServerId == acRhs.ServerId && OwnershipEpoch == acRhs.OwnershipEpoch && Sequence == acRhs.Sequence && ExpectedCount == acRhs.ExpectedCount && Conflict == acRhs.Conflict && Item == acRhs.Item && Drop == acRhs.Drop && Deposit == acRhs.Deposit;
    }

    uint32_t ServerId{};
    uint32_t OwnershipEpoch{};
    uint64_t Sequence{};
    uint32_t ExpectedCount{};
    bool Conflict{};
    Inventory::Entry Item{};
    bool Drop = false;
    // Only with a conflict. The receiver has put this in, and nobody else has it there.
    bool Deposit = false;
};
