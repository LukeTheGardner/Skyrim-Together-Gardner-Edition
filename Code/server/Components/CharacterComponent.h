#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

#include <Structs/Tints.h>
#include <Structs/Factions.h>
#include <Gardner/Respawn.h>
#include <Gardner/Conversation.h>

struct CharacterComponent
{
    enum
    {
        kIsDirtyFactions = 1 << 0,
        kIsDead = 1 << 1,
        kIsPlayer = 1 << 2,
        kIsWeaponDrawn = 1 << 3,
        kIsDragon = 1 << 4,
        kIsMount = 1 << 5,
        kIsPlayerSummon = 1 << 6
    };

    [[nodiscard]] bool IsDirtyFactions() const { return Flags & kIsDirtyFactions; }
    [[nodiscard]] bool IsDead() const { return Flags & kIsDead; }
    [[nodiscard]] bool IsPlayer() const { return Flags & kIsPlayer; }
    [[nodiscard]] bool IsWeaponDrawn() const { return Flags & kIsWeaponDrawn; }
    [[nodiscard]] bool IsDragon() const { return Flags & kIsDragon; }
    [[nodiscard]] bool IsMount() const { return Flags & kIsMount; }
    [[nodiscard]] bool IsPlayerSummon() const { return Flags & kIsPlayerSummon; }
    // A spell binds it to its owner. A raised body is a summon as soon as its player tells the server of it again.
    [[nodiscard]] bool IsThrall() const { return Raised || IsPlayerSummon(); }
    // Whether a player can have them as a companion. Horses and summoned creatures have rules of their own.
    [[nodiscard]] bool IsPerson() const { return !IsPlayer() && !IsMount() && !IsDragon() && !IsThrall(); }

    void SetDirtyFactions(bool aSet)
    {
        if (aSet)
            Flags |= kIsDirtyFactions;
        else
            Flags &= ~kIsDirtyFactions;
    }
    // The turn says which death it was. Whatever was taken out under an earlier one belongs to the life before.
    void SetDead(bool aSet, uint32_t aEpoch = 0)
    {
        if (aSet)
        {
            Flags |= kIsDead;
            DiedEpoch = aEpoch;
        }
        else
            Flags &= ~kIsDead;
    }
    void SetPlayer(bool aSet)
    {
        if (aSet)
            Flags |= kIsPlayer;
        else
            Flags &= ~kIsPlayer;
    }
    void SetWeaponDrawn(bool aSet)
    {
        if (aSet)
            Flags |= kIsWeaponDrawn;
        else
            Flags &= ~kIsWeaponDrawn;
    }
    void SetDragon(bool aSet)
    {
        if (aSet)
            Flags |= kIsDragon;
        else
            Flags &= ~kIsDragon;
    }
    void SetMount(bool aSet)
    {
        if (aSet)
            Flags |= kIsMount;
        else
            Flags &= ~kIsMount;
    }
    void SetPlayerSummon(bool aSet)
    {
        if (aSet)
            Flags |= kIsPlayerSummon;
        else
            Flags &= ~kIsPlayerSummon;
    }

    uint32_t ChangeFlags{0};
    String SaveBuffer{};
    FormIdComponent BaseId{};
    FormIdComponent LeveledNpcPickId{};
    // The record from which a quest of one save has made them, or that of a placed one
    GameId MadeFrom{};
    Tints FaceTints{};
    Factions FactionsContent{};
    uint16_t Flags{};
    uint32_t DiedEpoch{};
    int32_t PlayerId{};
    bool OrdinaryEncounter{};
    // Starts false on a previous save's corpse. Only current server evidence can restore it.
    bool DiedInSession{};
    // Raised by somebody's spell, or got up again. It may follow a player from now on.
    bool Revived{};
    // A body that its owner raised
    bool Raised{};
    // The raised body was not killed in this session. Nobody else's living one owes it anything.
    bool RaisedOld{};
    Gardner::SceneLine LastVoice{};
    Gardner::SceneLine LastSubtitle{};
    Gardner::RespawnObserver Respawns{};
};
