#include <Gardner/GeneratedStory.h>
#include <Gardner/GeneratedWords.h>
#include <catch2/catch.hpp>
#include <algorithm>
#include <iterator>
#include <string>

using namespace Gardner::OwnTalk;

TEST_CASE("Only words that are sure to have led to the step are passed on", "[gardner.words]")
{
    constexpr Talk begins{1, 10, 0, 1, true, true}, ends{1, 10, 0, 1, true, false};
    REQUIRE((LedThere(begins, 0) && LedThere(begins, kSoon) && LedThere(begins, kRecent - 1) && !LedThere(begins, kRecent)));
    // The next words may be chosen as soon as the line has ended.
    REQUIRE((!LedThere(ends, 0) && !LedThere(ends, kSoon) && LedThere(ends, kSoon + 1)));
    REQUIRE_FALSE(LedThere({1, 10, 0, 1, false, true}, 100));
    REQUIRE((IsSpeech("I'd like to rent the attic room.") && IsSpeech(std::string(kMost, 'x'))));
    REQUIRE_FALSE((IsSpeech("") || IsSpeech("(Remain silent)") || IsSpeech("...") || IsSpeech(std::string(kMost + 1, 'x'))));
}

TEST_CASE("Whoever stands where the friend stood can follow", "[gardner.words]")
{
    REQUIRE(CanFollow(true, false, 5, 5));
    REQUIRE_FALSE((CanFollow(false, false, 5, 5) || CanFollow(true, true, 5, 5) || CanFollow(true, false, 5, 7) || CanFollow(true, false, 9, 5)));
}

TEST_CASE("The list holds what no talk brings to a friend", "[gardner.words]")
{
    const auto row = [](uint32_t aQuest, uint16_t aStage) { return std::ranges::find_if(Tables::Talks, [&](const Talk& acTalk) { return acTalk.Quest == aQuest && acTalk.Stage == aStage; }); };
    const auto attic = row(0x32926, 10);
    REQUIRE((attic != std::end(Tables::Talks) && attic->Only && attic->Begin && attic->Count == 1));
    REQUIRE(Tables::Checks[attic->First].About == 78968);
    REQUIRE(row(0x32926, 35) == std::end(Tables::Talks)); // That one counts for both.
    // Kematu's word on Saadia, and what Arngeir thinks of a dead friend, are up to every player.
    REQUIRE((row(0x1CF25, 201) == std::end(Tables::Talks) && row(0x3FA16, 150) == std::end(Tables::Talks)));
    for (const Talk& talk : Tables::Talks)
    {
        REQUIRE((talk.Count && size_t{talk.First} + talk.Count <= std::size(Tables::Checks) && !Tables::Checks[talk.First + talk.Count - 1].Or));
        REQUIRE(std::ranges::none_of(Gardner::Story::Tables::Steps, [&](const auto& acStep) { return acStep.Quest == talk.Quest && acStep.Stage == talk.Stage; }));
    }
}
