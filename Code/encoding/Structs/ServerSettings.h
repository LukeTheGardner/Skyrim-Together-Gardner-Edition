#pragma once

using TiltedPhoques::Buffer;

struct ServerSettings
{
    bool operator==(const ServerSettings& acRhs) const noexcept;
    bool operator!=(const ServerSettings& acRhs) const noexcept;

    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;
    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;

    uint32_t Difficulty{};
    bool GreetingsEnabled{};
    bool PvpEnabled{};
    bool SyncPlayerHomes{};
    bool DeathSystemEnabled{};
    bool PayAllFinesOnDeath{};
    uint32_t GoldLossRate{};
    bool SyncPlayerCalendar{};
    bool AutoPartyJoin{};
    bool CooperativeBounties{};
    bool RecoverBounties{};
    bool ApplyBounties{};
    // Every party has its own copy of the world. A player without a party has one too.
    bool SeparateWorlds{};
};
