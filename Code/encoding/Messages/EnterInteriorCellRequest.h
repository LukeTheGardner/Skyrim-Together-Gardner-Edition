#pragma once

#include "Message.h"
#include <Structs/GameId.h>

using TiltedPhoques::String;

struct EnterInteriorCellRequest final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kEnterInteriorCellRequest;

    EnterInteriorCellRequest()
        : ClientMessage(Opcode)
    {
    }

    virtual ~EnterInteriorCellRequest() = default;

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const EnterInteriorCellRequest& acRhs) const noexcept { return CellId == acRhs.CellId && Own == acRhs.Own && Host == acRhs.Host && Stays == acRhs.Stays && GetOpcode() == acRhs.GetOpcode(); }

    GameId CellId{};
    // The room belongs to this player's own home.
    bool Own{};
    // This player visits somebody who lives here.
    uint32_t Host{};
    // They have been a guest in that house already and only go into another room of it.
    bool Stays{};
};
