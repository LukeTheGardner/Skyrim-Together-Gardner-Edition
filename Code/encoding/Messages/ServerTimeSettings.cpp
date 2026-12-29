#include <Messages/ServerTimeSettings.h>
#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void ServerTimeSettings::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    timeModel.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, Tick);
    Serialization::WriteBool(aWriter, Alone);
}

void ServerTimeSettings::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    timeModel.Deserialize(aReader);
    Tick = Serialization::ReadVarInt(aReader);
    Alone = Serialization::ReadBool(aReader);
}
