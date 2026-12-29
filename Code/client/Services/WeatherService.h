#pragma once

#include <Gardner/Weather.h>

struct World;
struct TransportService;
struct PreUpdateEvent;
struct UpdateEvent;
struct DisconnectedEvent;
struct PartyJoinedEvent;
struct PartyLeftEvent;
struct PartyRoleEvent;
struct NotifyWeatherChange;
struct WeatherHeldEvent;

/**
 * @brief Responsible for weather changes, which is controlled on a party-per-party basis.
 */
struct WeatherService
{
    WeatherService(World& aWorld, TransportService& aTransport, entt::dispatcher& aDispatcher);
    ~WeatherService() noexcept = default;

    TP_NOCOPYMOVE(WeatherService);

    [[nodiscard]] bool IsLeaderNearby() const noexcept;
    void OnRemoteSpell(uint32_t aCasterId, int32_t aSeconds) noexcept;

protected:
    void OnPreUpdate(const PreUpdateEvent& acEvent) noexcept;
    void OnUpdate(const UpdateEvent& acEvent) noexcept;
    void OnDisconnected(const DisconnectedEvent& acEvent) noexcept;
    void OnPartyJoinedEvent(const PartyJoinedEvent& acEvent) noexcept;
    void OnPartyLeftEvent(const PartyLeftEvent& acEvent) noexcept;
    void OnPartyRoleEvent(const PartyRoleEvent& acEvent) noexcept;
    void OnWaitingFor3DRemoved(entt::registry& aRegistry, entt::entity aEntity) noexcept;
    void OnPlayerComponentRemoved(entt::registry& aRegistry, entt::entity aEntity) noexcept;
    void OnWeatherChange(const NotifyWeatherChange& acMessage) noexcept;
    void OnWeatherHeld(const WeatherHeldEvent& acEvent) noexcept;

    void ReviewSave() noexcept;
    void WatchOwnWeather(const double acDelta) noexcept;
    void RunWeatherUpdates(const double acDelta) noexcept;

    void ToggleGameWeatherSystem(bool aToggle) noexcept;
    void SetCachedWeather() noexcept;
    bool LeavesLeadersWeather(double acDelta) noexcept;

private:
    World& m_world;
    TransportService& m_transport;

    /**
    * This variable has two uses:
    * For the party leader, it is used to detect weather changes.
    * For non-leaders, it is used to reapply the server weather if it changes.
    */
    uint32_t m_cachedWeatherId{};
    // The leader's weather that was last set in this game. Zero once this game goes on by itself.
    uint32_t m_forcedWeatherId{};
    bool m_holds{}; // It is held as well, because the game would not keep it otherwise.
    double m_apart{}; // seconds until the leader's weather may count again, see LeavesLeadersWeather
    Gardner::HeldWeather m_ownWeather{};
    Gardner::ChosenWeather m_chosenWeather{};
    Gardner::SpellWeather m_spellWeather{};
    uint64_t m_load{};
    bool m_reviewSave{};
    bool m_savedInSession{};

    entt::scoped_connection m_preUpdateConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectConnection;
    entt::scoped_connection m_partyJoinedConnection;
    entt::scoped_connection m_partyLeftConnection;
    entt::scoped_connection m_partyRoleConnection;
    entt::scoped_connection m_playerAddedConnection;
    entt::scoped_connection m_playerRemovedConnection;
    entt::scoped_connection m_weatherChangeConnection;
    entt::scoped_connection m_weatherHeldConnection;
};
