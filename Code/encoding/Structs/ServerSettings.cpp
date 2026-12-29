#include "ServerSettings.h"
#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

bool ServerSettings::operator==(const ServerSettings& acRhs) const noexcept
{
    return Difficulty == acRhs.Difficulty && GreetingsEnabled == acRhs.GreetingsEnabled && PvpEnabled == acRhs.PvpEnabled && SyncPlayerHomes == acRhs.SyncPlayerHomes && DeathSystemEnabled == acRhs.DeathSystemEnabled &&
           PayAllFinesOnDeath == acRhs.PayAllFinesOnDeath && GoldLossRate == acRhs.GoldLossRate &&
           SyncPlayerCalendar == acRhs.SyncPlayerCalendar && AutoPartyJoin == acRhs.AutoPartyJoin &&
           CooperativeBounties == acRhs.CooperativeBounties && RecoverBounties == acRhs.RecoverBounties &&
           ApplyBounties == acRhs.ApplyBounties && SeparateWorlds == acRhs.SeparateWorlds;
}

bool ServerSettings::operator!=(const ServerSettings& acRhs) const noexcept
{
    return !this->operator==(acRhs);
}

void ServerSettings::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Difficulty);
    Serialization::WriteBool(aWriter, GreetingsEnabled);
    Serialization::WriteBool(aWriter, PvpEnabled);
    Serialization::WriteBool(aWriter, SyncPlayerHomes);
    Serialization::WriteBool(aWriter, DeathSystemEnabled);
    Serialization::WriteBool(aWriter, PayAllFinesOnDeath);
    Serialization::WriteVarInt(aWriter, GoldLossRate);
    Serialization::WriteBool(aWriter, SyncPlayerCalendar);
    Serialization::WriteBool(aWriter, AutoPartyJoin);
    Serialization::WriteBool(aWriter, CooperativeBounties);
    Serialization::WriteBool(aWriter, RecoverBounties);
    Serialization::WriteBool(aWriter, ApplyBounties);
    Serialization::WriteBool(aWriter, SeparateWorlds);
}

void ServerSettings::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    Difficulty = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    GreetingsEnabled = Serialization::ReadBool(aReader);
    PvpEnabled = Serialization::ReadBool(aReader);
    SyncPlayerHomes = Serialization::ReadBool(aReader);
    DeathSystemEnabled = Serialization::ReadBool(aReader);
    PayAllFinesOnDeath = Serialization::ReadBool(aReader);
    GoldLossRate = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    SyncPlayerCalendar = Serialization::ReadBool(aReader);
    AutoPartyJoin = Serialization::ReadBool(aReader);
    CooperativeBounties = Serialization::ReadBool(aReader);
    RecoverBounties = Serialization::ReadBool(aReader);
    ApplyBounties = Serialization::ReadBool(aReader);
    SeparateWorlds = Serialization::ReadBool(aReader);
}
