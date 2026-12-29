#pragma once

#include "Message.h"

#include <Structs/GameId.h>

// Somebody in the party has picked this lock.
struct NotifyLockChange final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyLockChange;
    NotifyLockChange()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyLockChange& acRhs) const noexcept { return Id == acRhs.Id && GetOpcode() == acRhs.GetOpcode(); }

    GameId Id;
};
