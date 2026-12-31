#pragma once

#include <algorithm>
#include <cstdint>
#include <string_view>

// Every game lets its people speak on its own, and the partners nearby hear them as well. These rules say when words from
// another game may be heard here. This player's own talks and scenes always come first.
namespace Gardner
{
enum class Words : uint8_t
{
    Passing, // a greeting, a remark or a shout in a fight
    Scene,   // a line that a scene has for somebody
    Talk     // an answer in a player's dialogue menu
};

[[nodiscard]] constexpr Words WordsOf(bool aMenu, bool aScene) noexcept
{
    return aMenu ? Words::Talk : aScene ? Words::Scene : Words::Passing;
}

struct LineId
{
    uint64_t File{};
    uint64_t Answer{}; // Longer answers have several files, which differ only in the number at the end.
};

[[nodiscard]] constexpr LineId IdentifyLine(std::string_view aFile) noexcept
{
    const auto mark = [](std::string_view aText)
    {
        uint64_t hash = 0xCBF29CE484222325;
        for (const char letter : aText)
            hash = (hash ^ static_cast<uint8_t>(letter)) * 0x100000001B3;
        return hash;
    };
    return {mark(aFile), mark(aFile.substr(0, aFile.rfind('_')))};
}

// What an NPC said last in this game
struct Speech
{
    static constexpr uint64_t kBreath = 250; // Nobody can say the same line again that fast.
    static constexpr uint64_t kPause = 4000;

    LineId Line{};
    Words Kind{};
    bool Relayed{}; // The words came from another game.
    uint64_t At{}, Until{};
    uint64_t RefusedAt{}, ReadAt{}; // when words from another game were last left out, and when a text of it was shown

    [[nodiscard]] constexpr bool Speaking(uint64_t aNow) const noexcept { return aNow >= At && aNow < Until; }

    // Skyrim starts every line twice within a few frames. If a scene or a talk has begun in between, only the second start
    // tells of it.
    [[nodiscard]] constexpr bool Repeats(const LineId& acLine, Words aKind, uint64_t aNow) const noexcept
    {
        return !Relayed && acLine.File == Line.File && aNow >= At && aNow - At < kBreath && aKind <= Kind;
    }

    // The game tells how many seconds the line takes, or nothing above zero if there is nothing to hear.
    constexpr void Begin(const LineId& acLine, Words aKind, bool aRelayed, float aSeconds, uint64_t aNow) noexcept
    {
        const bool again = Relayed == aRelayed && acLine.File == Line.File && aNow >= At && aNow - At < kBreath;
        At = again ? At : aNow;
        Until = again ? Until : aNow;
        if (aSeconds > 0.f)
            Until = std::max(Until, aNow + static_cast<uint64_t>(std::min(aSeconds, 20.f) * 1000.f));
        Line = acLine;
        Kind = again ? std::max(Kind, aKind) : aKind;
        Relayed = aRelayed;
    }
};

// What this game knows about an NPC whose words arrive from another one
struct Listener
{
    enum class Stage : uint8_t
    {
        None,
        Own,  // A scene of this save plays with the NPC. It has the line itself, or it is another one.
        Stuck // It is the same scene, but it waits for a step that only the other game can take, so it never gets to the line.
    };

