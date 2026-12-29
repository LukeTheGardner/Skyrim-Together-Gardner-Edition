#pragma once

#include "Message.h"
#include <Structs/Inventory.h>

struct RequestInventoryChanges final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestInventoryChanges;

    RequestInventoryChanges()
        : ClientMessage(Opcode)
    {
    }

    virtual ~RequestInventoryChanges() = default;

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestInventoryChanges& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && ServerId == acRhs.ServerId && OwnershipEpoch == acRhs.OwnershipEpoch && Sequence == acRhs.Sequence && ExpectedCount == acRhs.ExpectedCount && Item == acRhs.Item && Drop == acRhs.Drop && UpdateClients == acRhs.UpdateClients && Private == acRhs.Private && Deposit == acRhs.Deposit;
    }

    uint32_t ServerId{};
    uint32_t OwnershipEpoch{};
    uint64_t Sequence{};
    uint32_t ExpectedCount{};
    Inventory::Entry Item{};
    bool Drop = false;
    bool UpdateClients = true;
    // Only the sender's own body holds this. Nothing changes for anybody else.
    bool Private = false;
    // The player has put this in. If the server refuses it, only the sender's own body holds it.
    bool Deposit = false;
};
