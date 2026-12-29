#include <catch2/catch.hpp>

#include <Gardner/Voice.h>

#include <initializer_list>
#include <limits>

using namespace Gardner;
using Stage = Listener::Stage;

namespace
{
constexpr auto kHello = IdentifyLine("Data\\Sound\\Voice\\Skyrim.esm\\MaleNord\\DialogueGe__00013EDD_1.fuz");
constexpr auto kHelloEnd = IdentifyLine("Data\\Sound\\Voice\\Skyrim.esm\\MaleNord\\DialogueGe__00013EDD_2.fuz");
constexpr auto kOther = IdentifyLine("Data\\Sound\\Voice\\Skyrim.esm\\MaleNord\\DialogueGe__00098741_1.fuz");
constexpr Listener kCopy{.Copy = true};
constexpr Words kAll[] = {Words::Passing, Words::Scene, Words::Talk};

constexpr Speech Said(const LineId& acLine, Words aKind, bool aRelayed, uint64_t aAt, float aSeconds)
{
    Speech speech;
    speech.Begin(acLine, aKind, aRelayed, aSeconds, aAt);
    return speech;
}
}

TEST_CASE("The game starts each line twice, and it is told once", "[gardner.voice]")
{
    Speech speech;
    REQUIRE_FALSE(speech.Repeats(kHello, Words::Passing, 1000));
    speech.Begin(kHello, Words::Passing, false, -1.f, 1000);
    REQUIRE(speech.Repeats(kHello, Words::Passing, 1000));
    REQUIRE(speech.Repeats(kHello, Words::Passing, 1021));
    REQUIRE_FALSE(speech.Repeats(kOther, Words::Passing, 1021));

    // The first start had nothing to play yet, the second one brings the length.
    REQUIRE_FALSE(speech.Speaking(1000));
    speech.Begin(kHello, Words::Passing, false, 2.f, 1021);
    REQUIRE(speech.Speaking(3020));
    REQUIRE_FALSE(speech.Speaking(3021));
    speech.Begin(kHello, Words::Passing, false, 0.f, 1022);
    REQUIRE(speech.Speaking(3020));

    // A line that is really said again counts, however often the game started it before.
    REQUIRE(speech.Repeats(kHello, Words::Passing, 1249));
    REQUIRE_FALSE(speech.Repeats(kHello, Words::Passing, 1250));
    // After a reconnect the clock can be behind.
    REQUIRE_FALSE(speech.Repeats(kHello, Words::Passing, 900));
}

TEST_CASE("The others hear of a talk or a scene that begins between both starts of the line", "[gardner.voice]")
{
    REQUIRE_FALSE(Said(kHello, Words::Passing, false, 1000, 2.f).Repeats(kHello, Words::Scene, 1010));
    REQUIRE(Said(kHello, Words::Scene, false, 1000, 2.f).Repeats(kHello, Words::Passing, 1010));
    auto speech = Said(kHello, Words::Passing, false, 1000, 2.f);
    REQUIRE_FALSE(speech.Repeats(kHello, Words::Talk, 1010));
    speech.Begin(kHello, Words::Talk, false, 2.f, 1010);
    REQUIRE(speech.Repeats(kHello, Words::Talk, 1020));
    REQUIRE(speech.Repeats(kHello, Words::Passing, 1020));
}

TEST_CASE("What a partner's game said is no reason to keep this one's own line back", "[gardner.voice]")
{
    REQUIRE_FALSE(Said(kHello, Words::Scene, true, 1000, 2.f).Repeats(kHello, Words::Scene, 1010));
}

