#pragma once

#include <cstdint>
#include <iterator>
#include <optional>
#include <string_view>

namespace Gardner
{
// A place in the program by the number that the Address Library gives to a function or a global. An address alone means
// something else in every version of the game, the number does not.
struct CrashPlace
{
    uint64_t Id{};
    uint64_t Behind{}; // bytes after the start of it

    // The last one that begins at or before this offset. Nothing for a place behind the last one, which is not the game's.
    template <class Starts> [[nodiscard]] static std::optional<CrashPlace> Find(const Starts& acStarts, uint64_t aOffset) noexcept
    {
        const auto next = acStarts.upper_bound(aOffset);
        if (next == acStarts.begin() || next == acStarts.end())
            return std::nullopt;
        const auto& [start, id] = *std::prev(next);
        return CrashPlace{id, aOffset - start};
    }
};

// Only a file that this program wrote itself is ever deleted to make room for the next one.
[[nodiscard]] constexpr bool IsCrashFile(std::string_view aName) noexcept
{
    return aName.starts_with("crash_UTC_") && aName.ends_with(".dmp");
}
}
