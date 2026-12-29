#include <Messages/NotifyInventoryChanges.h>
#include <TiltedCore/Serialization.hpp>

void NotifyInventoryChanges::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, ServerId);
    Serialization::WriteVarInt(aWriter, OwnershipEpoch);
    Serialization::WriteVarInt(aWriter, Sequence);
    Serialization::WriteVarInt(aWriter, ExpectedCount);
    Serialization::WriteBool(aWriter, Conflict);
    Item.Serialize(aWriter);
    Serialization::WriteBool(aWriter, Drop);
    Serialization::WriteBool(aWriter, Deposit);
}

void NotifyInventoryChanges::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    ServerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    OwnershipEpoch = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Sequence = Serialization::ReadVarInt(aReader);
    ExpectedCount = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Conflict = Serialization::ReadBool(aReader);
    Item.Deserialize(aReader);
    Drop = Serialization::ReadBool(aReader);
    Deposit = Serialization::ReadBool(aReader);
}
