#pragma once

#include <Structs/GameId.h>
#include <Structs/Vector3_NetQuantize.h>

// Stable positions only. No activation, inventory or creation of references.
struct Tableware
{
    GameId Reference{};
    GameId Base{};
    uint64_t Membership{};
    bool Moved{};
    Vector3_NetQuantize Before{}, After{};

    bool operator==(const Tableware&) const noexcept = default;
    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;
    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;
};
