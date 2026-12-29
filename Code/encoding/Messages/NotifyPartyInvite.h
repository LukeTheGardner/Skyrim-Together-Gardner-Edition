#pragma once

#include "Message.h"

struct NotifyPartyInvite final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyPartyInvite;

    NotifyPartyInvite()
        : ServerMessage(Opcode)
    {
    }

    virtual ~NotifyPartyInvite() = default;

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyPartyInvite& acRhs) const noexcept { return Token == acRhs.Token && InviterId == acRhs.InviterId && ExpiryTick == acRhs.ExpiryTick && Returns == acRhs.Returns && GetOpcode() == acRhs.GetOpcode(); }

    uint32_t InviterId{};
    uint64_t ExpiryTick{};
    uint64_t Token{};
    bool Returns{}; // into the party of the one who reads this
};
