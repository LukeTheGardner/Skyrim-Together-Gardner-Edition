#include <Messages/NotifyBounty.h>
#include <TiltedCore/Serialization.hpp>

void NotifyBounty::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    aWriter.WriteBits(static_cast<uint8_t>(Action), 8);
    aWriter.WriteBits(static_cast<uint8_t>(Detail), 8);
    Claim.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, Receipt);
}

void NotifyBounty::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);
    uint64_t tmp{};
    aReader.ReadBits(tmp, 8);
    Action = static_cast<Gardner::Reply>(tmp);
    aReader.ReadBits(tmp, 8);
    Detail = static_cast<Gardner::Reason>(tmp);
    Claim.Deserialize(aReader);
    Receipt = Serialization::ReadVarInt(aReader);
}
