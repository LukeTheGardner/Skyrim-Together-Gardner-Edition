#include <Gardner/Copies.h>
#include <catch2/catch.hpp>

using Gardner::CopyPlan;
using Gardner::LookalikeOf;
using Gardner::MeddlesAlive;
using Gardner::MeddlesInDeath;
using Gardner::MeddlingAlive;
using Gardner::MeddlingInDeath;
using Gardner::PlanCopy;

namespace
{
constexpr CopyPlan kAsUsual{}, kNobody{false, 0, true}, kFades{true, 0, true};
constexpr uint32_t kBandit = 0x1BCD8, kLeveled = 0x1E79C, kDragon = 0x1CA03, kNarfi = 0x136C0;
constexpr uint32_t kMannequin = 0x89A85, kGorgeBandit = 0x78C18, kAshGuardian = 0x40177B6;
}

TEST_CASE("The lists of meddling scripts can be searched", "[gardner.copies]")
{
    REQUIRE(std::is_sorted(std::begin(MeddlesAlive), std::end(MeddlesAlive)));
    REQUIRE(std::is_sorted(std::begin(MeddlesInDeath), std::end(MeddlesInDeath)));
    for (uint32_t record : {*std::begin(MeddlesAlive), *std::rbegin(MeddlesAlive), kAshGuardian})
        REQUIRE(MeddlingAlive(record));
    for (uint32_t record : {*std::begin(MeddlesInDeath), *std::rbegin(MeddlesInDeath), kNarfi})
        REQUIRE(MeddlingInDeath(record));
    REQUIRE_FALSE(MeddlingAlive(kNarfi));
    REQUIRE_FALSE(MeddlingInDeath(kAshGuardian));
    REQUIRE_FALSE(MeddlingAlive(0));
    REQUIRE_FALSE(MeddlingInDeath(0));

    uint32_t last = 0;
    for (const auto& entry : Gardner::Lookalikes)
    {
        REQUIRE(entry.Record > last);
        last = entry.Record;
        REQUIRE(LookalikeOf(entry.Record) == entry.Shown);
        // Only somebody who can't be shown as they are needs one, and it must do no harm itself.
        REQUIRE(MeddlingAlive(entry.Record));
        REQUIRE_FALSE(MeddlingAlive(entry.Shown));
        REQUIRE_FALSE(MeddlingInDeath(entry.Shown));
    }
    REQUIRE(LookalikeOf(kBandit) == 0);
}

TEST_CASE("Ordinary people and creatures of a partner's game appear, fall and lie there as before", "[gardner.copies]")
{
    for (bool standIn : {false, true})
    {
        REQUIRE(PlanCopy(kBandit, 0, standIn) == kAsUsual);
        REQUIRE(PlanCopy(kLeveled, kBandit, standIn) == kAsUsual);
    }
    // The party fights its dragons together. Each player takes the soul in their own game.
    REQUIRE(PlanCopy(kDragon, 0, false) == kAsUsual);
}

TEST_CASE("Nobody appears whose scripts change this save on sight", "[gardner.copies]")
{
    REQUIRE(PlanCopy(kMannequin, 0, false) == kNobody);
    REQUIRE(PlanCopy(kMannequin, 0, true) == kNobody);
    REQUIRE(PlanCopy(kLeveled, kMannequin, false) == kNobody);
}

TEST_CASE("The creatures of a partner's spell are shown with a harmless record", "[gardner.copies]")
{
    // The ash guardian, Karstaag, Durnehviir, a sphere of the Aetherial Staff and the gargoyle of a vampire lord
    for (const auto& [creature, look] : {std::pair{kAshGuardian, 0x401AAAFu}, {0x4024811u, 0x401CAD6u}, {0x200C71Au, 0x20030D8u}, {0x200CFB8u, 0x10EC89u},
                                         {0x2016907u, 0x200F4D6u}})
    {
        REQUIRE(PlanCopy(creature, 0, false) == CopyPlan{true, look, true});
        REQUIRE(PlanCopy(creature, 0, true) == CopyPlan{true, look, true});
    }
}

TEST_CASE("Somebody whose death would change this save goes away instead", "[gardner.copies]")
{
    // The Dark Brotherhood counts a beggar's death, no matter how it came about.
    REQUIRE(PlanCopy(kNarfi, 0, false) == kFades);
    REQUIRE(PlanCopy(kNarfi, 0, true) == kFades);
    REQUIRE(PlanCopy(kLeveled, kNarfi, false) == kFades);
}

TEST_CASE("A stand-in has the scripts of both records that it is made from", "[gardner.copies]")
{
    REQUIRE(PlanCopy(kNarfi, kBandit, true) == kFades);
    // Any other copy is made from the creature that the list has picked, and only from that.
    REQUIRE(PlanCopy(kNarfi, kBandit, false) == kAsUsual);
    // That one looks the same, so it does without the placed one's scripts.
    REQUIRE(PlanCopy(kGorgeBandit, kBandit, true) == CopyPlan{true, kBandit, false});
    REQUIRE(PlanCopy(kGorgeBandit, kBandit, false) == kAsUsual);
    REQUIRE(PlanCopy(kGorgeBandit, kNarfi, true) == CopyPlan{true, kNarfi, true});
    REQUIRE(PlanCopy(kAshGuardian, kMannequin, true) == CopyPlan{true, 0x401AAAF, true});
}

TEST_CASE("Somebody whose script switches off whoever is not where they belong lends nothing", "[gardner.copies]")
{
    for (uint32_t record : {0x403BD91u, 0x2002B58u, 0xFD826u, 0xFD8AAu})
        REQUIRE_FALSE(Gardner::LendsBody(record, kBandit));
    REQUIRE(Gardner::LendsBody(0xD314F, kBandit)); // a guard
    REQUIRE_FALSE(Gardner::LendsBody(kNarfi, kBandit));
    REQUIRE_FALSE(Gardner::LendsBody(kBandit, kBandit));
}

TEST_CASE("Creatures of other plugins stay visible, but don't die here", "[gardner.copies]")
{
    for (uint32_t record : {0x5000000u, 0x5000800u, 0xFE000801u})
    {
        REQUIRE(PlanCopy(record, 0, false) == kFades);
        REQUIRE(PlanCopy(kLeveled, record, false) == kFades);
        REQUIRE(PlanCopy(record, kBandit, true) == kFades);
    }
    REQUIRE(PlanCopy(0x4FFFFFF, 0, false) == kAsUsual);
}

TEST_CASE("Only people whom a quest makes for the player's side belong to a squad", "[gardner.copies]")
{
    uint32_t last = 0;
    for (const auto& entry : Gardner::Squads)
    {
        const uint32_t record = entry.Record;
        REQUIRE(record > last);
        last = record;
        REQUIRE(Gardner::FindSquad(record) == &entry);
        // They appear as they are for whoever has none of their own.
        REQUIRE(PlanCopy(record, 0, false) == kAsUsual);
    }
    for (uint32_t record : {0u, 0xBD05Cu, 0xA27CBu, 0x101998u, 0x6CD5Bu, 0x20117F1u, 0x1675Cu, kBandit, kDragon, kNarfi, 0xFF000801u}) // a messenger, Beem-Ja, a hired troll, other prisoners
        REQUIRE(!Gardner::FindSquad(record));
}
