#include "RequestPlayerTimeUpdate.h"
#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestPlayerTimeUpdate::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    PlayerTime.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, Tick);
}

void RequestPlayerTimeUpdate::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    PlayerTime.Deserialize(aReader);
    Tick = Serialization::ReadVarInt(aReader);
}
