#include <Messages/EnterInteriorCellRequest.h>
#include <TiltedCore/Serialization.hpp>

void EnterInteriorCellRequest::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    CellId.Serialize(aWriter);
    Serialization::WriteBool(aWriter, Own);
    Serialization::WriteVarInt(aWriter, Host);
    Serialization::WriteBool(aWriter, Stays);
}

void EnterInteriorCellRequest::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    CellId.Deserialize(aReader);
    Own = Serialization::ReadBool(aReader);
    Host = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Stays = Serialization::ReadBool(aReader);
}
