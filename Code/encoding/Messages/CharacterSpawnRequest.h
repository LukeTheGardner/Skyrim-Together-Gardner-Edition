#pragma once

#include "Message.h"
#include <Structs/GameId.h>
#include <Structs/ActionEvent.h>
#include <Structs/ActionReplayChain.h>
#include <Structs/Tints.h>
#include <Structs/Inventory.h>
#include <Structs/Factions.h>
#include <Structs/Vector3_NetQuantize.h>
#include <Structs/Rotator2_NetQuantize.h>
#include <Structs/ActorValues.h>

using TiltedPhoques::String;

struct CharacterSpawnRequest final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kCharacterSpawnRequest;

    CharacterSpawnRequest()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const CharacterSpawnRequest& acRhs) const noexcept
    {
        return ServerId == acRhs.ServerId && FormId == acRhs.FormId && BaseId == acRhs.BaseId &&
               CellId == acRhs.CellId && WorldSpaceId == acRhs.WorldSpaceId && Position == acRhs.Position && Rotation == acRhs.Rotation &&
               ChangeFlags == acRhs.ChangeFlags && AppearanceBuffer == acRhs.AppearanceBuffer &&
               InventoryContent == acRhs.InventoryContent && FactionsContent == acRhs.FactionsContent &&
               ActionsToReplay == acRhs.ActionsToReplay && FaceTints == acRhs.FaceTints && PlayerId == acRhs.PlayerId &&
               OwnershipEpoch == acRhs.OwnershipEpoch && IsDead == acRhs.IsDead && DiedInSession == acRhs.DiedInSession && IsPlayer == acRhs.IsPlayer && IsWeaponDrawn == acRhs.IsWeaponDrawn &&
               IsPlayerSummon == acRhs.IsPlayerSummon && IsDragon == acRhs.IsDragon && StandIn == acRhs.StandIn && StandsFor == acRhs.StandsFor && Beside == acRhs.Beside && RiderId == acRhs.RiderId && LeveledNpcPickId == acRhs.LeveledNpcPickId && MadeFrom == acRhs.MadeFrom && GetOpcode() == acRhs.GetOpcode();
    }

    uint32_t ServerId{};
    GameId FormId{};
    GameId BaseId{};
    GameId LeveledNpcPickId{};
    GameId CellId{};
    GameId WorldSpaceId{};
    Vector3_NetQuantize Position{};
    Rotator2_NetQuantize Rotation{};
    uint32_t ChangeFlags{};
    String AppearanceBuffer{};
    Inventory InventoryContent{};
    Factions FactionsContent{};
    ActionReplayChain ActionsToReplay;
    Tints FaceTints{};
    ActorValues InitialActorValues{};
    uint32_t PlayerId{};
    uint32_t OwnershipEpoch{};
    bool IsDead{};
    bool DiedInSession{};
    bool IsPlayer{};
    bool IsWeaponDrawn{};
    bool IsPlayerSummon{};
    bool IsDragon{}; // announced from much further away than anybody else
    // The horse under a player of another party. It is only shown, and belongs to a world the receiver is not in.
    bool StandIn{};
    // The receiver's own NPC. Theirs is somewhere else in their save, so they see this one as a stand-in.
    GameId StandsFor{};
    // The one that StandsFor names is a companion of a partner, and the receiver has one of their own. Both can be here.
    bool Beside{};
    // The player on this horse, by the number of their avatar
    uint32_t RiderId{};
    // The record from which a quest of the partner's save has made them. The receiver's quest may have made its own one. For a
    // stand-in it is the record of the placed one.
    GameId MadeFrom{};
};
