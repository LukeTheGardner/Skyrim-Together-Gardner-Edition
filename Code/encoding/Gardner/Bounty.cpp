#include <Gardner/Bounty.h>
#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void Gardner::Attempt::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    aWriter.WriteBits(static_cast<uint8_t>(Rule), 8);
    Target.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, Actor);
    Serialization::WriteVarInt(aWriter, Epoch);
    Serialization::WriteVarInt(aWriter, Instance);
    Serialization::WriteVarInt(aWriter, Membership);
    aWriter.WriteBits(Key.Low, 64);
    aWriter.WriteBits(Key.High, 64);
}

void Gardner::Attempt::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    uint64_t tmp{};
    aReader.ReadBits(tmp, 8);
    Rule = static_cast<Bounty>(tmp);
    Target.Deserialize(aReader);
    Actor = static_cast<uint32_t>(Serialization::ReadVarInt(aReader));
    Epoch = static_cast<uint32_t>(Serialization::ReadVarInt(aReader));
    Instance = static_cast<uint32_t>(Serialization::ReadVarInt(aReader));
    Membership = Serialization::ReadVarInt(aReader);
    aReader.ReadBits(Key.Low, 64);
    aReader.ReadBits(Key.High, 64);
}
