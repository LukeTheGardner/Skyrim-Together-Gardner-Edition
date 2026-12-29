#pragma once

#include <algorithm>
#include <compare>
#include <cstdint>
#include <string_view>

namespace Gardner
{
// Whose Skyrim something belongs to. A party shares one world. Everybody else plays in a world of their own, on the
// same server and in the same places. The people, bodies, chests and locks of another world are not there for a player,
// and what others do to them never reaches that player's quests.
struct Realm
{
    uint64_t Key{};

    static constexpr Realm OfParty(uint32_t aParty) noexcept { return {(uint64_t{1} << 32) | aParty}; }
    static constexpr Realm OfPlayer(uint32_t aPlayer) noexcept { return {aPlayer}; }

    friend constexpr auto operator<=>(const Realm&, const Realm&) = default;
};

// Every way to strike with a hand: left, right or both, with or without power. A shield bash counts as a left or right
// attack.
constexpr bool Swing(uint32_t aAction) noexcept
{
    switch (aAction)
    {
    case 0x13004: case 0x13005: case 0x13383: case 0x2E2F6: case 0x2E2F7: case 0x50C96: return true;
    default: return false;
    }
}

// The same buttons nock an arrow, charge a spell, raise a shield or get the weapon out. That strikes nobody, and what a
// bow or a spell launches travels on its own.
constexpr bool Swing(uint32_t aAction, std::string_view aEvent) noexcept
{
    constexpr std::string_view ready[] = {"bowattack", "crossbow", "mlh_", "mrh_", "dualmagic_", "dual_magic_",
                                          "ritualspell", "magic_equip", "weapequip", "combatstancestart", "blockstart"};
    const auto same = [](char aKnown, char aGiven) { return aKnown == (aGiven >= 'A' && aGiven <= 'Z' ? aGiven - 'A' + 'a' : aGiven); };
    return Swing(aAction) && std::none_of(std::begin(ready), std::end(ready), [&](std::string_view aStart)
    {
        return aEvent.size() >= aStart.size() && std::equal(aStart.begin(), aStart.end(), aEvent.begin(), same);
    });
}
}