TEST_CASE("Nobody interrupts a talk with this player", "[gardner.voice]")
{
    for (const auto kind : kAll)
    {
        REQUIRE(Hears(kind, kHello, kCopy, {}, 1000));
        REQUIRE(Reads(kind, kCopy, {}, 1000));
        const Listener talking{.Copy = true, .Talking = true, .Busy = true};
        REQUIRE_FALSE(Hears(kind, kHello, talking, {}, 1000));
        REQUIRE_FALSE(Reads(kind, talking, {}, 1000));
    }

    // Somebody else in the room can go on, but a partner's talk stays quiet, and no text covers the own one.
    const Listener busy{.Copy = true, .Busy = true};
    REQUIRE(Hears(Words::Passing, kHello, busy, {}, 1000));
    REQUIRE(Hears(Words::Scene, kHello, busy, {}, 1000));
    REQUIRE_FALSE(Hears(Words::Talk, kHello, busy, {}, 1000));
    for (const auto kind : kAll)
        REQUIRE_FALSE(Reads(kind, busy, {}, 1000));
}

TEST_CASE("Nobody interrupts a scene of this save", "[gardner.voice]")
{
    for (const auto kind : kAll)
        for (const bool fighting : {false, true})
        {
            const Listener staged{.Copy = true, .Fighting = fighting, .Scene = Stage::Own};
            REQUIRE_FALSE(Hears(kind, kHello, staged, {}, 1000));
            REQUIRE_FALSE(Reads(kind, staged, {}, 1000));
        }
}

TEST_CASE("A scene that waits for the partner's game is heard from there", "[gardner.voice]")
{
    // Also from somebody whom this game runs. The one it waits for is somebody else.
    for (const bool copy : {false, true})
    {
        const Listener stuck{.Copy = copy, .Scene = Stage::Stuck};
        REQUIRE(Hears(Words::Scene, kHello, stuck, {}, 1000));
        REQUIRE(Reads(Words::Scene, stuck, {}, 1000));
        REQUIRE(Hears(Words::Scene, kHello, stuck, Said(kOther, Words::Scene, false, 900, 3.f), 1000));
        REQUIRE_FALSE(Hears(Words::Scene, kHello, {.Copy = copy, .Talking = true, .Scene = Stage::Stuck}, {}, 1000));
        // It can wait for a goodbye, whose end can hold a step of a quest.
        const auto goodbye = Said(kOther, Words::Talk, false, 1000, 3.f);
        REQUIRE_FALSE(Hears(Words::Scene, kHello, stuck, goodbye, 3999));
        REQUIRE_FALSE(Reads(Words::Scene, stuck, goodbye, 3999));
        REQUIRE(Hears(Words::Scene, kHello, stuck, goodbye, 4000));
        REQUIRE(Hears(Words::Scene, kHello, stuck, Said(kOther, Words::Talk, true, 1000, 3.f), 2000));
    }
}

TEST_CASE("Somebody whom this game runs or keeps for itself says only what it lets them say", "[gardner.voice]")
{
    for (const auto kind : kAll)
    {
        REQUIRE_FALSE(Hears(kind, kHello, {}, {}, 1000));
        REQUIRE_FALSE(Hears(kind, kHello, {.Fighting = true}, {}, 1000));
        REQUIRE_FALSE(Reads(kind, {}, {}, 1000));
    }
}

TEST_CASE("While two saves need somebody, each game lets its own one repeat what the partner's one says", "[gardner.voice]")
{
    const Listener own{.Apart = true};
    // Greetings are different ones in every save, and this one has them as well.
    for (const auto kind : kAll)
    {
        REQUIRE(Hears(kind, kHello, own, {}, 1000) == (kind != Words::Passing));
        REQUIRE(Reads(kind, own, {}, 1000) == (kind != Words::Passing));
    }
    // This player's own business comes first.
    for (const auto& here : {Listener{.Apart = true, .Talking = true, .Busy = true}, Listener{.Apart = true, .Busy = true},
                             Listener{.Apart = true, .Fighting = true}, Listener{.Apart = true, .Scene = Stage::Own}})
    {
        REQUIRE_FALSE(Hears(Words::Talk, kHello, here, {}, 1000));
        REQUIRE_FALSE(Reads(Words::Talk, here, {}, 1000));
        // A scene of the partner goes on while this player talks to somebody else, only without its text.
        REQUIRE(Hears(Words::Scene, kHello, here, {}, 1000) == (here.Busy && !here.Talking));
        REQUIRE_FALSE(Reads(Words::Scene, here, {}, 1000));
    }
    for (const auto said : {Words::Scene, Words::Talk})
        for (const auto kind : {Words::Scene, Words::Talk})
        {
            REQUIRE_FALSE(Hears(kind, kHello, own, Said(kOther, said, false, 1000, 3.f), 3999));
            REQUIRE(Hears(kind, kHello, own, Said(kOther, said, false, 1000, 3.f), 4000));
        }
    REQUIRE(Hears(Words::Talk, kHello, own, Said(kOther, Words::Passing, false, 1000, 3.f), 2000));
}

