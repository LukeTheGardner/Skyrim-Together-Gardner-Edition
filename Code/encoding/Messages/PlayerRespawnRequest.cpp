#include <Messages/PlayerRespawnRequest.h>

void PlayerRespawnRequest::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Sequence);
}

void PlayerRespawnRequest::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);
    Sequence = Serialization::ReadVarInt(aReader);
}
