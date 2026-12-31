#pragma once

#include <algorithm>
#include <cstdint>
#include <span>

// Every game runs its own quests. These rules decide which NPCs a player's own quests hold right now and which steps
// of a companion count for this player too. They only read what a client knows about its own quests.
namespace Gardner::Story
{
enum class Fact : uint8_t
{
    Done,      // the stage has been completed
    Stage,     // the quest's current stage
    Running,   // the quest runs
    Completed, // the quest is finished
    Filled,    // somebody has the role
    Carries,   // how many of an item the player has
    Global,    // one of the game's own counters
    Speaker,   // whether whoever says the line has this role in the player's own quest
    Person,    // whether it is this person
    Level,     // the player's level
    Skill,     // one of the player's skills
    Rank,      // what the speaker thinks of the player, from -4 to 4
    Member,    // whether the player belongs to this faction
    Along,     // whether the companion has taken this step in the same talk
    Among,     // whether whoever says the line, or whoever else it is about, belongs to this faction
    Foe        // whether this faction has become an enemy of the player's
};

enum class Relation : uint8_t
{
    Equal,
    Not,
    Above,
    AtLeast,
    Below,
    AtMost
};

// One condition from the game's data. Conditions the client can't read are left out when the table is made.
struct Check
{
    uint32_t About; // a quest, an item, a counter, a person or a faction
    uint16_t Stage; // or the role, or the skill
    int16_t Value;
    Fact Asks;
    Relation Is;
    bool Or; // one of this check and the next is enough
};

[[nodiscard]] constexpr bool Compare(int32_t aLeft, Relation aIs, int32_t aRight) noexcept
{
    switch (aIs)
    {
    case Relation::Equal: return aLeft == aRight;
    case Relation::Not: return aLeft != aRight;
    case Relation::Above: return aLeft > aRight;
    case Relation::AtLeast: return aLeft >= aRight;
    case Relation::Below: return aLeft < aRight;
    case Relation::AtMost: return aLeft <= aRight;
    }
    return false;
}

// Whether a check says who speaks, and not only who does not
[[nodiscard]] constexpr bool Names(const Check& acCheck) noexcept
{
    return (acCheck.Asks == Fact::Speaker || acCheck.Asks == Fact::Person || acCheck.Asks == Fact::Among) && Compare(1, acCheck.Is, acCheck.Value) &&
           !Compare(0, acCheck.Is, acCheck.Value);
}

// aRead answers a check's question with a number, as the game's own condition functions do.
template <class Read> [[nodiscard]] constexpr bool Holds(std::span<const Check> acChecks, Read&& aRead) noexcept
{
    bool any = false;
    for (size_t i = 0; i < acChecks.size(); ++i)
    {
        const Check& check = acChecks[i];
        any = any || Compare(aRead(check), check.Is, check.Value);
        if (check.Or && i + 1 < acChecks.size())
            continue;
        if (!any)
            return false;
        any = false;
    }
    return true;
}

// The tables are sorted by quest. This is the part that belongs to one of them.
template <class Row, size_t Size> [[nodiscard]] constexpr std::span<const Row> Of(const Row (&acTable)[Size], uint32_t aQuest) noexcept
{
    const auto first = std::lower_bound(acTable, acTable + Size, aQuest, [](const Row& acRow, uint32_t aId) { return acRow.Quest < aId; });
    const auto last = std::upper_bound(first, acTable + Size, aQuest, [](uint32_t aId, const Row& acRow) { return aId < acRow.Quest; });
    return {first, last};
}

// A package with which a quest steers one of its actors for as long as the checks hold
struct Hold
{
    uint32_t Quest;
    uint16_t Alias;
    uint16_t First; // position and number of the checks
    uint16_t Count;
};

// What the packages of somebody who is held that way ask for, in the game's own order. The first one whose checks hold is the one.
// Somebody whom a quest holds and who has nothing here is needed for more than to be there.
struct Task
{
    uint32_t Quest;
    uint16_t Alias;
    uint16_t First; // position and number of the checks
    uint16_t Count;
    bool Copy;      // whoever only sees a partner's one follow this package misses nothing
    bool Skips;     // the game leaves it out at some hours or after one use a day, and goes on to the next one
    uint16_t Step;  // the step at the end of the walk, or zero. Whoever hasn't taken it needs their own one to arrive.
    uint16_t Others[4]; // further roles that have to be the same one in both saves, each plus one, or zero
};

// A role of somebody whom another quest holds. Nothing can be read about it, except whether this save has it.
struct Aside
{
    uint32_t Quest;
    uint16_t Alias;
};

// Somebody whose own record sends them to the player for as long as the checks hold
struct Greeting
{
    uint32_t Reference;
    uint16_t First; // position and number of the checks
    uint16_t Count;
};

enum class Gives : uint8_t
{
    Item,     // so many of this, by the player's own level if it is a list
    RoleItem, // what has this role in the player's own quest
    Price,    // the player hands over so many of this
    RolePrice, // the player hands over what has this role
    Friend,   // whoever has the role, or the speaker, is at least this good a friend from now on
    Goal,     // a goal of a quest appears in the journal, or goes
    GoalDone, // a goal of a quest is ticked off, or open again
    Counter   // one of the game's own counters gets this number
};

// What a line does for the player beside its step
struct Gain
{
    uint32_t About; // an item, a quest or a counter
    uint16_t Role;  // or the goal
    int16_t Number;
    Gives What;
};

// What has to be true to say a line, and what comes with it
struct Way
{
    uint16_t First; // position and number of the checks
    uint16_t Count;
    uint16_t From; // how far they show that a player has come, or 0 if the game asks for more than they say
    uint16_t Gain{}; // position and number of what it gives
    uint16_t Gains{};
};

// A step that a line alone takes
struct Step
{
    uint32_t Quest;
    uint16_t Stage;
    uint16_t First; // position and number of the ways
    uint16_t Count;
    bool Accepts{}; // It belongs to accepting the quest.
    bool Asks{};    // It is a choice or costs something of worth, so the player has to say yes to it.
    bool Begins{};  // The quest does not run before.
    bool Cuts{};    // Its own code ends every scene that still comes to it.
    bool Later{};   // It belongs to accepting the quest, but whoever has accepted it another way needs it as well.
};

// What somebody has done who took such a step
struct Label
{
    uint32_t Quest;
    uint16_t Stage;
    const char* Text;
};

// A role that every game gives to somebody or something of its own choice. The goal of the quest leads there.
struct Seek
{
    uint32_t Quest;
    uint16_t Role;
};

// Whether the same quest leads two players to different places. The lists hold whom or what these roles are in their games. 0 is
// somebody whom a game has not found yet, or whom only that game knows, and says nothing. The order says nothing either, because every
// guard of a camp can have a role. Only where somebody is unknown does it tell what a goal has to be compared with.
[[nodiscard]] constexpr bool LeadsElsewhere(std::span<const uint32_t> acMine, std::span<const uint32_t> acTheirs) noexcept
{
    const auto has = [](std::span<const uint32_t> acGoals, uint32_t aGoal) { return std::find(acGoals.begin(), acGoals.end(), aGoal) != acGoals.end(); };
    for (size_t i = 0; i < std::min(acMine.size(), acTheirs.size()); ++i)
        if (acMine[i] && acTheirs[i] && !has(acTheirs, acMine[i]) && !has(acMine, acTheirs[i]))
            return true;
    // Whoever is missing in the other list can be one of its unknown ones. More than those are somebody else.
    const auto apart = [&has](std::span<const uint32_t> acGoals, std::span<const uint32_t> acOthers)
    {
        size_t missing = 0, unknown = 0;
        for (size_t i = 0; i < acGoals.size(); ++i)
            missing += acGoals[i] && !has(acOthers, acGoals[i]) && !has(acGoals.first(i), acGoals[i]);
        for (const uint32_t goal : acOthers)
            unknown += !goal;
        return missing > unknown;
    };
    return apart(acMine, acTheirs) && apart(acTheirs, acMine);
}

// A stage that something depends on. Players who chose different answers may differ in a chosen one.
struct Mark
{
    uint32_t Quest;
    uint16_t Stage;
    bool Chosen;
    bool Gate{}; // An invisible box on the way in takes it, and what follows begins there. No words lead past it. See Tools/entry_gates.py.
};

// The code of a step can complete an earlier stage, itself or through another quest. Whoever takes the step gets it as well, as if
// they had said the line. For a step that asks for a yes these are all other steps that come with it, later ones too.
struct Bring
{
    uint32_t Quest;
    uint16_t Stage;
    uint16_t Other;
};

[[nodiscard]] constexpr bool ComesWith(std::span<const Bring> acBrings, uint16_t aStage, uint16_t aOther) noexcept
{
    return std::any_of(acBrings.begin(), acBrings.end(), [&](const Bring& acBring) { return acBring.Stage == aStage && acBring.Other == aOther; });
}

// Two stages that a quest needs in any order, for example two of the things that somebody wants, with what leads to each of them. Their
// own code looks whether the others have come yet. So whoever has one of them has not gone on without the other.
struct Beside
{
    uint32_t Quest;
    uint16_t Stage;
    uint16_t Other;
};

[[nodiscard]] constexpr bool IsBeside(std::span<const Beside> acBesides, uint16_t aStage, uint16_t aOther) noexcept
{
    return std::any_of(acBesides.begin(), acBesides.end(), [&](const Beside& acBeside) { return acBeside.Stage == aStage && acBeside.Other == aOther; });
}

// What the tables say about the stages of one quest
struct Known
{
    std::span<const Mark> Marks;
    std::span<const Bring> Brings;
    std::span<const Beside> Besides;
};

enum class Verdict : uint8_t
{
    Take, // this player could have said the same line right now
    Wait, // something is still missing, the player's own quest may catch up
    Never // already done, or this player's quest went on without the step
};

// The stages that a companion had completed before, and those that came at the same time. The code of a stage often takes
// the next one. Both are in ascending order.
struct Theirs
{
    std::span<const uint16_t> Before, Since;
};

[[nodiscard]] constexpr bool Has(std::span<const uint16_t> acStages, uint16_t aStage) noexcept
{
    return std::binary_search(acStages.begin(), acStages.end(), aStage);
}

// Whether the checks of a line are content with any one of several stages, of which this is one and this player has another one. Whoever
// finds an instrument before they are sent for it comes to another stage than whoever finds it afterwards, and both hand it over with the
// same words.
[[nodiscard]] constexpr bool HasAnother(std::span<const Check> acLine, const Mark& acMark, std::span<const uint16_t> acMine) noexcept
{
    const auto comes = [&](const Check& acCheck)
    {
        return acCheck.About == acMark.Quest && (acCheck.Asks == Fact::Stage ? acCheck.Is == Relation::Equal :
                                                 acCheck.Asks == Fact::Done && Compare(1, acCheck.Is, acCheck.Value) && !Compare(0, acCheck.Is, acCheck.Value));
    };
    const auto named = [](const Check& acCheck) { return acCheck.Asks == Fact::Stage ? static_cast<uint16_t>(acCheck.Value) : acCheck.Stage; };
    for (size_t first = 0, i = 0; i < acLine.size(); ++i)
    {
        if (acLine[i].Or && i + 1 < acLine.size())
            continue;
        const auto group = acLine.subspan(first, i + 1 - first);
        first = i + 1;
        if (std::all_of(group.begin(), group.end(), comes) && std::any_of(group.begin(), group.end(), [&](const Check& acCheck) { return named(acCheck) == acMark.Stage; }) &&
            std::any_of(group.begin(), group.end(), [&](const Check& acCheck) { return Has(acMine, named(acCheck)); }))
            return true;
    }
    return false;
}

// Whether a companion had completed something on the way to a stage that this player would jump over. A different answer is
// no lack, and neither is what lies behind the point from which a line can be said, what comes with the stage, what can come after it
// just as well, or one of several stages if the line is content with another one. A gate always counts, wherever a line can be said from.
[[nodiscard]] constexpr bool Lacks(uint16_t aStage, uint16_t aFrom, std::span<const Check> acLine, const Known& acKnown, const Theirs& acTheirs,
                                   std::span<const uint16_t> acMine) noexcept
{
    return std::any_of(acKnown.Marks.begin(), acKnown.Marks.end(),
                       [&](const Mark& acMark)
                       {
                           const bool between = (acMark.Stage > aFrom || acMark.Gate) && acMark.Stage < aStage;
                           const bool theirs = Has(acTheirs.Before, acMark.Stage) || (between && Has(acTheirs.Since, acMark.Stage));
                           return !acMark.Chosen && theirs && (between || !aFrom) && !Has(acMine, acMark.Stage) &&
                                  !ComesWith(acKnown.Brings, aStage, acMark.Stage) && !IsBeside(acKnown.Besides, aStage, acMark.Stage) && !HasAnother(acLine, acMark, acMine);
                       });
}

// Whether a companion's step counts for a player who stood by. acMine are this player's completed stages. If it does, apWay
// is the way in which this player could have said the line.
template <class Read>
[[nodiscard]] constexpr Verdict Judge(uint16_t aStage, std::span<const Way> acWays, std::span<const Check> acChecks, const Known& acKnown, const Theirs& acTheirs,
                                      std::span<const uint16_t> acMine, Read&& aRead, const Way** apWay = nullptr) noexcept
{
    if (Has(acMine, aStage))
        return Verdict::Never;
    for (const Mark& mark : acKnown.Marks)
        if (mark.Stage > aStage && Has(acMine, mark.Stage) && !Has(acTheirs.Before, mark.Stage) && !Has(acTheirs.Since, mark.Stage) &&
            !IsBeside(acKnown.Besides, aStage, mark.Stage))
            return Verdict::Never;
    for (const Way& way : acWays)
        if (const auto line = acChecks.subspan(way.First, way.Count); !Lacks(aStage, way.From, line, acKnown, acTheirs, acMine) && Holds(line, aRead))
        {
            if (apWay)
                *apWay = &way;
            return Verdict::Take;
        }
    return Verdict::Wait;
}
}
