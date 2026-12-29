#pragma once

#include "Message.h"

using TiltedPhoques::Vector;

/**
 * Sent when the number of players in the sleep/wait menu changes. Hours stay zero until RequiredCount are in.
 * Then the shared time advances by them, the shortest time anyone asked for.
 */
struct NotifyTimeSkip final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyTimeSkip;

    NotifyTimeSkip()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyTimeSkip& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && Hours == acRhs.Hours && ReadyCount == acRhs.ReadyCount && RequiredCount == acRhs.RequiredCount &&
               Missing == acRhs.Missing && Tick == acRhs.Tick;
    }

    float Hours{};
    uint32_t ReadyCount{};
    uint32_t RequiredCount{};
    // The players who have not agreed yet.
    Vector<uint32_t> Missing{};
    // When the time was skipped.
    uint64_t Tick{};
};
