#include <Messages/RequestNpcNeeds.h>

void RequestNpcNeeds::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Needs.size());
    for (const auto& [id, need] : Needs)
    {
        Serialization::WriteVarInt(aWriter, id);
        aWriter.WriteBits(static_cast<uint8_t>(need), 3);
    }
    Serialization::WriteVarInt(aWriter, Errands.size());
    for (const auto& [id, errand] : Errands)
    {
        Serialization::WriteVarInt(aWriter, id);
        Serialization::WriteVarInt(aWriter, errand.Task);
        Serialization::WriteBool(aWriter, errand.Own);
    }
    Serialization::WriteVarInt(aWriter, Attacks.size());
    for (const auto& [id, victim] : Attacks)
    {
        Serialization::WriteVarInt(aWriter, id);
        Serialization::WriteVarInt(aWriter, victim);
    }
    Serialization::WriteVarInt(aWriter, Facing.size());
    for (const auto& [id, victim] : Facing)
    {
        Serialization::WriteVarInt(aWriter, id);
        Serialization::WriteVarInt(aWriter, victim);
    }
    Serialization::WriteVarInt(aWriter, Along.size());
    for (const uint32_t id : Along)
        Serialization::WriteVarInt(aWriter, id);
}

void RequestNpcNeeds::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    const uint64_t count = std::min<uint64_t>(Serialization::ReadVarInt(aReader), 1024);
    for (uint64_t i = 0; i < count; ++i)
    {
        const auto id = static_cast<uint32_t>(Serialization::ReadVarInt(aReader));
        Needs[id] = Gardner::ReadNeed(aReader);
    }
    const uint64_t errands = std::min<uint64_t>(Serialization::ReadVarInt(aReader), 1024);
    for (uint64_t i = 0; i < errands; ++i)
    {
        auto& errand = Errands[static_cast<uint32_t>(Serialization::ReadVarInt(aReader))];
        errand.Task = static_cast<uint32_t>(Serialization::ReadVarInt(aReader));
        errand.Own = Serialization::ReadBool(aReader);
    }
    const uint64_t attacks = std::min<uint64_t>(Serialization::ReadVarInt(aReader), 1024);
    for (uint64_t i = 0; i < attacks; ++i)
    {
        const auto id = static_cast<uint32_t>(Serialization::ReadVarInt(aReader));
        Attacks[id] = static_cast<uint32_t>(Serialization::ReadVarInt(aReader));
    }
    const uint64_t facing = std::min<uint64_t>(Serialization::ReadVarInt(aReader), 1024);
    for (uint64_t i = 0; i < facing; ++i)
    {
        const auto id = static_cast<uint32_t>(Serialization::ReadVarInt(aReader));
        Facing[id] = static_cast<uint32_t>(Serialization::ReadVarInt(aReader));
    }
    const uint64_t companions = std::min<uint64_t>(Serialization::ReadVarInt(aReader), 1024);
    for (uint64_t i = 0; i < companions; ++i)
        Along.insert(static_cast<uint32_t>(Serialization::ReadVarInt(aReader)));
}
