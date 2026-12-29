#include <Messages/RequestSetWaypoint.h>
#include <TiltedCore/Serialization.hpp>

void RequestSetWaypoint::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Membership);
    Serialization::WriteVarInt(aWriter, Sequence);
    Position.Serialize(aWriter);
    WorldSpaceFormID.Serialize(aWriter);
}

void RequestSetWaypoint::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);
    Membership = Serialization::ReadVarInt(aReader);
    Sequence = Serialization::ReadVarInt(aReader);
    Position.Deserialize(aReader);
    WorldSpaceFormID.Deserialize(aReader);
}
