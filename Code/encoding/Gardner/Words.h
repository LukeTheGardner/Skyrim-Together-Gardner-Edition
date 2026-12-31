#pragma once

#include <Gardner/Story.h>
#include <cstdint>
#include <string_view>

// Some talks move only the quest of whoever has them. The friend beside them hears it at once, or they would stay behind without a word.
namespace Gardner::OwnTalk
{
struct Talk
{
    uint32_t Quest;
    uint16_t Stage;
    uint16_t First; // position and number of the checks that say who can speak the line
    uint16_t Count;
    bool Only;   // Nothing but these very words takes the step, and nothing else can be answered there.
    bool Begin;  // It comes with the beginning of the line and not with its end.
};

constexpr size_t kMost = 80; // More than that nobody reads on the edge of the screen.
constexpr uint64_t kSoon = 500;    // as long as it takes to notice a step, in milliseconds
constexpr uint64_t kRecent = 40000; // A line can be this long.

// Whether the last words that the player has chosen led to the step. Right after the end of a line they may have chosen the next ones.
[[nodiscard]] constexpr bool LedThere(const Talk& acTalk, uint64_t aAge) noexcept
{
    return acTalk.Only && aAge < kRecent && (acTalk.Begin || aAge > kSoon);
}

// Some answers are only a gesture, like walking away.
[[nodiscard]] constexpr bool IsSpeech(std::string_view aText) noexcept
{
    return !aText.empty() && aText.size() <= kMost && aText.front() != '(' && aText.front() != '.' && aText.front() != '[' && aText.front() != '*';
}

// Only whoever stands right where the friend stood can follow with the same talk. Everybody else is told by other means what they lack.
[[nodiscard]] constexpr bool CanFollow(bool aRuns, bool aDone, uint16_t aOwn, uint16_t aBefore) noexcept
{
    return aRuns && !aDone && aOwn == aBefore;
}
}