TEST_CASE("The last words of a talk or a scene are heard to the end", "[gardner.voice]")
{
    for (const auto own : {Words::Scene, Words::Talk})
        for (const auto kind : kAll)
        {
            const auto speech = Said(kOther, own, false, 1000, 3.f);
            REQUIRE_FALSE(Hears(kind, kHello, kCopy, speech, 3999));
            REQUIRE_FALSE(Reads(kind, kCopy, speech, 3999));
            REQUIRE(Hears(kind, kHello, kCopy, speech, 4000));
            REQUIRE(Reads(kind, kCopy, speech, 4000));
            // The partner's own talk may go on with the next sentence at any time.
            REQUIRE(Hears(Words::Talk, kHello, kCopy, Said(kOther, own, true, 1000, 3.f), 2000));
        }
    // The menu closes between both starts of a goodbye.
    auto goodbye = Said(kOther, Words::Talk, false, 1000, 3.f);
    goodbye.Begin(kOther, Words::Passing, false, 3.f, 1010);
    REQUIRE_FALSE(Hears(Words::Talk, kHello, kCopy, goodbye, 3999));
    // A length that makes no sense can't silence anybody for good.
    for (const float odd : {std::numeric_limits<float>::infinity(), 1e30f, 21.f})
        REQUIRE(Hears(Words::Talk, kHello, kCopy, Said(kOther, Words::Talk, false, 1000, odd), 21000));
    for (const float odd : {std::numeric_limits<float>::quiet_NaN(), -1.f, 0.f})
        REQUIRE(Hears(Words::Talk, kHello, kCopy, Said(kOther, Words::Talk, false, 1000, odd), 1000));
}

TEST_CASE("A line that is being said does not start anew", "[gardner.voice]")
{
    for (const auto kind : kAll)
        for (const bool relayed : {false, true})
        {
            const auto speech = Said(kHello, Words::Passing, relayed, 1000, 6.f);
            REQUIRE_FALSE(Hears(kind, kHello, kCopy, speech, 1020));
            REQUIRE_FALSE(Hears(kind, kHello, {.Copy = true, .Fighting = true}, speech, 6700));
        }
    REQUIRE(Hears(Words::Scene, kHello, kCopy, Said(kHello, Words::Scene, true, 1000, 6.f), 6800));
}

