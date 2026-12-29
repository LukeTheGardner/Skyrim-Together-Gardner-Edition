#pragma once

#include "Message.h"

// This player wants to hear what the others in their party have told of their quests since it came together.
struct RequestEarlierSteps final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestEarlierSteps;

    RequestEarlierSteps()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer&) const noexcept override {}
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override { ClientMessage::DeserializeRaw(aReader); }

    bool operator==(const RequestEarlierSteps& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode(); }
};
