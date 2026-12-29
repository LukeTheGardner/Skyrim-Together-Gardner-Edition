#pragma once

#include "Message.h"
#include "Structs/TimeModel.h"

/**
 * Sent when the game of a player who is alone in their world moved its own clock, for example by waiting.
 */
struct RequestPlayerTimeUpdate final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestPlayerTimeUpdate;

    RequestPlayerTimeUpdate()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestPlayerTimeUpdate& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && PlayerTime == acRhs.PlayerTime && Tick == acRhs.Tick; }

    TimeModel PlayerTime;
    // The one of the last ServerTimeSettings this game has read.
    uint64_t Tick{};
};
