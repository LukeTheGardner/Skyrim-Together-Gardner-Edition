#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

#include <Gardner/Authority.h>
#include <Gardner/Conversation.h>
#include <Messages/SceneHandoff.h>
#include <Gardner/Guard.h>
#include <Gardner/Need.h>

struct Player;
struct OwnerComponent
{
    OwnerComponent(Player* apPlayer, uint32_t aOwnershipEpoch = 1)
        : pOwner(apPlayer)
        , OwnershipEpoch(aOwnershipEpoch)
    {
    }

    Player* GetOwner() const { return reinterpret_cast<Player*>(pOwner); }

    void SetOwner(Player* apPlayer) { pOwner = apPlayer; }

    bool IsCurrentOwner(const Player* apPlayer, uint32_t aOwnershipEpoch) const noexcept
    {
        return apPlayer && GetOwner() == apPlayer && aOwnershipEpoch != 0 && OwnershipEpoch == aOwnershipEpoch;
    }

    bool IsLate(uint32_t aPlayer, uint32_t aEpoch, uint64_t aNow) const noexcept
    {
        return aPlayer == TakenFrom && Gardner::LateNews(aEpoch, TakenEpoch, OwnershipEpoch, TakenAt, aNow);
    }

    Gardner::Need NeedOf(uint32_t aPlayer) const noexcept
    {
        const auto it = std::find_if(Needs.begin(), Needs.end(), [&](const auto& acNeed) { return acNeed.Player == aPlayer; });
        return it != Needs.end() ? it->Kind : Gardner::Need::None;
    }

    Gardner::Errand ErrandOf(uint32_t aPlayer) const noexcept
    {
        const auto it = std::find_if(Needs.begin(), Needs.end(), [&](const auto& acNeed) { return acNeed.Player == aPlayer; });
        return it != Needs.end() ? it->What : Gardner::Errand{};
    }

    // The party has killed them before, and this player's own one falls as soon as their quest is ready. That can take longer than the
    // kill is remembered. It is still the same one.
    struct Fall
    {
        uint32_t Player{}, Striker{};
        uint64_t Until{}; // Their game waits no longer than this.
    };
    std::optional<Fall> Fell{};

    void SetNeed(uint32_t aPlayer, Gardner::Need aNeed, uint64_t aAskedAt = 0, bool aHunted = false, const Gardner::Errand& acWhat = {}) noexcept
    {
        const auto it = std::find_if(Needs.begin(), Needs.end(), [&](const auto& acNeed) { return acNeed.Player == aPlayer; });
        const uint64_t away = it != Needs.end() ? it->AwayAt : 0, differs = it != Needs.end() ? it->DiffersAt : 0;
        std::erase_if(Needs, [&](const auto& acNeed) { return acNeed.Player == aPlayer; });
        if (aNeed != Gardner::Need::None)
            Needs.push_back({aPlayer, aNeed, aAskedAt, aHunted, away, aNeed == Gardner::Need::Story ? acWhat : Gardner::Errand{}, differs});
    }

    // Since when this player's quest has wanted something else than the owner's
    uint64_t DiffersSince(uint32_t aPlayer, bool aDiffers, uint64_t aNow) noexcept
    {
        const auto it = std::find_if(Needs.begin(), Needs.end(), [&](const auto& acNeed) { return acNeed.Player == aPlayer; });
        if (it == Needs.end())
            return aNow;
        it->DiffersAt = !aDiffers ? 0 : it->DiffersAt ? it->DiffersAt : aNow;
        return aDiffers ? it->DiffersAt : aNow;
    }

    // For how long this NPC has been somewhere else than the player who needs them
    uint64_t AwayFrom(uint32_t aPlayer, bool aAway, uint64_t aNow) noexcept
    {
        const auto it = std::find_if(Needs.begin(), Needs.end(), [&](const auto& acNeed) { return acNeed.Player == aPlayer; });
        if (it == Needs.end())
            return 0;
        it->AwayAt = !aAway ? 0 : it->AwayAt ? it->AwayAt : aNow;
        return aAway ? aNow - it->AwayAt : 0;
    }

