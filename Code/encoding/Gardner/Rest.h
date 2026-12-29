#pragma once

#include <cmath>
#include <cstdint>

namespace Gardner
{
// Where a body comes to rest. Every game lets it fall by itself, so a blow, a shout or a slope can take it somewhere else in each of
// them. Only the owner's place is told, once, for whoever gets there later. While it still moves, nobody waits for it.
struct BodyWatch
{
    static constexpr uint64_t kFall = 500;       // ms, at the beginning it hangs in the air without moving much
    static constexpr uint64_t kStill = 1'000;    // so long it must not move
    static constexpr uint64_t kPatience = 15'000; // a body that floats or slides on and on
    static constexpr float kSteady = 4.f;

    uint64_t Since{}; // 0 while nobody is falling
    uint64_t StillAt{};
    float X{}, Y{}, Z{};

    void Fall(uint64_t aNow) noexcept { *this = {.Since = aNow}; }
    [[nodiscard]] bool Falls() const noexcept { return Since != 0; }

    // True once, when it lies still.
    bool See(uint64_t aNow, float aX, float aY, float aZ) noexcept
    {
        if (!Falls() || aNow < Since + kFall)
            return false;
        if (aNow > Since + kPatience)
        {
            *this = {};
            return false;
        }
        if (!StillAt || std::fabs(aX - X) > kSteady || std::fabs(aY - Y) > kSteady || std::fabs(aZ - Z) > kSteady)
        {
            X = aX, Y = aY, Z = aZ;
            StillAt = aNow;
            return false;
        }
        if (aNow < StillAt + kStill)
            return false;
        *this = {};
        return true;
    }
};

// Whether a body can have got from the place of its death to where it is said to lie. One that has fallen out of the world, or down a
// cliff where nobody gets to it, stays where the death was, and everybody can still search it there.
inline bool LiesNear(float aX, float aY, float aZ, float aFromX, float aFromY, float aFromZ) noexcept
{
    const float x = aX - aFromX, y = aY - aFromY, z = aZ - aFromZ;
    return std::isfinite(x) && std::isfinite(y) && std::isfinite(z) && x * x + y * y <= 3000.f * 3000.f && z <= 600.f && z >= -600.f;
}
}
