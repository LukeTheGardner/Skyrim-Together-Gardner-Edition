#include <Structs/Inventory.h>
#include <Gardner/InventoryPolicy.h>
#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void Inventory::EffectItem::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteFloat(aWriter, Magnitude);
    Serialization::WriteVarInt(aWriter, Area);
    Serialization::WriteVarInt(aWriter, Duration);
    Serialization::WriteFloat(aWriter, RawCost);
    EffectId.Serialize(aWriter);
}

void Inventory::EffectItem::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    Magnitude = Serialization::ReadFloat(aReader);
    Area = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Duration = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    RawCost = Serialization::ReadFloat(aReader);
    EffectId.Deserialize(aReader);
}

void Inventory::Entry::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    BaseId.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, Count);

    Serialization::WriteFloat(aWriter, ExtraCharge);

    ExtraEnchantId.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, ExtraEnchantCharge);
    if (EnchantData.Effects.size() > 64)
    {
        aWriter.WriteBits(0, 7);
    }
    else
    {
        aWriter.WriteBits(EnchantData.Effects.size(), 7);
        for (const EffectItem& effect : EnchantData.Effects)
            effect.Serialize(aWriter);
    }

    Serialization::WriteFloat(aWriter, ExtraHealth);

    ExtraPoisonId.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, ExtraPoisonCount);

    Serialization::WriteVarInt(aWriter, ExtraSoulLevel);

    Serialization::WriteBool(aWriter, EnchantData.IsWeapon);
    Serialization::WriteBool(aWriter, ExtraEnchantRemoveUnequip);
    Serialization::WriteBool(aWriter, ExtraWorn);
    Serialization::WriteBool(aWriter, ExtraWornLeft);
    Serialization::WriteBool(aWriter, IsQuestItem);
    Serialization::WriteBool(aWriter, LocalOnly || EnchantData.Effects.size() > 64);
}

void Inventory::Entry::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    *this = Entry{};
    BaseId.Deserialize(aReader);
    Count = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;

    ExtraCharge = Serialization::ReadFloat(aReader);

    ExtraEnchantId.Deserialize(aReader);
    ExtraEnchantCharge = Serialization::ReadVarInt(aReader) & 0xFFFF;
    uint64_t effectCount{};
    const bool validCount = aReader.ReadBits(effectCount, 7);
    for (uint64_t i = 0; i < effectCount; i++)
    {
        EffectItem effect;
        effect.Deserialize(aReader);
        EnchantData.Effects.push_back(effect);
    }

    ExtraHealth = Serialization::ReadFloat(aReader);

    ExtraPoisonId.Deserialize(aReader);
    ExtraPoisonCount = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;

    ExtraSoulLevel = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;

    EnchantData.IsWeapon = Serialization::ReadBool(aReader);
    ExtraEnchantRemoveUnequip = Serialization::ReadBool(aReader);
    ExtraWorn = Serialization::ReadBool(aReader);
    ExtraWornLeft = Serialization::ReadBool(aReader);
    IsQuestItem = Serialization::ReadBool(aReader);
    LocalOnly = Serialization::ReadBool(aReader) || !validCount || effectCount > 64;
}

bool Inventory::operator==(const Inventory& acRhs) const noexcept
{
    return LocalOnly == acRhs.LocalOnly && Partial == acRhs.Partial && Entries == acRhs.Entries && CurrentMagicEquipment == acRhs.CurrentMagicEquipment;
}

bool Inventory::operator!=(const Inventory& acRhs) const noexcept
{
    return !this->operator==(acRhs);
}

bool Inventory::Entry::operator==(const Inventory::Entry& acRhs) const noexcept
{
    return BaseId == acRhs.BaseId && Count == acRhs.Count && IsExtraDataEquals(acRhs);
}

bool Inventory::Entry::operator!=(const Inventory::Entry& acRhs) const noexcept
{
    return !this->operator==(acRhs);
}

