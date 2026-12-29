#pragma once

#include "Message.h"
#include <Structs/Mods.h>
#include <Structs/ActionReplayChain.h>
#include <Structs/ActorValues.h>
#include <Structs/Vector3_NetQuantize.h>
#include <Structs/GameId.h>
#include <Structs/Inventory.h>

struct AssignCharacterResponse final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kAssignCharacterResponse;

    AssignCharacterResponse()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const AssignCharacterResponse& achRhs) const noexcept
    {
        return GetOpcode() == achRhs.GetOpcode() && Cookie == achRhs.Cookie && ServerId == achRhs.ServerId && PlayerId == achRhs.PlayerId && Position == achRhs.Position && CellId == achRhs.CellId && WorldSpaceId == achRhs.WorldSpaceId && AllActorValues == achRhs.AllActorValues &&
               CurrentInventory == achRhs.CurrentInventory && ActionsToReplay == achRhs.ActionsToReplay && OwnershipEpoch == achRhs.OwnershipEpoch && Owner == achRhs.Owner && IsDead == achRhs.IsDead && DiedInSession == achRhs.DiedInSession && IsWeaponDrawn == achRhs.IsWeaponDrawn && Elsewhere == achRhs.Elsewhere && LeveledNpcPickId == achRhs.LeveledNpcPickId &&
               Taken == achRhs.Taken && Beside == achRhs.Beside && Fell == achRhs.Fell && KillerPlayerId == achRhs.KillerPlayerId;
    }

    uint32_t Cookie{};
    uint32_t ServerId{};
    uint32_t PlayerId{};
    Vector3_NetQuantize Position{};
    GameId CellId{};
    GameId WorldSpaceId{};
    GameId LeveledNpcPickId{};
    ActorValues AllActorValues{};
    Inventory CurrentInventory{};
    // What others have taken out of this body while the player was not there. Their own one still holds it. Nobody has taken what is
    // named here without a number. The player has put it there.
    Inventory Taken{};
    ActionReplayChain ActionsToReplay;
    uint32_t OwnershipEpoch{};
    bool Owner{false};
    bool IsDead{};
    bool DiedInSession{};
    bool IsWeaponDrawn{};
    // The shared one is somewhere else or busy with a partner. Nothing is assigned, the player keeps their own and may
    // ask again later.
    bool Elsewhere{};
    // The party has another one of them, and this one belongs to this player alone. The two may become one again later.
    bool Beside{};
    // The party has killed them a short while ago, and nobody has the body any more. This one still lives.
    bool Fell{};
    // Who has struck them down, if this player's own one falls only now or may do so later
    uint32_t KillerPlayerId{};
};
