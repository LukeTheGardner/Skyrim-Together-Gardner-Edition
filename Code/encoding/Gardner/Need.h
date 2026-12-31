#pragma once

#include <cstdint>

// Every player's save has its own quests, but only one game can run an NPC. These rules say what a partner's game may do
// to somebody whom this save still needs.
namespace Gardner
{
// What this save knows about an NPC
struct Bond
{
    bool Copied;    // is here only because a partner's game has them
    bool Essential; // must not die in this save yet
    bool Enemy;     // would fight this player as well
    bool Named;     // the only one of their kind
    bool Cast;      // has a part in a quest of this save
    bool Company;   // travels with this player
    bool Early;     // an enemy whose death this save's quest could not count yet
    bool Wanted;    // no enemy, but this save's quest waits for their death at this very step, or this player has decided on it
    bool Choice;    // a quest leaves it to the player whether they die, and nothing shows that this player has decided on it
};

// Whether it matters to this save who they are. Nameless enemies, guards and animals come and go for everybody.
[[nodiscard]] constexpr bool Matters(const Bond& acBond) noexcept
{
    return !acBond.Copied && (acBond.Essential || acBond.Named || acBond.Cast || acBond.Company);
}

// Enemies fall for the whole party. A friend dies only in the game that killed them, unless this player has the same order.
// Nobody but the player decides about somebody whom a quest lets them spare, not even while they fight each other.
[[nodiscard]] constexpr bool LivesOn(const Bond& acBond) noexcept
{
    return !acBond.Copied && (acBond.Early || acBond.Choice || (Matters(acBond) && (acBond.Essential || (!acBond.Enemy && !acBond.Wanted))));
}

// Somebody whom the game rolls again and again, such as a guard on a wall. What is written on such a body is gone with it.
// On anybody else it would stay in the save.
[[nodiscard]] constexpr bool Faceless(const Bond& acBond, bool aLeveled) noexcept
{
    return !acBond.Named && (acBond.Copied || (aLeveled && !Matters(acBond)));
}

// Why this save can't leave an NPC to a partner's game right now
enum class Need : uint8_t
{
    None,
    Grudge,  // after this player, or this player is after them
    Fight,   // an enemy who has a name or a part in a quest, or somebody whom a quest wants dead
    Company, // travels with this player
    Story    // a quest sends them somewhere or leads their fight, or they talk to this player
};

// What is going on between an NPC and this player
struct Moment
{
    bool Busy;     // they talk to each other, or a quest of this save plays a scene with the NPC
    bool Fighting; // the NPC is in a fight
    bool Sent;     // a quest of this save tells the NPC what to do
    bool Struck;   // this player hit the NPC a moment ago
    bool Owed;     // a guard who still has this player's fine to collect
    bool Led;      // a quest leads the fight with the NPC from step to step, or waits until they go down on their knees
    bool Chats;    // nobody but nameless enemies of this player takes part in the scene, such as bandits at their fire
};

// What a quest wants of somebody whom it needs (Need::Story). Mostly they only have to stand, sit or walk somewhere. While two players
// are on the same step, one of them is enough for both.
struct Errand
{
    static constexpr uint32_t kNoTask = 0; // only this save's own one will do

    uint32_t Task{}; // which packages they follow. An odd number is a walk whose end takes a step of the quest.
    bool Own{};      // right now they talk to this player, or a scene goes on with them

    [[nodiscard]] static constexpr uint32_t Number(uint32_t aRow, bool aOnTheWay) noexcept { return (aRow + 1) << 1 | uint32_t{aOnTheWay}; }
    [[nodiscard]] constexpr bool OnTheWay() const noexcept { return Task & 1; }

    // Several quests can have plans with the same person.
    constexpr void Join(uint32_t aTask) noexcept
    {
        const uint32_t both = ((Task >> 1) * 1000003u + (aTask >> 1)) << 1 | ((Task | aTask) & 1);
        Task = Task && aTask ? both | uint32_t{both < 2} << 1 : kNoTask;
    }

