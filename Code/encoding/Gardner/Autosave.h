#pragma once

#include <algorithm>

namespace Gardner
{
// When the game saves by itself. Skyrim keeps its last three autosaves and replaces the oldest one, so they must not come in
// quick succession, or all three would show the same minute.
struct Autosave
{
    static constexpr double kEvery = 600.; // seconds of play
    static constexpr double kSoon = 300.;  // after something that nobody wants to do twice
    static constexpr double kPeace = 3.;   // this long nothing may be going on
    static constexpr double kPatience = 120.; // for what other players and the game still have to settle

    double Since{}; // the last autosave, or the load
    double Peace{};
    double Waited{};
    bool Worth{};
    // Whoever has loaded the wrong save by accident needs time to notice before it takes the place of a better one.
    bool Fresh{true};

    void Loaded() noexcept { *this = {}; }

    [[nodiscard]] bool Ripe() const noexcept { return Since >= (Worth && !Fresh ? kSoon : kEvery); }

    // Called with every frame of play. True once, when it is time to save. aQuiet is what the player is doing, aSettled is
    // whether everything around them has been carried out.
    bool Due(double aDelta, bool aQuiet, bool aSettled) noexcept
    {
        // A loading screen or a hitch is no play.
        const double delta = aDelta > 0. ? std::min(aDelta, 0.25) : 0.;
        Since += delta;
        if (!Ripe() || !aQuiet)
        {
            Peace = 0.;
            return false;
        }
        Peace += delta;
        if (Peace < kPeace)
            return false;
        // Something can stay open for good. The player's own saves don't wait for it either.
        Waited += delta;
        if (!aSettled && Waited < kPatience)
            return false;
        *this = {};
        Fresh = false;
        return true;
    }
};
}
