#include <Structs/TradeOffer.h>

void TradeOffer::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    aWriter.WriteBits(Id, 64);
    aWriter.WriteBits(Revision, 32);
    for (size_t i = 0; i < Players.size(); ++i)
    {
        aWriter.WriteBits(Players[i], 32);
        aWriter.WriteBits(Members[i], 64);
        aWriter.WriteBits(static_cast<uint32_t>(Items[i]), 32);
    }
}

void TradeOffer::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    uint64_t value{};
    aReader.ReadBits(Id, 64);
    aReader.ReadBits(value, 32);
    Revision = static_cast<uint32_t>(value);
    for (size_t i = 0; i < Players.size(); ++i)
    {
        aReader.ReadBits(value, 32);
        Players[i] = static_cast<uint32_t>(value);
        aReader.ReadBits(Members[i], 64);
        aReader.ReadBits(value, 32);
        Items[i] = static_cast<TradeItem>(value);
    }
}
