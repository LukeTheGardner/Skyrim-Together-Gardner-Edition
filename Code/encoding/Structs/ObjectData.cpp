#include <Structs/ObjectData.h>
#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

bool ObjectData::operator==(const ObjectData& acRhs) const noexcept
{
    return ServerId == acRhs.ServerId && Id == acRhs.Id && CellId == acRhs.CellId && WorldSpaceId == acRhs.WorldSpaceId && CurrentCoords == acRhs.CurrentCoords && CurrentInventory == acRhs.CurrentInventory && IsSenderFirst == acRhs.IsSenderFirst && IsContainer == acRhs.IsContainer && TreasureBase == acRhs.TreasureBase;
}

bool ObjectData::operator!=(const ObjectData& acRhs) const noexcept
{
    return !this->operator==(acRhs);
}

void ObjectData::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, ServerId);
    Id.Serialize(aWriter);
    CellId.Serialize(aWriter);
    WorldSpaceId.Serialize(aWriter);
    CurrentCoords.Serialize(aWriter);
    CurrentInventory.Serialize(aWriter);
    Serialization::WriteBool(aWriter, IsSenderFirst);
    Serialization::WriteBool(aWriter, IsContainer);
    Serialization::WriteVarInt(aWriter, TreasureBase);
}

void ObjectData::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Id.Deserialize(aReader);
    CellId.Deserialize(aReader);
    WorldSpaceId.Deserialize(aReader);
    CurrentCoords.Deserialize(aReader);
    CurrentInventory.Deserialize(aReader);
    IsSenderFirst = Serialization::ReadBool(aReader);
    IsContainer = Serialization::ReadBool(aReader);
    const auto base = Serialization::ReadVarInt(aReader);
    TreasureBase = IsContainer && base <= 0x00FFFFFFu ? static_cast<uint32_t>(base) : 0;
}
