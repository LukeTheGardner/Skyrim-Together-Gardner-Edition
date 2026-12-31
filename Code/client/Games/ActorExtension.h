#pragma once

#include <Structs/ActionEvent.h>
#include <Gardner/MoveQueue.h>
#include <Gardner/Moves.h>
#include <chrono>

struct ActorExtension
{
    enum
    {
        kRemote = 1 << 0,
        kPlayer = 1 << 1,
        kCorpse = 1 << 2,
        kOutsider = 1 << 3,
        kPrivate = 1 << 4,
        kStandIn = 1 << 5,
        kStocked = 1 << 6,
        kReplica = 1 << 7,
        kImperial = 1 << 8,
        kSons = 1 << 9,
        kTheirSoldier = 1 << 10,
        kOfStory = 1 << 11,
        kFades = 1 << 12,
        kKeepsLook = 1 << 13,
        kOverlooked = 1 << 14,
        kLeaving = 1 << 15,
        kBeside = 1 << 16,
    };

    enum class ReconciliationStage
    {
        None,
        WaitingForDisable,
        WaitingFor3D
    };

    bool IsRemote() const noexcept;
    bool NetworkMotion() const noexcept { return IsRemote() && !(onlineFlags & kCorpse); }
    bool IsRemoteCorpse() const noexcept { return IsRemote() && (onlineFlags & kCorpse); }
    void SetRemoteCorpse(bool aDead) noexcept
    {
        if (aDead && IsRemote() && !IsPlayer())
            onlineFlags |= kCorpse;
        else
            onlineFlags &= ~kCorpse;
    }
    bool IsLocal() const noexcept;
    bool IsPlayer() const noexcept;
    bool IsRemotePlayer() const noexcept;
    bool IsLocalPlayer() const noexcept;
    // Another player who is visible here but plays in a world of their own, the horse they ride, or a summoned creature
    // whose master is not here yet. Nobody takes notice of them.
    bool IsOutsider() const noexcept { return IsRemote() && (onlineFlags & kOutsider); }
    void SetOutsider(bool aSet) noexcept { onlineFlags = aSet ? onlineFlags | kOutsider : onlineFlags & ~kOutsider; }
    // An NPC that only this game knows. A partner who is visible here can't see it.
    bool IsPrivate() const noexcept { return onlineFlags & kPrivate; }
    void SetPrivate(bool aSet) noexcept { onlineFlags = aSet ? onlineFlags | kPrivate : onlineFlags & ~kPrivate; }
    // Such an NPC stands still like a copy until this save's quest is ready for the fight. They hurt nobody and nobody hurts them.
    bool IsHeldBack() const noexcept { return IsPrivate() && IsRemote() && !IsPlayer(); }
    // Somebody unique whom a quest of this save is leading right now, see StoryService::NeedOf.
    bool IsOfStory() const noexcept { return onlineFlags & kOfStory; }
    void SetOfStory(bool aSet) noexcept { onlineFlags = aSet ? onlineFlags | kOfStory : onlineFlags & ~kOfStory; }
    // An enemy whom this game has rolled as somebody else than the partner's, and who does not change any more. See CharacterService::KeepLook.
    bool KeepsLook() const noexcept { return onlineFlags & kKeepsLook; }
    void SetKeepsLook(bool aSet) noexcept { onlineFlags = aSet ? onlineFlags | kKeepsLook : onlineFlags & ~kKeepsLook; }
    // Another player in a private place where they would count as an intruder, see CharacterService::SettleGuests. Its people take
    // no notice of them as long as nobody has a weapon out.
    bool IsOverlooked() const noexcept { return IsRemotePlayer() && (onlineFlags & kOverlooked); }
    void SetOverlooked(bool aSet) noexcept { onlineFlags = aSet ? onlineFlags | kOverlooked : onlineFlags & ~kOverlooked; }
    // The partner's one of somebody who is somewhere else in this save. Everybody can see and fight them, but this player's
    // quests know another one.
    bool IsStandIn() const noexcept { return IsRemote() && (onlineFlags & kStandIn); }
    void SetStandIn(bool aSet) noexcept { onlineFlags = aSet ? onlineFlags | kStandIn : onlineFlags & ~kStandIn; }
    // A partner's companion whom this player has as well. This player's own one can stand right beside it, so it is of no use to
    // anybody here, dead or alive.
    bool IsBeside() const noexcept { return IsStandIn() && (onlineFlags & kBeside); }
    void SetBeside(bool aSet) noexcept { onlineFlags = aSet ? onlineFlags | kBeside : onlineFlags & ~kBeside; }
    // It carries what the partner's one carries. Until then it has the things of its record, and this player's own one still
    // has those as well.
    bool IsStocked() const noexcept { return onlineFlags & kStocked; }
    void SetStocked(bool aSet) noexcept { onlineFlags = aSet ? onlineFlags | kStocked : onlineFlags & ~kStocked; }
    // This session made the body and takes it away again. Everybody else stays in this player's save, even somebody whom one
    // of its own scripts has placed.
    bool IsReplica() const noexcept { return onlineFlags & kReplica; }
    void SetReplica() noexcept { onlineFlags |= kReplica; }
    // Such a body on its way out, see CharacterService::TakeAway. It only stands there until nobody goes for it any more.
    bool IsLeaving() const noexcept { return onlineFlags & kLeaving; }
    void SetLeaving() noexcept { onlineFlags |= kLeaving; }
    // A copy whose scripts would change this save if they died here, see Gardner/Copies.h. This game runs them only for a talk, and
    // no blow is the last one until they are back.
    void SetFades(bool aSet) noexcept { onlineFlags = aSet ? onlineFlags | kFades : onlineFlags & ~kFades; }
    bool IsLent() const noexcept { return !(onlineFlags & kRemote) && (onlineFlags & kFades); }
    // A soldier for one side of the civil war. Theirs is a stand-in for somebody whom this save has switched off, because the war
    // stands differently here, see CharacterService::SettleGarrisons.
    void SetSoldier(bool aImperial, bool aSons, bool aTheirs) noexcept
    {
        onlineFlags = (onlineFlags & ~(kImperial | kSons | kTheirSoldier)) | (aImperial ? kImperial : 0) | (aSons ? kSons : 0) |
                      (aTheirs ? kTheirSoldier : 0);
    }
    bool IsTheirSoldier() const noexcept { return onlineFlags & kTheirSoldier; }
    // One of them belongs to this save, the other one to a partner's, and they are enemies. Both can fight anybody else.
    bool KeepsApart(const ActorExtension& acOther) const noexcept
    {
        constexpr uint32_t sides = kImperial | kSons;
        const uint32_t own = onlineFlags & sides, other = acOther.onlineFlags & sides;
        return own && other && (own | other) == sides && IsTheirSoldier() != acOther.IsTheirSoldier();
    }
    void SetRemote(bool aSet) noexcept;
    // Nothing carries a copy while somebody else runs it. A spider that has just left its place under a ceiling hangs in the air
    // when this game takes over, and falls down. Nobody has thrown it, so it lands unhurt, however high that was.
    bool Lands() const noexcept
    {
        return IsLocal() && LetGoAt != std::chrono::steady_clock::time_point{} && std::chrono::steady_clock::now() - LetGoAt < std::chrono::seconds(4);
    }
    void SetPlayer(bool aSet) noexcept;

