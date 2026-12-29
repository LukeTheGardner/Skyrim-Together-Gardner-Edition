#include <Messages/RequestBounty.h>
#include <TiltedCore/Serialization.hpp>

void RequestBounty::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    aWriter.WriteBits(static_cast<uint8_t>(Action), 8);
    aWriter.WriteBits(static_cast<uint8_t>(Detail), 8);
    Claim.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, Receipt);
    Serialization::WriteVarInt(aWriter, Sequence);
}

void RequestBounty::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);
    uint64_t tmp{};
    aReader.ReadBits(tmp, 8);
    Action = static_cast<Gardner::Intent>(tmp);
    aReader.ReadBits(tmp, 8);
    Detail = static_cast<Gardner::Reason>(tmp);
    Claim.Deserialize(aReader);
    Receipt = Serialization::ReadVarInt(aReader);
    Sequence = Serialization::ReadVarInt(aReader);
}
