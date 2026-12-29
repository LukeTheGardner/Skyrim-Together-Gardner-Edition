#pragma once
#include "Message.h"
#include <Gardner/Rescue.h>
#include <limits>
#include <initializer_list>

namespace Gardner
{
inline void WriteRescue(TiltedPhoques::Buffer::Writer& writer, const RescueSignal& data) noexcept
{
    writer.WriteBits(static_cast<uint8_t>(data.Action), 8);
    for (uint64_t field : std::initializer_list<uint64_t>{data.Target, data.Actor, data.Epoch, data.Cycle, data.Membership,
            data.Helper, data.HelperActor, data.HelperEpoch, data.HelperMembership, data.Consent, data.Deadline})
        Serialization::WriteVarInt(writer, field);
}

inline void ReadRescue(TiltedPhoques::Buffer::Reader& reader, RescueSignal& data) noexcept
{
    uint64_t action{};
    reader.ReadBits(action, 8);
    bool valid = action > 0 && action <= static_cast<uint8_t>(RescueAction::Saved);
    const auto id = [&]() {
        const auto value = Serialization::ReadVarInt(reader);
        if (value > std::numeric_limits<uint32_t>::max())
            valid = false;
        return static_cast<uint32_t>(value);
    };
    data.Target = id();
    data.Actor = id();
    data.Epoch = id();
    data.Cycle = Serialization::ReadVarInt(reader);
    data.Membership = Serialization::ReadVarInt(reader);
    data.Helper = id();
    data.HelperActor = id();
    data.HelperEpoch = id();
    data.HelperMembership = Serialization::ReadVarInt(reader);
    data.Consent = Serialization::ReadVarInt(reader);
    data.Deadline = Serialization::ReadVarInt(reader);
    data.Action = valid ? static_cast<RescueAction>(action) : RescueAction::None;
}
}
