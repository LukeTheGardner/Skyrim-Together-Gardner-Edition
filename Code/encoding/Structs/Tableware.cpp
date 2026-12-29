#include <Structs/Tableware.h>
#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void Tableware::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Reference.Serialize(aWriter);
    Base.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, Membership);
    Serialization::WriteBool(aWriter, Moved);
    Before.Serialize(aWriter);
    After.Serialize(aWriter);
}

void Tableware::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    Reference.Deserialize(aReader);
    Base.Deserialize(aReader);
    Membership = Serialization::ReadVarInt(aReader);
    Moved = Serialization::ReadBool(aReader);
    Before.Deserialize(aReader);
    After.Deserialize(aReader);
}
