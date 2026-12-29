#include <Messages/NotifyActorValueChanges.h>
#include <Gardner/ActorValuePolicy.h>

void NotifyActorValueChanges::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Id);
    Serialization::WriteVarInt(aWriter, OwnershipEpoch);

    aWriter.WriteBits(static_cast<uint8_t>(Condition), 2);
    Gardner::ActorValuePolicy::Write(aWriter, Values);
}

void NotifyActorValueChanges::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    Id = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    OwnershipEpoch = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;

    uint64_t state{};
    Condition = aReader.ReadBits(state, 2) && state <= static_cast<uint64_t>(Gardner::NpcCondition::Standing)
        ? static_cast<Gardner::NpcCondition>(state) : Gardner::NpcCondition::Unknown;
    ValuesDecoded = Gardner::ActorValuePolicy::Read(aReader, Values);
}