    // Whether it goes for them in their game as well
    bool Hunts(uint32_t aPlayer) const noexcept
    {
        return std::any_of(Needs.begin(), Needs.end(), [&](const auto& acNeed) { return acNeed.Player == aPlayer && acNeed.Hunted; });
    }

    // A player's list of needs may have left before they learned the number of somebody they had just asked for.
    bool JustAsked(uint32_t aPlayer, uint64_t aNow) const noexcept
    {
        return std::any_of(Needs.begin(), Needs.end(), [&](const auto& acNeed)
                           { return acNeed.Player == aPlayer && acNeed.AskedAt && aNow - acNeed.AskedAt < 2000; });
    }

    // Their own one is somewhere else in their save, so their game can't run this NPC.
    bool ShowsStandIn(uint32_t aPlayer) const noexcept { return std::find(StandIns.begin(), StandIns.end(), aPlayer) != StandIns.end(); }

    // Their game goes on with its own one for now, or it has not met this NPC.
    bool GoesWithout(uint32_t aPlayer, uint64_t aNow) const noexcept
    {
        return std::any_of(Without.begin(), Without.end(), [&](const auto& acAbsence) { return acAbsence.Player == aPlayer && Gardner::HasNone(acAbsence.ToldAt, aNow); });
    }

    // Whether the log has not said yet that this player goes without them, and why
    bool IsNews(uint32_t aPlayer, std::string_view aReason) noexcept
    {
        const auto it = std::find_if(Reasons.begin(), Reasons.end(), [&](const auto& acReason) { return acReason.first == aPlayer; });
        if (it != Reasons.end() && it->second == aReason)
            return false;
        if (it != Reasons.end())
            it->second = aReason;
        else
            Reasons.emplace_back(aPlayer, aReason);
        return true;
    }

    void SetWithout(uint32_t aPlayer, std::optional<uint64_t> aToldAt) noexcept
    {
        std::erase_if(Without, [&](const auto& acAbsence) { return acAbsence.Player == aPlayer; });
        if (aToldAt)
            Without.push_back({aPlayer, *aToldAt});
    }

    struct Needed
    {
        uint32_t Player;
        Gardner::Need Kind;
        uint64_t AskedAt; // when it came with a request for this NPC
        bool Hunted;      // their copy of this NPC goes for them, and only the owner's game could let it strike
        uint64_t AwayAt;  // since when the owner has this NPC somewhere else, zero while they are in the same place
        Gardner::Errand What; // what their quest wants of this NPC
        uint64_t DiffersAt; // since when that is something else than what the owner's quest wants, zero while it is the same
    };

    struct Absence
    {
        uint32_t Player;
        uint64_t ToldAt;
    };

    Player* pOwner;
    uint32_t OwnershipEpoch;
    // Whose save can't do without this NPC right now
    Vector<Needed> Needs{};
    // Whose save has made this NPC. No other save has one like it, so somebody else runs it only for a talk.
    uint32_t Maker{};
    // Whom this NPC attacks in its owner's game
    std::optional<uint32_t> Victim{};
    uint32_t Facing{}; // whom it fights at this moment, if that is somebody else
    uint64_t Since{}; // when it came to its owner from another one
    uint64_t NextNote{}; // before that the log does not say again that an attacked player can't have it
    bool JustDrew{};  // has drawn a weapon, and the owner has not said yet whether there is a fight
    bool OldFight{};  // holds a weapon since a fight in a former owner's game, and has had none here
    bool Along{};     // travels with the owner, so partners who have one of their own see this one as well
    Vector<uint32_t> InvalidOwners{};
    Vector<uint32_t> StandIns{};
    uint32_t AskedToSee{}; // the owner has none to run, and wanted to see this one
    Vector<Absence> Without{};
    Vector<std::pair<uint32_t, std::string_view>> Reasons{}; // literals from the server's own code
    uint64_t RefusedAt{};
    Gardner::Conversation Conversation{};
    SceneKey OfferedScene{};
    uint64_t SceneMembership{};
    uint64_t OfferedAt{};
    Gardner::GuardEncounter Guard{};
    uint64_t GuardSheathedAt{};
    // The last turn that ended only because its player fell silent.
    uint32_t TakenFrom{};
    uint32_t TakenEpoch{};
    uint64_t TakenAt{};
};
