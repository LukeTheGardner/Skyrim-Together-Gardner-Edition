#pragma once

#include "Message.h"
#include <Gardner/Bounty.h>

struct RequestBounty final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestBounty;
    RequestBounty() : ClientMessage(Opcode) {}

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestBounty& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && Action == acRhs.Action && Claim == acRhs.Claim &&
               Receipt == acRhs.Receipt && Detail == acRhs.Detail && Sequence == acRhs.Sequence;
    }

    Gardner::Intent Action{};
    Gardner::Attempt Claim{};
    uint64_t Receipt{};
    Gardner::Reason Detail{};
    uint64_t Sequence{};
};