    ActionEvent LatestAnimation{};
    Gardner::Attempts Attempts{};
    size_t GraphDescriptorHash = 0;
    uint64_t GraphDescriptorProjectKey = 0;

    // How much health, magicka and stamina the owner's one of this copy has at most. Zero is not known.
    float OwnersMost[3]{};

    // TODO: atomic? bool instead? maybe simplify to `IsReenabling()` ?
    // Protects discovery while rebuilding a leveled NPC.
    ReconciliationStage Reconciliation{ReconciliationStage::None};

    enum class WeaponStance : uint8_t
    {
        Unknown,
        Drawn,
        Sheathed
    };

    // Whether this copy itself got its weapon out or put it away, by its own draw or by playing the one of its owner.
    WeaponStance Stance{WeaponStance::Unknown};

    // When this copy was last asleep in its lair, and when this game took it over soon after that
    std::chrono::steady_clock::time_point LairAt{}, LetGoAt{};

    // The state of a copy after an action of its owner. A new body has drawn nothing yet. With the owner's weapon state it
    // would count as drawn, nobody would draw for it any more, and its graph would ignore every shot and blow.
    uint32_t FollowStance(uint32_t aOwn, uint32_t aOwner) noexcept
    {
        constexpr uint32_t weapon = 7 << 5;
        const auto stance = [](uint32_t aState) { return (aState >> 5 & 7) >= 3 ? WeaponStance::Drawn : WeaponStance::Sheathed; };
        if (stance(aOwn) == stance(aOwner))
            Stance = stance(aOwner);
        return Stance == stance(aOwner) ? aOwner : (aOwner & ~weapon) | (aOwn & weapon);
    }

    void PlayedMove(uint32_t aAction, const char* acpEvent) noexcept
    {
        // The attack button gets a weapon out as well.
        if (aAction == 0x132AF || !_stricmp(acpEvent, "WeapEquip") || !_stricmp(acpEvent, "Magic_Equip") || !_stricmp(acpEvent, "combatStanceStart"))
            Stance = WeaponStance::Drawn;
        else if (aAction == 0x46BAF)
            Stance = WeaponStance::Sheathed;
    }

    // Where this save wants a copy. Written by the two hooks in Actor.cpp, read before the copy is shown again.
    Gardner::MoveQueue MoveQueue{};

private:
    uint32_t onlineFlags{0};
};
