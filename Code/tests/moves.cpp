#include <catch2/catch.hpp>
#include <Gardner/Moves.h>
#include <Gardner/Routine.h>
#include <list>
#include <string>

namespace
{
constexpr uint32_t kSheath = 0x46BAF, kSwing = 0x13005, kTurn = 0x959FC;
constexpr uint32_t kDraw = 0x132AF, kFurniture = 0x13009, kFall = 0xD1FDC, kGetUp = 0xD1FDD, kStart = 0x959F8, kStop = 0x959F9;

struct Move
{
    uint64_t Tick{};
    uint32_t ActionId{};
    std::string EventName{};
};
using Moves = std::list<Move>;

std::vector<uint32_t> Kinds(const Moves& acMoves)
{
    std::vector<uint32_t> kinds;
    for (const auto& move : acMoves)
        kinds.push_back(move.ActionId);
    return kinds;
}

uint64_t Try(uint32_t aAction, uint32_t aState = 0, const char* apEvent = "")
{
    return Gardner::MoveOf({aAction, 0, 0, 0, aState, 0}, apEvent);
}
}

TEST_CASE("Two attempts are the same only if action, state and event agree", "[gardner.moves]")
{
    REQUIRE(Try(kSheath, 7, "weapUnequip") == Try(kSheath, 7, "weapUnequip"));
    REQUIRE(Try(kSheath, 7, "weapUnequip") != Try(kSwing, 7, "weapUnequip"));
    REQUIRE(Try(kSheath, 7, "weapUnequip") != Try(kSheath, 0, "weapUnequip"));
    REQUIRE(Try(kSheath, 7, "weapUnequip") != Try(kSheath, 7, "weapEquip"));
    REQUIRE(Gardner::MoveOf({1, 2}, "") != Gardner::MoveOf({2, 1}, ""));
}

TEST_CASE("The others hear once of a move that the engine keeps refusing", "[gardner.moves]")
{
    // At 30, 60 and 144 frames a second, for three minutes
    for (const uint64_t frame : {33u, 16u, 7u})
    {
        Gardner::Attempts attempts;
        uint32_t told{};
        for (uint64_t now = 1000; now < 181000; now += frame)
            told += attempts.IsNews(Try(kSheath, 7 << 14), false, now);
        REQUIRE(told == 1);
        REQUIRE(attempts.Repeats > 5000);
    }
}

TEST_CASE("Refused moves that take turns are told once each", "[gardner.moves]")
{
    Gardner::Attempts attempts;
    uint32_t told{};
    for (uint64_t now = 1000; now < 11000; now += 16)
        for (const uint32_t action : {kSheath, kSwing, kTurn})
            told += attempts.IsNews(Try(action), false, now);
    REQUIRE(told == 3);
}

TEST_CASE("Whatever is new goes out", "[gardner.moves]")
{
    Gardner::Attempts attempts;
    REQUIRE(attempts.IsNews(Try(kSheath), false, 1000));
    REQUIRE_FALSE(attempts.IsNews(Try(kSheath), false, 1016));

    // It works at last.
    REQUIRE(attempts.IsNews(Try(kSheath), true, 1032));
    // The actor's state has changed.
    REQUIRE(attempts.IsNews(Try(kSheath, 1), false, 1048));
    // A second later it is another attempt.
    REQUIRE(attempts.IsNews(Try(kSheath), false, 2100));
    // The clock was set.
    REQUIRE(attempts.IsNews(Try(kSheath), false, 50));
}

TEST_CASE("Somebody who tries to walk in a pose is seen to do so, whatever the others hear", "[gardner.moves]")
{
    // She turns before the forge in every frame, and now and then the engine tries something else. It may or may not work.
    for (const bool turns : {false, true})
        for (const bool idles : {false, true})
        {
            Gardner::Attempts attempts;
            Gardner::Rise rise{0, 0, false};
            uint64_t up{};
            for (uint64_t frame = 0; frame < 600 && !up; ++frame)
            {
                const uint64_t now = 1000 + frame * 16;
                const bool idle = frame % 19 == 18;
                attempts.Tried = idle ? 0x13002 : kTurn;
                (void)attempts.IsNews(Try(attempts.Tried, 3 << 14), idle ? idles : turns, now);
                if (frame % 6 == 0 && rise.Observe(now, true, attempts.Tried))
                    up = now;
            }
            REQUIRE(up >= 1900);
            REQUIRE(up < 2300);
        }
}

TEST_CASE("Moves that were made go out unless one comes in every frame", "[gardner.moves]")
{
    Gardner::Attempts attempts;
    REQUIRE(attempts.IsNews(Try(kSwing), true, 1000));
    REQUIRE_FALSE(attempts.IsNews(Try(kSwing), true, 1033));
    REQUIRE_FALSE(attempts.IsNews(Try(kSwing), true, 1066));
    // Another one in between, or a short while
    REQUIRE(attempts.IsNews(Try(kTurn), true, 1082));
    REQUIRE(attempts.IsNews(Try(kSwing), true, 1099));
    REQUIRE(attempts.IsNews(Try(kSwing), true, 1400));
    // Before a session there is no time.
    Gardner::Attempts offline;
    REQUIRE(offline.IsNews(Try(kSwing), true, 0));
    REQUIRE(offline.IsNews(Try(kSwing), true, 0));
}