TEST_CASE("Nobody greets over another line or twice in a row", "[gardner.voice]")
{
    for (const auto kind : {Words::Scene, Words::Talk})
    {
        const auto speech = Said(kOther, kind, true, 1000, 3.f);
        REQUIRE_FALSE(Hears(Words::Passing, kHello, kCopy, speech, 3999));
        REQUIRE(Hears(Words::Passing, kHello, kCopy, speech, 4000));
    }
    for (const bool relayed : {false, true})
    {
        const auto speech = Said(kOther, Words::Passing, relayed, 1000, 3.f);
        REQUIRE_FALSE(Hears(Words::Passing, kHello, kCopy, speech, 3000));
        REQUIRE_FALSE(Hears(Words::Passing, kHello, kCopy, speech, 7999));
        REQUIRE(Hears(Words::Passing, kHello, kCopy, speech, 8000));
        // Shouts and screams of a fight come as they are.
        REQUIRE(Hears(Words::Passing, kHello, {.Copy = true, .Fighting = true}, speech, 1100));
        REQUIRE(Hears(Words::Scene, kHello, kCopy, speech, 1100));
        REQUIRE(Hears(Words::Talk, kHello, kCopy, speech, 1100));
    }
    // Nothing was to hear of it.
    for (const float nothing : {0.f, -1.f})
    {
        auto speech = Said(kOther, Words::Passing, false, 1000, nothing);
        REQUIRE(Hears(Words::Passing, kHello, kCopy, speech, 1100));
        speech.Begin(kOther, Words::Passing, false, nothing, 1020);
        REQUIRE(Hears(Words::Passing, kHello, kCopy, speech, 1100));
    }
    // The clock went back with a new connection.
    REQUIRE(Hears(Words::Passing, kHello, kCopy, Said(kOther, Words::Passing, false, 90000, 3.f), 1100));
}

TEST_CASE("The second half of a remark belongs to the first", "[gardner.voice]")
{
    static_assert(kHello.File != kHelloEnd.File && kHello.Answer == kHelloEnd.Answer && kHello.Answer != kOther.Answer);
    REQUIRE(Hears(Words::Passing, kHelloEnd, kCopy, Said(kHello, Words::Passing, true, 1000, 3.f), 3950));
    REQUIRE(Hears(Words::Passing, kHelloEnd, kCopy, Said(kHello, Words::Passing, true, 1000, 3.f), 4050));
    REQUIRE(IdentifyLine("mod.wav").File == IdentifyLine("mod.wav").Answer);
}

TEST_CASE("A text comes and goes with its voice", "[gardner.voice]")
{
    auto speech = Said(kHello, Words::Passing, true, 1000, 3.f);
    REQUIRE(Reads(Words::Passing, kCopy, speech, 1000));
    REQUIRE(Reads(Words::Passing, kCopy, speech, 1050));
    REQUIRE_FALSE(Reads(Words::Passing, kCopy, speech, 2500)); // The voice to this one was left out.
    speech.RefusedAt = 1200;
    REQUIRE_FALSE(Reads(Words::Passing, kCopy, speech, 1210));
    speech.Begin(kOther, Words::Passing, true, 2.f, 1300);
    REQUIRE(Reads(Words::Passing, kCopy, speech, 1310));
    // Somebody without a voice can still be read.
    REQUIRE(Reads(Words::Passing, kCopy, {}, 500));
}

TEST_CASE("It makes no difference whether the text or its voice comes first", "[gardner.voice]")
{
    // The second half of a remark follows while the first one is just ending.
    auto speech = Said(kHello, Words::Passing, true, 1000, 3.f);
    REQUIRE_FALSE(Reads(Words::Passing, kCopy, speech, 3749));
    REQUIRE(Reads(Words::Passing, kCopy, speech, 3750));
    // Another greeting is left out, and its text was already there.
    speech.ReadAt = 5000;
    REQUIRE(TakesBackText(speech, 5000));
    REQUIRE(TakesBackText(speech, 5249));
    REQUIRE_FALSE(TakesBackText(speech, 5250));
    REQUIRE_FALSE(TakesBackText(speech, 4999));
    // The text belongs to what is being said.
    speech.ReadAt = 1010;
    REQUIRE_FALSE(TakesBackText(speech, 1100));
    REQUIRE_FALSE(TakesBackText({}, 100));
}

TEST_CASE("No text stays on the screen", "[gardner.voice]")
{
    static_assert(ReadingTime(0, 0) == 3000);
    static_assert(ReadingTime(80, 0) == 10000);
    static_assert(ReadingTime(4096, 0) == 20000);
    static_assert(ReadingTime(5, 6000) == 6500); // Slow voices have few words.
    static_assert(ReadingTime(4096, 20000) == 20500);
}
