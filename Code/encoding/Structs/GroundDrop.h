#pragma once

#include <Structs/GameId.h>
#include <Structs/Vector3_NetQuantize.h>

// The token is an inventory serial, never a runtime handle. A marker alone is
// inert. Only one party member can receive a release for a given token.
enum class GroundAction : uint8_t
{
    None, Offer, Withdraw, Claim, Hold, Ready, Release, Received, Cancel, Finish
};

struct GroundDrop
{
    GroundAction Action{};
    uint32_t Owner{};
    uint64_t Token{};
    GameId Base{};
    GameId Cell{};
    Vector3_NetQuantize Position{};

    bool operator==(const GroundDrop&) const noexcept = default;
    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;
    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;
};
