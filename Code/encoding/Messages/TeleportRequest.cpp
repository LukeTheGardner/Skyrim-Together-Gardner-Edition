#include <Messages/TeleportRequest.h>

void TeleportRequest::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, PlayerId);
    Serialization::WriteVarInt(aWriter, Ticket);
}

void TeleportRequest::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    const uint64_t player = Serialization::ReadVarInt(aReader);
    PlayerId = player <= UINT32_MAX ? static_cast<uint32_t>(player) : 0;
    Ticket = Serialization::ReadVarInt(aReader);
}