    bool operator==(const Errand&) const noexcept = default;
};

// Whether a game can do with the copy of the one that another game runs. A scene over there may go on without this player. But at the end
// of a walk it is time for the own one, because nobody else could take that step here.
[[nodiscard]] constexpr bool CopyWillDo(const Errand& acRuns, const Errand& acSees) noexcept
{
    return acSees.Task != Errand::kNoTask && !acSees.Own && acRuns.Task == acSees.Task && !(acRuns.Own && acSees.OnTheWay());
}

// A step reaches the partner a little later. Until then the two seem to want different things.
[[nodiscard]] constexpr bool MayCatchUp(const Errand& acRuns, const Errand& acSees, uint64_t aDiffersSince, uint64_t aNow) noexcept
{
    return acRuns.Task != Errand::kNoTask && acSees.Task != Errand::kNoTask && !acSees.Own && !(acRuns.Own && acSees.OnTheWay()) &&
           aNow < aDiffersSince + 5000;
}

// Reads what somebody else sent. An unknown reason is none.
template <class Reader> [[nodiscard]] Need ReadNeed(Reader& aReader) noexcept
{
    uint64_t value{};
    aReader.ReadBits(value, 3);
    return value <= static_cast<uint64_t>(Need::Story) ? static_cast<Need>(value) : Need::None;
}

[[nodiscard]] constexpr Need NeedOf(const Bond& acBond, const Moment& acNow) noexcept
{
    // No quest of this save knows them. But whoever talks to them has to run them, or their part of the talk never happens.
    if (acBond.Copied)
        return acNow.Busy && !(acBond.Enemy && acNow.Fighting) ? Need::Story : Need::None;
    // Each step of the script waits for what the NPC did in this same game. A copy does it at another time or not at all.
    if (acNow.Led)
        return Need::Story;
    // An enemy who shouts during the fight goes on fighting everybody. Bandits at their fire are enemies before it begins as well.
    // If each game had its own ones, a player could fight them beside a partner who still sees them sitting there.
    if (acNow.Busy && !(acBond.Enemy && (acNow.Fighting || (acNow.Chats && !acBond.Named && !acBond.Essential && !acBond.Early))))
        return Need::Story;
    // This save gains nothing from the fight yet. A partner whose quest is ready runs it.
    if (acBond.Enemy && acBond.Early)
        return Need::None;
    // An enemy with a part in a quest is still an enemy. The party fights them together. The same goes for the target of a contract,
    // wherever the quest sends them meanwhile. If each game kept its own one, a blow could never count for a partner with the same job.
    if (acBond.Wanted || (acBond.Enemy && (acBond.Named || acBond.Cast)))
        return Need::Fight;
    if (acNow.Sent)
        return Need::Story;
    if (acBond.Company)
        return Need::Company;
    return acBond.Enemy || acNow.Struck || acNow.Owed ? Need::Grudge : Need::None;
}

[[nodiscard]] constexpr bool Fights(Need aNeed) noexcept
{
    return aNeed == Need::Grudge || aNeed == Need::Fight;
}

// Somebody can live in one save and lie dead in a partner's, for example the target of a job in a place that the partner has
// cleared before. This says which bodies count less than the living one. The whole party sees the living one then.
enum class Outlasts : uint8_t
{
    Nobody,
    OldBody, // one from before this session
    AnyBody,
    FallsToo // none that the party has killed in this session, because they fall with it, see FallsLate
};

template <class Reader> [[nodiscard]] Outlasts ReadOutlasts(Reader& aReader) noexcept
{
    uint64_t value{};
    aReader.ReadBits(value, 2);
    return value <= static_cast<uint64_t>(Outlasts::FallsToo) ? static_cast<Outlasts>(value) : Outlasts::Nobody;
}

// An enemy who falls with the party's one (aFalls) stays down. So does a friend whom the party has just killed. An enemy whose
// death would come too early waits alone. Whomever a quest leads through a scene or a fight falls once in every game, and nobody
// wants the partner's one to turn up in the middle of that. Whoever has waited for a quest (aWaited) gets the whole party, and it
// makes no difference when the partner's one fell.
[[nodiscard]] constexpr Outlasts OutlastsOf(Need aNeed, bool aEarly, bool aFalls, bool aWaited = false) noexcept
{
    if (aEarly)
        return Outlasts::Nobody;
    if (aWaited)
        return Outlasts::AnyBody;
    return aNeed == Need::None || aNeed == Need::Story || aFalls ? Outlasts::OldBody : Outlasts::AnyBody;
}

[[nodiscard]] constexpr bool Replaces(Outlasts aLiving, bool aFreshBody) noexcept
{
    return aLiving == Outlasts::AnyBody || (aLiving != Outlasts::Nobody && !aFreshBody);
}

inline constexpr uint64_t kLateFall = 30 * 60 * 1000; // how long a kill of the party counts for whoever comes late

// A partner has killed somebody whom this save's quest wants dead as well, and this player comes later. They fall here too then, like
// for a player who has stood beside it. As long as the quest leads them through a scene, or could not count the death yet, they live.
// Whoever has nothing to do with a quest waits for this player, however well known they are.
[[nodiscard]] constexpr bool FallsLate(const Bond& acBond, Need aNeed) noexcept
{
    return aNeed == Need::Fight && !acBond.Copied && !acBond.Company && ((acBond.Enemy && acBond.Cast) || acBond.Wanted) && !LivesOn(acBond);
}

enum class Outcome : uint8_t
{
    Stay, // the owner's game goes on running the NPC for everybody
    Take, // the other game runs the NPC from here on
    Part  // both need the NPC, so the other game goes on with its own
};

// What becomes of an NPC when a second game needs them. The game of whoever an enemy attacks runs the fight, because only
// there a block or a step aside counts.
[[nodiscard]] constexpr Outcome Settle(Need aOwner, Need aOther, bool aAttacked = false) noexcept
{
    if (aAttacked && Fights(aOwner) && Fights(aOther))
        return Outcome::Take;
    if (aOther == Need::None || (Fights(aOwner) && Fights(aOther)) || (aOwner == Need::Company && aOther == Need::Grudge))
        return Outcome::Stay;
    if (aOwner == Need::None || (aOwner == Need::Grudge && aOther == Need::Company))
        return Outcome::Take;
    return Outcome::Part;
}

// The same with what the quests want. Two players on the same step share the person.
[[nodiscard]] constexpr Outcome Settle(Need aOwner, const Errand& acOwner, Need aOther, const Errand& acOther, bool aAttacked = false) noexcept
{
    const auto outcome = Settle(aOwner, aOther, aAttacked);
    return outcome == Outcome::Part && aOwner == Need::Story && aOther == Need::Story && CopyWillDo(acOwner, acOther) ? Outcome::Stay : outcome;
}

// This save's own enemy has fought in a scene of its quest. As a partner's copy it is in no fight of this game any more, and a
// dragon never has a weapon in hand that could tell. If the scene counted for more then, this save would take its own one back, see
// it fight, leave it to the partner again, and so on every two seconds. Many are enemies only while they fight, so that is remembered too.
struct SceneFight
{
    static constexpr uint64_t kCalm = 10000;

