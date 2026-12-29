#include <Messages/RequestRemoveWaypoint.h>
#include <TiltedCore/Serialization.hpp>

void RequestRemoveWaypoint::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Membership);
    Serialization::WriteVarInt(aWriter, Sequence);
    Serialization::WriteVarInt(aWriter, Mode);
}

void RequestRemoveWaypoint::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);
    Membership = Serialization::ReadVarInt(aReader);
    Sequence = Serialization::ReadVarInt(aReader);
    const auto mode = Serialization::ReadVarInt(aReader);
    Mode = mode <= Gardner::PartyMap::Clear ? static_cast<uint32_t>(mode) : UINT32_MAX;
}