void Inventory::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    const bool withheld = LocalOnly || Entries.size() > Gardner::kInventoryLimit || ContainsQuestItems() ||
        std::any_of(Entries.begin(), Entries.end(), [](const auto& acEntry) { return acEntry.LocalOnly || acEntry.EnchantData.Effects.size() > 64; });
    Serialization::WriteBool(aWriter, withheld);
    if (withheld)
        return;
    Serialization::WriteBool(aWriter, Partial);
    aWriter.WriteBits(Entries.size(), 10);
    for (const Entry& entry : Entries)
    {
        entry.Serialize(aWriter);
    }

    CurrentMagicEquipment.Serialize(aWriter);
}

void Inventory::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    *this = Inventory{};
    LocalOnly = Serialization::ReadBool(aReader);
    if (LocalOnly)
        return;
    Partial = Serialization::ReadBool(aReader);
    uint64_t count{};
    LocalOnly = !aReader.ReadBits(count, 10) || count > Gardner::kInventoryLimit;
    for (uint32_t i = 0; i < count; i++)
    {
        Entry entry;
        entry.Deserialize(aReader);
        LocalOnly |= entry.LocalOnly || entry.IsQuestItem;
        Entries.push_back(std::move(entry));
    }

    CurrentMagicEquipment.Deserialize(aReader);
}

std::optional<Inventory::Entry> Inventory::GetEntryById(GameId& aItemId) const noexcept
{
    auto entry = std::find_if(Entries.begin(), Entries.end(), [aItemId](auto entry) { return entry.BaseId == aItemId; });
    if (entry == Entries.end())
        return std::nullopt;

    return {*entry};
}

int32_t Inventory::GetEntryCountById(GameId& aItemId) const noexcept
{
    auto entry = GetEntryById(aItemId);
    if (!entry)
        return 0;

    return entry->Count;
}

bool Inventory::AddOrRemoveEntry(const Entry& acEntry) noexcept
{
    if (!Gardner::ShareableItem(acEntry, true) || !Gardner::ShareableInventory(*this))
        return false;

    const auto duplicate = std::find_if(Entries.begin(), Entries.end(), [&acEntry](const Entry& acItem) { return acItem.BaseId == acEntry.BaseId; });
    if (duplicate == Entries.end())
    {
        if (acEntry.Count < 0 || Entries.size() >= Gardner::kInventoryLimit)
            return false;
        Entries.push_back(acEntry);
        return true;
    }

    if (!duplicate->CanBeMerged(acEntry) || duplicate->Count <= 0 ||
        std::any_of(std::next(duplicate), Entries.end(), [&acEntry](const Entry& acItem) { return acItem.BaseId == acEntry.BaseId; }))
        return false;

    const int64_t total = static_cast<int64_t>(duplicate->Count) + acEntry.Count;
    if (total < 0 || total > Gardner::kStackLimit)
        return false;
    if (total == 0)
        Entries.erase(duplicate);
    else
        duplicate->Count = static_cast<int32_t>(total);
    return true;
}

void Inventory::UpdateEquipment(const Inventory& acNewInventory) noexcept
{
    while (true)
    {
        auto wornEntry = std::find_if(Entries.begin(), Entries.end(), [](auto& aEntry) { return aEntry.IsWorn(); });
        if (wornEntry == Entries.end())
            break;

        wornEntry->ExtraWorn = wornEntry->ExtraWornLeft = false;
    }

    for (const auto& newEntry : acNewInventory.Entries)
    {
        if (!newEntry.IsWorn())
            continue;

        auto entry = std::find_if(Entries.begin(), Entries.end(), [&newEntry](auto& aEntry) { return aEntry.BaseId == newEntry.BaseId; });

        // This shouldn't happen
        if (entry == Entries.end())
            continue;

        entry->ExtraWorn = newEntry.ExtraWorn;
        entry->ExtraWornLeft = newEntry.ExtraWornLeft;
    }

    CurrentMagicEquipment = acNewInventory.CurrentMagicEquipment;
}

void Inventory::RemoveByFilter(std::function<bool(const Entry&)> aFilter) noexcept
{
    Entries.erase(std::remove_if(Entries.begin(), Entries.end(), aFilter), Entries.end());
}

bool Inventory::ContainsQuestItems() const noexcept
{
    for (const auto& entry : Entries)
    {
        if (entry.IsQuestItem)
            return true;
    }
    return false;
}