    uint32_t Scene{}; // in which this player's enemy has fought here
    uint64_t ArmedAt{};

    // Whether the NPC counts as fighting. The scene is zero while none is playing. Once the owner's one has had a weapon in hand, the
    // fight is over when it has been without one for a while.
    constexpr bool See(uint32_t aScene, bool aInCombat, bool aCopy, bool aOwnersWeapon, bool aEnemy, uint64_t aTick) noexcept
    {
        if (!aCopy)
            *this = {aInCombat && aEnemy ? aScene : 0};
        else if (aScene != Scene || (ArmedAt && !aOwnersWeapon && aTick >= ArmedAt + kCalm))
            *this = {};
        else if (Scene && aOwnersWeapon)
            ArmedAt = aTick;
        return aInCombat || (aCopy && (aOwnersWeapon || Scene));
    }
};

// Two games need the same person, for example because both players have hired them. Each player keeps their own one. If one of the
// two travels with their player, the partner sees that one as well.
[[nodiscard]] constexpr bool KeepsBoth(Need aNeed, bool aAlong, bool aOtherAlong) noexcept
{
    return aNeed >= Need::Company && (aAlong || aOtherAlong);
}

// While a player's world stands still, so do the people it runs. This says who of them carries on with a partner nearby.
// An enemy does if the partner is one to them as well. A guard is after a crime that only their own player knows.
[[nodiscard]] constexpr bool CarriesOn(Need aOwner, Need aPartner, bool aWildFight, bool aGuard) noexcept
{
    return aOwner == Need::None || (Fights(aOwner) && !aGuard && (aWildFight || Fights(aPartner)));
}

// Whom an NPC attacks. The first one counts at once. An enemy who turns from one player to the other has to stay with it
// for a while, or it would change hands with every blow.
struct Aim
{
    static constexpr uint32_t kSomebody = ~0u; // the fight began in another game, or it is not clear yet whom it is with

