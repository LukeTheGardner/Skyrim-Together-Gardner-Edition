#pragma once

#include "Message.h"
#include <Gardner/Bounty.h>

struct NotifyBounty final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyBounty;
    NotifyBounty() : ServerMessage(Opcode) {}

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyBounty& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && Action == acRhs.Action && Claim == acRhs.Claim &&
               Receipt == acRhs.Receipt && Detail == acRhs.Detail;
    }

    Gardner::Reply Action{};
    Gardner::Attempt Claim{};
    uint64_t Receipt{};
    Gardner::Reason Detail{};
};