    bool Copy;     // The other game runs the NPC and this one shows them.
    bool Apart;    // Two saves need the NPC. Each game has its own one, and a partner talks to theirs close by.
    bool Talking;  // They talk to this player.
    bool Busy;     // This player talks to somebody.
    bool Fighting;
    Stage Scene;
};

// What this player's own game plays must never be cut off, because the rest of a scene or a step of a quest can depend on
// the end of the line. Everything left over is only for atmosphere. Somebody whom this game has for itself has their own
// greetings. Of the partner's one they repeat a talk, and a scene as well while this save plays none with them. Otherwise the
// others in that scene, whom both games share, would talk to somebody who never answers.
[[nodiscard]] constexpr bool OwnGameFirst(Words aKind, const Listener& acHere, const Speech& acSpeech, uint64_t aNow) noexcept
{
    if (acHere.Talking || acHere.Scene == Listener::Stage::Own)
        return true;
    // The last words of a talk or a scene can go on after its end.
    const bool speaks = !acSpeech.Relayed && acSpeech.Speaking(aNow);
    // The partner's scene is already further, so what is left of the line before may be cut. A goodbye may not.
    if (acHere.Scene == Listener::Stage::Stuck)
        return speaks && acSpeech.Kind == Words::Talk;
    const bool repeats = acHere.Copy || (acHere.Apart && aKind != Words::Passing && !acHere.Fighting);
    return !repeats || (speaks && acSpeech.Kind != Words::Passing);
}

// Whether a line from another game is played here
[[nodiscard]] constexpr bool Hears(Words aKind, const LineId& acLine, const Listener& acHere, const Speech& acSpeech, uint64_t aNow) noexcept
{
    if (OwnGameFirst(aKind, acHere, acSpeech, aNow))
        return false;
    // Two games can have the same line for somebody. Starting it anew would only cut it off.
    if (acLine.File == acSpeech.Line.File && acSpeech.Speaking(aNow) && acSpeech.Speaking(aNow + Speech::kBreath))
        return false;
    if (aKind == Words::Talk)
        return !acHere.Busy;
    if (aKind == Words::Scene || acHere.Fighting)
        return true;
    if (acLine.Answer == acSpeech.Line.Answer && acLine.File != acSpeech.Line.File)
        return true;
    // Whoever has just greeted one player need not greet the next one at once.
    const bool spoke = acSpeech.Until > acSpeech.At && acSpeech.Kind == Words::Passing;
    return aNow < acSpeech.At || aNow >= acSpeech.Until + (spoke ? Speech::kPause : 0);
}

// Whether a line that has just begun stops again. It came without its scene at first, and here this save's own one goes on.
[[nodiscard]] constexpr bool TakesBack(const LineId& acLine, const Listener& acHere, const Speech& acSpeech, uint64_t aNow) noexcept
{
    return acHere.Scene == Listener::Stage::Own && acSpeech.Relayed && acLine.File == acSpeech.Line.File && acSpeech.Speaking(aNow) &&
           aNow - acSpeech.At < 1000;
}

// Whether the text of a line from another game is shown here. It follows its voice, and not everybody has one.
[[nodiscard]] constexpr bool Reads(Words aKind, const Listener& acHere, const Speech& acSpeech, uint64_t aNow) noexcept
{
    if (acHere.Busy || OwnGameFirst(aKind, acHere, acSpeech, aNow))
        return false;
    if (aKind != Words::Passing)
        return true;
    const auto recent = [&](uint64_t aThen) { return aThen && aNow >= aThen && aNow - aThen < 1000; };
    if (acSpeech.RefusedAt >= acSpeech.At && recent(acSpeech.RefusedAt))
        return false;
    // The second half of a remark can come while the first one is just ending.
    return (acSpeech.Relayed && recent(acSpeech.At)) || !acSpeech.Speaking(aNow + Speech::kBreath);
}

// Nobody knows yet whether the game shows a text before or after it starts the voice. If the text came first and its line is
// left out, the text has to go as well.
[[nodiscard]] constexpr bool TakesBackText(const Speech& acSpeech, uint64_t aNow) noexcept
{
    return acSpeech.ReadAt && aNow >= acSpeech.ReadAt && aNow - acSpeech.ReadAt < Speech::kBreath && !acSpeech.Speaking(aNow + Speech::kBreath);
}

// How long the text may stay. The game takes it away when the voice ends, but not if there was none or it was over already.
[[nodiscard]] constexpr uint64_t ReadingTime(size_t aLetters, uint64_t aVoice) noexcept
{
    return std::max<uint64_t>(std::clamp<uint64_t>(2000 + aLetters * 100, 3000, 20000), aVoice + 500);
}
}
