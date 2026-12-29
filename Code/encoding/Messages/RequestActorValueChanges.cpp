#include <Messages/RequestActorValueChanges.h>
#include <Gardner/ActorValuePolicy.h>

void RequestActorValueChanges::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Id);
    Serialization::WriteVarInt(aWriter, OwnershipEpoch);
    Serialization::WriteVarInt(aWriter, LastHealthSequence);

    aWriter.WriteBits(static_cast<uint8_t>(Condition), 2);
    Gardner::ActorValuePolicy::Write(aWriter, Values);
}

void RequestActorValueChanges::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    Id = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    OwnershipEpoch = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    LastHealthSequence = Serialization::ReadVarInt(aReader);

    uint64_t state{};
    Condition = aReader.ReadBits(state, 2) && state <= static_cast<uint64_t>(Gardner::NpcCondition::Standing)
        ? static_cast<Gardner::NpcCondition>(state) : Gardner::NpcCondition::Unknown;
    ValuesDecoded = Gardner::ActorValuePolicy::Read(aReader, Values);
}
