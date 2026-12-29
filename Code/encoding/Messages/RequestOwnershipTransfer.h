#pragma once

#include "Message.h"

#include <Structs/GameId.h>
#include <Structs/Vector3_NetQuantize.h>

enum class OwnershipReleaseReason : uint8_t
{
    Relinquish,
    DeclineGrant,
    // Another player's last blow was deadly. The NPC lives on in the owner's save and dies in that player's.
    Concede,
    // This game has nobody to give the NPC to. It goes on with its own one, or it has not met them yet.
    HasNone
};

struct RequestOwnershipTransfer final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestOwnershipTransfer;

    RequestOwnershipTransfer()
        : ClientMessage(Opcode)
    {
    }

    virtual ~RequestOwnershipTransfer() = default;

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestOwnershipTransfer& achRhs) const noexcept
    {
        return GetOpcode() == achRhs.GetOpcode() && ServerId == achRhs.ServerId && OwnershipEpoch == achRhs.OwnershipEpoch && Reason == achRhs.Reason && WorldSpaceId == achRhs.WorldSpaceId && CellId == achRhs.CellId && Position == achRhs.Position;
    }

    uint32_t ServerId{};
    uint32_t OwnershipEpoch{};
    OwnershipReleaseReason Reason{OwnershipReleaseReason::Relinquish};
    GameId WorldSpaceId{};
    GameId CellId{};
    Vector3_NetQuantize Position{};
};
