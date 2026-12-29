#include "NotifyTimeSkip.h"

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifyTimeSkip::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteFloat(aWriter, Hours);
    Serialization::WriteVarInt(aWriter, ReadyCount);
    Serialization::WriteVarInt(aWriter, RequiredCount);
    aWriter.WriteBits(Missing.size() & 0xFF, 8);
    for (const auto player : Missing)
        Serialization::WriteVarInt(aWriter, player);
    Serialization::WriteVarInt(aWriter, Tick);
}

void NotifyTimeSkip::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    Hours = Serialization::ReadFloat(aReader);
    ReadyCount = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    RequiredCount = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    uint64_t count = 0;
    aReader.ReadBits(count, 8);
    Missing.resize(count);
    for (auto& player : Missing)
        player = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Tick = Serialization::ReadVarInt(aReader);
}
