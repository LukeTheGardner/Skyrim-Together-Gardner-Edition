#pragma once

#include "Message.h"
#include <Structs/GameId.h>
#include <Structs/GridCellCoords.h>
#include <Structs/ActionEvent.h>
#include <Structs/Vector3_NetQuantize.h>
#include <Structs/Rotator2_NetQuantize.h>
#include <Structs/Tints.h>
#include <Structs/Factions.h>
#include <Structs/QuestLog.h>
#include <Structs/ActorData.h>
#include <Gardner/Need.h>

using TiltedPhoques::String;

struct AssignCharacterRequest final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kAssignCharacterRequest;

    AssignCharacterRequest()
        : ClientMessage(Opcode)
    {
    }

    virtual ~AssignCharacterRequest() = default;

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const AssignCharacterRequest& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && Cookie == acRhs.Cookie && ReferenceId == acRhs.ReferenceId && FormId == acRhs.FormId && CellId == acRhs.CellId && WorldSpaceId == acRhs.WorldSpaceId && Position == acRhs.Position && Rotation == acRhs.Rotation && ChangeFlags == acRhs.ChangeFlags &&
               AppearanceBuffer == acRhs.AppearanceBuffer && FactionsContent == acRhs.FactionsContent && LatestAction == acRhs.LatestAction && FaceTints == acRhs.FaceTints && QuestContent == acRhs.QuestContent && IsDragon == acRhs.IsDragon && IsMount == acRhs.IsMount && Ridden == acRhs.Ridden && IsPlayerSummon == acRhs.IsPlayerSummon && OrdinaryEncounter == acRhs.OrdinaryEncounter && LeveledNpcPickId == acRhs.LeveledNpcPickId &&
               Need == acRhs.Need && Errand == acRhs.Errand && Apart == acRhs.Apart && Settled == acRhs.Settled && Returned == acRhs.Returned && Outlasts == acRhs.Outlasts && MadeFrom == acRhs.MadeFrom && OldFight == acRhs.OldFight && Along == acRhs.Along && HeldFor == acRhs.HeldFor;
    }

    uint32_t Cookie{};
    GameId ReferenceId{};
    GameId FormId{};
    GameId LeveledNpcPickId{};
    GameId CellId{};
    GameId WorldSpaceId{};
    Vector3_NetQuantize Position{};
    Rotator2_NetQuantize Rotation{};
    uint32_t ChangeFlags{};
    String AppearanceBuffer{};
    Factions FactionsContent{};
    ActionEvent LatestAction{};
    QuestLog QuestContent{};
    Tints FaceTints{};
    bool IsDragon{};
    bool IsMount{};
    // The player sits on this horse.
    bool Ridden{};
    bool IsPlayerSummon{};
    bool OrdinaryEncounter{};
    ActorData CurrentActorData{};
    Gardner::Need Need{};
    Gardner::Errand Errand{};
    // This NPC went their own way here for a while and stands in plain sight.
    bool Apart{};
    // This player has had their own one around for a while.
    bool Settled{};
    // They lay dead here before, and this game has brought them back.
    bool Returned{};
    // Whether the party goes on with this living one if it only has the body
    Gardner::Outlasts Outlasts{};
    // The record from which a quest of this save has made somebody whom no other save knows, or that of a placed one. A level list
    // can have given them another body.
    GameId MadeFrom{};
    // They hold a weapon because they had a fight in a game that ran them before.
    bool OldFight{};
    // They travel with this player.
    bool Along{};
    // For how many milliseconds this player has had the order to kill them. One means not yet, nothing means that nobody can say or
    // that there is no such order.
    uint64_t HeldFor{};
};
