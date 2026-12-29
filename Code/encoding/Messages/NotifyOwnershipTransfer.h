#pragma once

#include "Message.h"
#include <Structs/ActorData.h>
#include <Structs/GameId.h>

struct NotifyOwnershipTransfer final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyOwnershipTransfer;
    NotifyOwnershipTransfer()
        : ServerMessage(Opcode)
    {
    }

    virtual ~NotifyOwnershipTransfer() = default;

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyOwnershipTransfer& achRhs) const noexcept
    {
        return GuardHit == achRhs.GuardHit && Attacks == achRhs.Attacks && OldFight == achRhs.OldFight && Victim == achRhs.Victim && ServerId == achRhs.ServerId && OwnerPlayerId == achRhs.OwnerPlayerId && OwnershipEpoch == achRhs.OwnershipEpoch && CurrentActorData == achRhs.CurrentActorData && LeveledNpcPickId == achRhs.LeveledNpcPickId && GetOpcode() == achRhs.GetOpcode();
    }

    bool GuardHit{};
    bool Attacks{}; // The NPC comes because it attacks the new owner.
    bool OldFight{}; // It holds a weapon because it had a fight in a former owner's game.
    uint32_t Victim{}; // Whom it attacks, if that is not this player, for example their companion. With Attacks only.
    uint32_t ServerId{};
    uint32_t OwnerPlayerId{};
    uint32_t OwnershipEpoch{};
    ActorData CurrentActorData{};
    GameId LeveledNpcPickId{};
};
