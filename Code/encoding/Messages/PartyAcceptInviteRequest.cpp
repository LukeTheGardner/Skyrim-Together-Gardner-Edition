#include <Messages/PartyAcceptInviteRequest.h>

void PartyAcceptInviteRequest::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, InviterId);
    Serialization::WriteVarInt(aWriter, Token);
}

void PartyAcceptInviteRequest::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    InviterId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Token = Serialization::ReadVarInt(aReader);
}