TEST_CASE("Thousands of waiting moves shrink to the last one of each kind", "[gardner.moves]")
{
    Moves moves{{1, kFurniture, "IdleSleepLayExitStart"}, {2, kDraw, "WeapEquip"}};
    for (uint64_t tick = 3; tick < 5500; ++tick)
        moves.push_back({tick, kSheath, "weapUnequip"});
    REQUIRE(Gardner::Shorten(moves, 0, 0) == 5496);
    // It still gets up before it puts the weapon away.
    REQUIRE(Kinds(moves) == std::vector<uint32_t>{kFurniture, kDraw, kSheath});
    REQUIRE(moves.back().Tick == 5499);
    REQUIRE(Gardner::Shorten(moves, 0, 0) == 0);
}

TEST_CASE("A copy ends up as the owner's one", "[gardner.moves]")
{
    // Down and up again, into a seat and out of it, a weapon out, away and out, walking and standing
    Moves moves{{1, kFurniture, "IdleSleepLayEnterInstant"}, {2, kDraw, "WeapEquip"}, {3, kFall, ""}, {4, kStart, "moveStart"}, {5, kGetUp, "GetUpBegin"},
                {6, kSheath, "weapUnequip"}, {7, kFurniture, "IdleSleepLayExitStart"}, {8, kStop, "moveStop"}, {9, kDraw, "WeapEquip"}, {10, kStart, "moveStart"}};
    REQUIRE(Gardner::Shorten(moves, 0, 0) == 3);
    REQUIRE(Kinds(moves) == std::vector<uint32_t>{kFall, kGetUp, kSheath, kFurniture, kStop, kDraw, kStart});
    REQUIRE(moves.size() < Gardner::kMostWaiting);
    for (const auto& move : moves)
        if (move.ActionId == kFurniture)
            REQUIRE(move.EventName == "IdleSleepLayExitStart");
}

TEST_CASE("Somebody who has stopped their work does not go on with it in a copy", "[gardner.moves]")
{
    constexpr uint32_t kIdle = 0x13002;
    for (const char* end : {"IdleForceDefaultState", "IdleStop", "IdleStopInstant", "idleExit", "returnToDefault", "IdleWoodChopStop", "stopCrouching"})
    {
        // They are at work already, or have only just begun with it.
        for (const bool begun : {false, true})
        {
            Moves moves{{2, kTurn, "turnLeft"}, {3, kIdle, end}, {4, kStart, "moveStart"}, {5, kIdle, "IdleNervous"}, {6, kIdle, "IdleSalute"}, {7, kIdle, "IdleTaunt"}};
            if (begun)
                moves.push_front({1, kIdle, "IdleSweeping"});
            REQUIRE(Gardner::Shorten(moves, 0, 0) == 2u + begun);
            std::vector<std::string> events;
            for (const auto& move : moves)
                events.push_back(move.EventName);
            REQUIRE(events == std::vector<std::string>{"turnLeft", end, "moveStart", "IdleTaunt"});
        }
        // And at the very end nothing else is left.
        Moves over{{1, kIdle, "IdleSweeping"}, {2, kIdle, end}, {3, kIdle, "IdleSweeping"}, {4, kIdle, end}};
        REQUIRE(Gardner::Shorten(over, 0, 0) == 3);
        REQUIRE(over.back().Tick == 4);
    }
    // Another action with such a name is what it was.
    Moves other{{1, kFurniture, "IdleSleepLayExitStart"}, {2, kFurniture, "IdleSleepLayEnterInstant"}};
    REQUIRE(Gardner::Shorten(other, 0, 0) == 1);
}

TEST_CASE("Late blows are over, the rest of a late moment is not", "[gardner.moves]")
{
    Moves moves{{100, kSwing, "attackStart"}, {200, kSwing, "WeapEquip"}, {300, kGetUp, "GetUpBegin"}, {5000, kSwing, "attackStart"}};
    Moves all = moves;
    REQUIRE(Gardner::Shorten(moves, 0, 4000) == 1);
    // The attack button got the weapon out as well, and the newest blow comes in time.
    REQUIRE(moves.front().EventName == "WeapEquip");
    REQUIRE(moves.back().Tick == 5000);
    REQUIRE(Gardner::Shorten(all, 0, 6000) == 2);
    REQUIRE(Kinds(all) == std::vector<uint32_t>{kSwing, kGetUp});
}

TEST_CASE("The moves that rebuild a pose stay", "[gardner.moves]")
{
    Moves moves{{0, 0, "IdleChairEnterInstant"}, {0, 0, "IdleChairEatStart"}, {5, kTurn, ""}, {6, kTurn, ""}};
    REQUIRE(Gardner::Shorten(moves, 2, 100) == 1);
    REQUIRE(moves.size() == 3);
    REQUIRE(Gardner::Shorten(moves, 3, 100) == 0);
    REQUIRE(Gardner::Shorten(moves, 9, 100) == 0);

    // A single late blow leaves nothing.
    Moves blow{{5, kSwing, "attackStart"}};
    REQUIRE(Gardner::Shorten(blow, 0, 100) == 1);
    REQUIRE(blow.empty());
    REQUIRE(Gardner::Shorten(blow, 0, 100) == 0);
}
