#include <Structs/GroundDrop.h>
#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void GroundDrop::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    aWriter.WriteBits(static_cast<uint8_t>(Action), 8);
    Serialization::WriteVarInt(aWriter, Owner);
    Serialization::WriteVarInt(aWriter, Token);
    Base.Serialize(aWriter);
    Cell.Serialize(aWriter);
    Position.Serialize(aWriter);
}

void GroundDrop::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    uint64_t action{};
    aReader.ReadBits(action, 8);
    Action = static_cast<GroundAction>(action);
    Owner = Serialization::ReadVarInt(aReader) & 0xffffffff;
    Token = Serialization::ReadVarInt(aReader);
    Base.Deserialize(aReader);
    Cell.Deserialize(aReader);
    Position.Deserialize(aReader);
}
