#pragma once

#include <cstdint>
#include <string_view>

namespace Gardner
{
// A draugr in its alcove, a spider under a ceiling and a sphere in its port sleep in a piece of furniture until somebody sets
// them off. Whatever else takes them out of there counts as that too. Their script has them attack, this save becomes the one
// that needs them, and they walk about or fall down long before anybody has come near. So a copy sleeps on where it is for as
// long as the owner's one does. It takes no part in what the owner's one does until then, except for getting up.
struct Lair
{
    static constexpr uint32_t kUseFurniture = 0x13009;

    // The same bed is at the same place in every game.
    static constexpr bool SameSpot(float aDistance) noexcept { return aDistance <= 48.f; }
    // The part of an actor's state that says whether they sit, sleep or are about to. Zero is none of it.
    static constexpr uint32_t Rest(uint32_t aState) noexcept { return aState >> 14 & 15; }

    // Whether somebody who strikes hits a body there with their fist or weapon. Forward and Side are how far it is from them, seen
    // in the direction they look. It is about what an ordinary weapon reaches.
    static constexpr bool Struck(float aForward, float aSide, float aHeight) noexcept
    {
        const auto length = [](float aValue) { return aValue < 0.f ? -aValue : aValue; };
        return length(aHeight) <= 100.f && aForward * aForward + aSide * aSide <= 160.f * 160.f && aForward > 0.f && length(aSide) <= aForward;
    }

    bool Known{}, Sleeps{};
    uint64_t SeenAt{}, UpSince{};

    // A body that has just appeared stands for a moment before the engine has it in its furniture. That one look at it would
    // say that it is awake.
    void Look(bool aSleeps, uint64_t aNow) noexcept
    {
        if (!SeenAt)
            SeenAt = aNow;
        Sleeps = aSleeps;
        Known = aSleeps || aNow - SeenAt >= 2000;
    }

    // The way into the furniture is the same action as the way out of it, and a body that is about to lie down has a state for
    // that as well. The game lets only those out who sleep or have begun to wake, and every way in has "Enter" in its name.
    static constexpr bool GetsUp(uint32_t aAction, uint32_t aState, std::string_view aEvent) noexcept
    {
        constexpr uint32_t asleep = 7, waking = 8;
        return aAction == kUseFurniture && (Rest(aState) == asleep || Rest(aState) == waking) && !aEvent.empty() &&
               aEvent.find("Enter") == std::string_view::npos;
    }

    // An action of the owner's one that is nothing for a sleeping body
    bool Ignores(uint32_t aAction, uint32_t aState, std::string_view aEvent, uint64_t aNow) noexcept
    {
        if (!Sleeps)
            return false;
        const bool up = GetsUp(aAction, aState, aEvent);
        if (!up && (aAction == kUseFurniture || Rest(aState)))
            UpSince = 0;
        else if (!UpSince)
            UpSince = aNow;
        return !up;
    }

    void See(float aDistance, uint64_t aNow) noexcept
    {
        if (Sleeps && !UpSince && !SameSpot(aDistance))
            UpSince = aNow;
    }

    // True once if the owner's one is on its feet and the copy has never heard how it got up.
    bool LeftBehind(uint64_t aNow) noexcept
    {
        if (!Sleeps || !UpSince || aNow < UpSince + 700)
            return false;
        Sleeps = false;
        return true;
    }
};
}
