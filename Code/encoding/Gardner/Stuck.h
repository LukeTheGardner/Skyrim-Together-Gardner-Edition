#pragma once

#include <Gardner/Story.h>
#include <cstdint>

// The journal shows a goal, and the person whom it leads to does nothing. These rules say why, from what the client has read in this
// player's own game. Mostly another quest needs the same person first, and nothing may be done about that.
namespace Gardner::Stuck
{
// A goal and one of the roles that its marker leads to
struct Lead
{
    uint32_t Quest;
    uint16_t Goal;
    uint16_t Role;
    uint16_t First; // position and number of the marker's own checks
    uint16_t Count;
    bool Loose; // the marker asks for more than the client can read
    bool Body;  // It is no news if they are dead.
};

// A talk that hides all others of the same person for as long as the checks hold
struct Talk
{
    uint32_t Quest;
    uint16_t First;
    uint16_t Count;
    bool Refusal; // They only turn the player away.
    bool Own;     // It asks how far its own quest is, and that quest has goals. So it speaks for nobody else.
};

// A quest whose goal stays open although nothing can end it any more. Its last step belongs to another quest, and this save has gone past that.
struct Ended
{
    uint32_t Quest;
    uint16_t First;
    uint16_t Count;
    uint16_t Stage;  // the step that should have ended it
    uint32_t Passed; // As long as this one runs, nobody touches anything.
};

// A quest that this step should have started and that never begins without the person
struct Barred
{
    uint32_t Before;
    uint16_t Stage;
    uint32_t Quest;
    uint32_t Person;
};

// What somebody in a scene waits for the player to do
enum class Wish : uint8_t
{
    Nothing,
    Closer,
    ShutDoor,
    OpenDoor
};

// One look at one person
struct Sight
{
    uint32_t Quest{};  // whose goal leads to them
    bool Loading{};
    bool Dead{};
    bool Off{};        // switched off in this save
    bool Here{};       // in the same place as the player, with a body
    bool Held{};       // They wait until this save's quest is ready, see StoryService::HoldBack.
    bool Double{};     // A partner's one stands here for them.
    bool Busy{};       // a talk, a scene, a fight, or on their knees. That passes.
    Wish Waits{};      // Their scene goes on as soon as the player does this.
    bool Copy{};       // A partner's game runs them.
    bool Angry{};      // has lived in peace with the player and is an enemy now
    bool Enemy{};      // an enemy beside the player, and nobody knows for how long
    bool Over{};       // Nothing can end the quest any more.
    bool Body{};       // It is no news if they are dead.
    bool Refusal{};    // That talk only turns the player away.
    uint32_t Talk{};   // the quest whose talk comes before all others
    uint32_t Plan{};   // The quest that tells them where to be. That keeps nobody from talking.
};

enum class Cause : uint8_t
{
    Unknown, // still loading
    Held,
    Double,
    Talk,    // Another quest has the first word.
    Copy,
    Angry,
    Dead,
    Idle,    // nothing in the way
    Busy,
    Off,
    Away,
    Over,
    Waits // for the player, in a scene
};

// What the mod itself does comes first, because the game's own answers mean little for somebody whom it holds.
[[nodiscard]] constexpr Cause Judge(const Sight& acSight) noexcept
{
    if (acSight.Loading)
        return Cause::Unknown;
    if (acSight.Over)
        return Cause::Over;
    if (acSight.Dead)
        return acSight.Double && !acSight.Here ? Cause::Double : Cause::Dead;
    if (acSight.Held)
        return Cause::Held;
    if (!acSight.Here)
        return acSight.Double ? Cause::Double : acSight.Off ? Cause::Off : Cause::Away;
    if (acSight.Angry || acSight.Enemy)
        return Cause::Angry;
    if (acSight.Busy)
        return acSight.Waits != Wish::Nothing ? Cause::Waits : Cause::Busy;
    // The talks of this save are its own, no matter whose game runs the person.
    if (acSight.Talk && acSight.Talk != acSight.Quest)
        return Cause::Talk;
    // A talk is all it takes to get the own one, see NeedOf.
    if (acSight.Copy)
        return Cause::Copy;
    return Cause::Idle;
}

// Whether this check says that a talk belongs to that quest, although another one owns the lines. A whole line of quests often has one that
// does the talking for the others. "Not yet" and "not any more" say nothing.
[[nodiscard]] constexpr bool Belongs(const Story::Check& acCheck, uint32_t aQuest) noexcept
{
    using enum Story::Fact;
    if (acCheck.About != aQuest)
        return false;
    if (acCheck.Asks == Stage)
        return acCheck.Is != Story::Relation::Not && !(acCheck.Is == Story::Relation::Equal && !acCheck.Value);
    return (acCheck.Asks == Done || acCheck.Asks == Running || acCheck.Asks == Completed) && (acCheck.Is == Story::Relation::Equal) == (acCheck.Value != 0);
}

// Two goals can lead to the same person. The one that has to wait says more, then the one that the player follows.
[[nodiscard]] constexpr bool SaysMore(Cause aNew, bool aNewFollowed, Cause aOld, bool aOldFollowed) noexcept
{
    if ((aNew == Cause::Talk) != (aOld == Cause::Talk))
        return aNew == Cause::Talk;
    if (aNewFollowed != aOldFollowed)
        return aNewFollowed;
    return aOld == Cause::Over && aNew != Cause::Over;
}

// Whose talk hides all others of somebody
struct Word
{
    uint32_t Quest{};
    bool Refusal{};
};

// Whether the mod may ask somebody to look at their plans once more. That is all it ever does, and only if the player wants it. Nobody's
// quest is moved on, no scene begins and nobody is put anywhere. A door that another quest should have opened is in Gate.h.
[[nodiscard]] constexpr bool MayNudge(Cause aCause, bool aRefusal) noexcept
{
    return aCause == Cause::Idle || (aCause == Cause::Talk && !aRefusal);
}

// Whether it is worth a word if the player does not stand beside them. Most people whom a goal leads to are simply somewhere else.
[[nodiscard]] constexpr bool Matters(Cause aCause, bool aFollowed) noexcept
{
    return aCause > Cause::Unknown && (aCause < Cause::Dead || (aCause != Cause::Idle && aCause != Cause::Busy && aFollowed));
}
}
