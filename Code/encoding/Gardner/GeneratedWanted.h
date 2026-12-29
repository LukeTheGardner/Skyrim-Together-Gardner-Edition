#pragma once

// Numbers from the game's own data. Tools/wanted_deaths.py in the lab writes this file, checks it and has the reason for each person.
#include <Gardner/EarlyDeath.h>

namespace Gardner::Deaths
{
inline constexpr WantedDeath Wanted[] = {
    {0x19824, 0x1EA67, 10},
    {0x1982E, 0x1EA60, 10},
    {0x1990A, 0x1EA57, 6},
    {0x19DE4, 0x1EA50, 20},
    {0x19E24, 0x1EA5B, 10},
    {0x1A680, 0x1EA64, 10},
    {0x1A6B6, 0x1EA5F, 10},
    {0x1AA64, 0x1EA61, 10},
    {0x20045, 0x1EA65, 10},
    {0x20047, 0x1EA66, 10},
    {0x2004A, 0x1EA5E, 10},
    {0x205C3, 0x1EA62, 10},
    {0x38C6F, 0x1EA57, 10},
    {0x44051, 0x1EA55, 10},
    {0x4FA39, 0x1EA59, 20},
    {0xA17A4, 0x1EA68, 10},
    {0xC8225, 0x1EA63, 10},
    {0xD2AFF, 0x1EA52, 20},
};

inline constexpr uint32_t Choices[] = {
    0x198F3, 0x19916, 0x19917, 0x19931, 0x19DCA, 0x1B12A, 0x1BB8F, 0x1BDE8, 0x1E64A, 0x240CE, 0x24280, 0x2ABBD,
    0x2D4F2, 0x3C57D, 0x41856, 0x4BCC5, 0x4D6D1, 0x4FA2F, 0x52535, 0x550F1, 0x622E7, 0x6C1B8, 0x9BCB0, 0xD7505,
    0x2003474, 0x2003475, 0x2003476, 0x2003477, 0x2003478, 0x2015C14, 0x2015C15, 0x2015C16, 0x4018109, 0x401959B, 0x401A512, 0x401A516,
    0x401A519, 0x401A51B, 0x401A51D,
};

// What shows that this player has decided about one of them
inline constexpr Story::Check Decisions[] = {
    {0x40A5E, 200, 1, Story::Fact::Done, Story::Relation::Equal, false}, {0x40A5E, 210, 0, Story::Fact::Done, Story::Relation::Equal, false},
    {0x40A5E, 55, 1, Story::Fact::Done, Story::Relation::Equal, false}, {0x40A5E, 60, 0, Story::Fact::Done, Story::Relation::Equal, false},
    {0xC4EB3, 0, 1, Story::Fact::Among, Story::Relation::Equal, false}, {0x1EA56, 40, 1, Story::Fact::Done, Story::Relation::Equal, false}, {0x1EA56, 60, 0, Story::Fact::Done, Story::Relation::Equal, false},
    {0x240B8, 75, 1, Story::Fact::Done, Story::Relation::Equal, false},
    {0x955CF, 45, 1, Story::Fact::Done, Story::Relation::Equal, false}, {0x955CF, 80, 0, Story::Fact::Done, Story::Relation::Equal, false},
    {0x58B3D, 0, 1, Story::Fact::Foe, Story::Relation::Equal, false}, {0x1CF25, 199, 0, Story::Fact::Done, Story::Relation::Equal, false},
    {0xC4EB3, 0, 1, Story::Fact::Among, Story::Relation::Equal, false},
    {0x622E8, 20, 1, Story::Fact::Done, Story::Relation::Equal, false}, {0x622E8, 7, 1, Story::Fact::Done, Story::Relation::Equal, false}, {0x622E8, 25, 0, Story::Fact::Done, Story::Relation::Equal, false}, {0x622E8, 30, 0, Story::Fact::Done, Story::Relation::Equal, false},
    {0x2019938, 10, 1, Story::Fact::Done, Story::Relation::Equal, false}, {0x2019938, 100, 0, Story::Fact::Done, Story::Relation::Equal, false},
    {0x401810B, 480, 1, Story::Fact::Done, Story::Relation::Equal, false}, {0x401810B, 490, 0, Story::Fact::Done, Story::Relation::Equal, false},
    {0x401A50B, 40, 1, Story::Fact::Done, Story::Relation::Equal, false}, {0x401A50B, 100, 0, Story::Fact::Done, Story::Relation::Equal, false},
    {0x401A50C, 35, 1, Story::Fact::Done, Story::Relation::Equal, false}, {0x401A50C, 37, 0, Story::Fact::Done, Story::Relation::Equal, false},
};

inline constexpr DecidedDeath Decided[] = {
    {0x19916, 0, 2},
    {0x19917, 2, 2},
    {0x1E64A, 4, 3},
    {0x240CE, 7, 1},
    {0x2ABBD, 8, 2},
    {0x41856, 10, 2},
    {0x4BCC5, 12, 1},
    {0x622E7, 13, 4},
    {0x2003474, 17, 2},
    {0x2003475, 17, 2},
    {0x2003476, 17, 2},
    {0x2003477, 17, 2},
    {0x2003478, 17, 2},
    {0x2015C14, 17, 2},
    {0x2015C15, 17, 2},
    {0x2015C16, 17, 2},
    {0x4018109, 19, 2},
    {0x401A512, 21, 2},
    {0x401A512, 23, 2},
    {0x401A516, 23, 2},
    {0x401A519, 23, 2},
    {0x401A51B, 23, 2},
    {0x401A51D, 23, 2},
};
}
