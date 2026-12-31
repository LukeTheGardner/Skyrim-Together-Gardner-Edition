#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

#include <Gardner/Guard.h>
#include <Gardner/HalfSwap.h>
#include <Gardner/Need.h>
#include <Gardner/Voice.h>
#include <chrono>

struct FormIdComponent
{
    uint32_t Id;
    // Re-created on assignment. A disagreement with an existing save disables deltas for this binding.
    bool SharedInventory{};
    bool DisposableInventory{};
    bool AwaitingReady{};
    uint8_t PendingLifeSamples{};
    std::chrono::steady_clock::time_point NextLifeCheck{};
    bool CheckedGeneratedLoot{};
    // The server's list was really held against this chest. If that made no link, nothing in it is common.
    bool Compared{};
    // This player put something in, or took something from the body. What is in it now must not be exchanged for other loot.
    bool Touched{};
    // The weapons differ from the owner's game, but the purse and the potions are the same.
    bool Spoils{};
    // Its loot is stuck between two rolls, see InventoryService::MayOpen
    Gardner::HalfSwap Half{};
    Gardner::GuardStrike Strike{};
    // This player's last blow, no matter whose game ran the actor then
    uint64_t StruckAt{};
    // This player was in the fight when the actor went to somebody else.
    uint64_t OwnFightAt{};
    // Why this player's save can't leave the actor to a partner's game
    Gardner::Want Want{};
    // The scene in which this save's own one was last seen fighting
    Gardner::SceneFight SceneFight{};
    // A guard who is after a crime of this save's player. A partner's game can't know that.
    bool Hunts{};
    // A guard near this player who only wants a fine so far
    bool Collects{};
    // Has lived here in peace with this player, and since when. A quarrel later on is this player's own and no fight of the quest.
    bool Friend{};
    uint64_t CalmAt{};
    // The party has killed them shortly before they appeared here, until when that counts, and whose blow it was
    uint64_t FellUntil{};
    uint32_t FellTo{};
    // Travels with this player, whatever else goes on with them
    bool Along{};
    // A partner's game goes on with the shared one, this game with its own. It asks now and then whether both can meet.
    bool Apart{};
    // The server's number of that shared one
    uint32_t ApartFrom{};
    // When this player's own one was first there, or came back from being a copy
    std::chrono::steady_clock::time_point OwnSince{};
    // The actor stood still as a copy. Their plans have to be looked at again.
    uint64_t RouseAt{};
    // Came to this game with a weapon in hand. That may be left from a fight of the partner's.
    uint64_t ArmedAt{};
    // Died in a partner's game too early for this save's quest. They stand still until it is ready for them.
    bool Waits{};
    // They have waited, and now the quest is ready. The party sees this one from now on, also whoever has the body.
    bool Waited{};
    Gardner::Speech Spoken{};
};