    uint32_t Target{}, Next{};
    uint64_t NextSince{}, SeenAt{};

    // The NPC comes from another game in the middle of a fight. It goes back there only if it really turns away from this
    // player.
    constexpr void Adopt(uint64_t aTick) noexcept { *this = {kSomebody, 0, 0, aTick}; }

    // Nothing moves while a menu pauses the game.
    constexpr uint32_t Wait(uint64_t aTick) noexcept
    {
        Next = 0;
        SeenAt = aTick;
        return Target;
    }

    // Out of sight means zero. After ten seconds of that the fight is over. If the NPC has stopped fighting and put the weapon
    // away (aCalm), two are enough, because it may be after a partner in their game by now.
    constexpr uint32_t See(uint32_t aTarget, uint64_t aTick, bool aCalm = false) noexcept
    {
        if (!aTarget)
        {
            if (Target && aTick >= SeenAt + (aCalm && Target != kSomebody ? 2000 : 10000))
                *this = {};
            // Two glances at the other one with nothing in between say nothing about that time.
            else if (aTick >= SeenAt + 2500)
                Next = 0;
            return Target;
        }
        // Two glances with nothing in between say nothing about that time, see above.
        if (aTick >= SeenAt + 2500)
            Next = 0;
        SeenAt = aTick;
        if (!Target || aTarget == Target)
        {
            Target = aTarget;
            Next = 0;
        }
        else if (aTarget != Next)
        {
            Next = aTarget;
            NextSince = aTick;
        }
        else if (aTick >= NextSince + 10000)
        {
            Target = aTarget;
            Next = 0;
        }
        return Target;
    }
};

// Two versions of an NPC who went their own ways become one again. One of them jumps to the other, so they have to be
// close, unless it is an enemy or somebody who has just come along with a partner.
[[nodiscard]] constexpr bool MayMeet(Need aOwner, Need aOther, float aDistanceSquared) noexcept
{
    return aDistanceSquared <= 512.f * 512.f || (Fights(aOwner) && Fights(aOther)) || (aOwner == Need::Company && aOther == Need::None);
}

// A scene stops between two lines and an enemy loses sight of somebody. What was needed stays so for a while.
struct Want
{
    static constexpr uint64_t kPause = 10000;

    Need Kind{};
    uint64_t SeenAt{};
    Errand What{};
    uint64_t OwnUntil{};

    constexpr Need See(Need aNow, uint64_t aTick, const Errand& acWhat = {}) noexcept
    {
        if (aNow != Need::None)
        {
            Kind = aNow;
            SeenAt = aTick;
            What = aNow == Need::Story ? acWhat : Errand{};
            if (What.Own)
                OwnUntil = aTick + kPause;
        }
        // Between two scenes nobody changes places.
        What.Own = Kind == Need::Story && aTick < OwnUntil;
        if (aNow == Need::None && Kind != Need::None && aTick >= SeenAt + kPause)
            *this = {};
        return Kind;
    }
};
}
