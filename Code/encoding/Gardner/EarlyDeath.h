#pragma once

#include <Gardner/Story.h>

namespace Gardner
{
// An enemy whose death only counts once this save's own quest has come to a certain step. If they fell with a partner's one
// before that, the quest would wait forever for somebody who is dead already.
struct EarlyDeath
{
    uint32_t Who; // the placed one
    uint32_t First, Count; // It is too early for as long as these checks hold.
};

// The rows are in order. More than one quest can wait for the same enemy.
template <class Read>
[[nodiscard]] constexpr bool DiesTooEarly(std::span<const EarlyDeath> acRows, std::span<const Story::Check> acChecks, uint32_t aWho, Read&& aRead) noexcept
{
    const auto rows = std::ranges::equal_range(acRows, aWho, {}, &EarlyDeath::Who);
    return std::ranges::any_of(rows, [&](const EarlyDeath& acRow) { return Story::Holds(acChecks.subspan(acRow.First, acRow.Count), aRead); });
}

// Somebody who is no enemy, but whose death a quest asks for without leaving a choice, such as a contract. Two players with the
// same order carry it out together.
struct WantedDeath
{
    uint32_t Who; // the placed one
    uint32_t Quest;
    uint16_t Stage; // The quest waits for the death while it stands here.
};

template <class Read>
[[nodiscard]] constexpr bool IsWanted(std::span<const WantedDeath> acRows, uint32_t aWho, Read&& aRead) noexcept
{
    const auto rows = std::ranges::equal_range(acRows, aWho, {}, &WantedDeath::Who);
    return std::ranges::any_of(rows, [&](const WantedDeath& acRow)
        { return aRead(Story::Check{acRow.Quest, 0, 0, Story::Fact::Stage, Story::Relation::Equal, false}) == acRow.Stage; });
}

// Somebody whom a quest leaves to the player. Once this player's own words or blows have begun the fight with them, or this player has
// taken the job, their mind is made up. From then on it is as with a contract: whoever strikes the last blow, both have done it.
struct DecidedDeath
{
    uint32_t Who; // the placed one
    uint32_t First, Count; // The decision has been made for as long as these checks hold.
};

template <class Read>
[[nodiscard]] constexpr bool HasDecided(std::span<const DecidedDeath> acRows, std::span<const Story::Check> acChecks, uint32_t aWho, Read&& aRead) noexcept
{
    const auto rows = std::ranges::equal_range(acRows, aWho, {}, &DecidedDeath::Who);
    return std::ranges::any_of(rows, [&](const DecidedDeath& acRow) { return Story::Holds(acChecks.subspan(acRow.First, acRow.Count), aRead); });
}
}
