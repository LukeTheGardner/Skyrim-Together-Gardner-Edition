#include <Messages/NotifyTeleport.h>
#include <TiltedCore/Serialization.hpp>

void NotifyTeleport::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    CellId.Serialize(aWriter);
    Position.Serialize(aWriter);
    WorldSpaceId.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, Ticket);
}

void NotifyTeleport::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    CellId.Deserialize(aReader);
    Position.Deserialize(aReader);
    WorldSpaceId.Deserialize(aReader);
    Ticket = Serialization::ReadVarInt(aReader);
}
