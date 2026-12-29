#pragma once

#include <Gardner/PartyMap.h>
#include <Gardner/SessionBoundary.h>
#include <chrono>
#include <mutex>
#include <optional>

struct World;
struct TransportService;
struct SetWaypointEvent;
struct RemoveWaypointEvent;
struct NotifySetWaypoint;
struct NotifyPartyInfo;
struct DisconnectedEvent;
struct UpdateEvent;

struct MapService
{
    MapService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    TP_NOCOPYMOVE(MapService);

    // Local command, applies to the current party membership only.
    bool SetSharing(bool pins, bool locations) noexcept;
    // The player's own choice. Everybody in a party starts out on the map, until they do not want that.
    bool Choose(bool pins, bool locations) noexcept;
    [[nodiscard]] bool IsSharing() const noexcept { return m_mode != 0; }

private:
    using Clock = std::chrono::steady_clock;
    struct Mark
    {
        size_t Friend{};
        // Placed ones are on the map, the others only have a line beside it.
        bool Pin{}, Placed{}, Faded{};
        float X{}, Y{};
        std::string Label;
    };
    // Where somebody was last seen under the open sky. That is the door of the place they are in now. This player is among them.
    struct Outside
    {
        uint32_t Player{};
        Gardner::PartyMap::Point At{};
        GameId Room{};
    };
    struct Panel
    {
        Clock::time_point Time{};
        Gardner::SessionBoundary::Stamp Session{};
        std::array<Mark, 4> Marks{};
        size_t Count{};
    };

    void Follow(uint32_t aPlayer, const Gardner::PartyMap::Point& acLive) noexcept;
    std::optional<Gardner::PartyMap::Point> Here() const noexcept;
    size_t FriendOf(uint32_t aPlayer) noexcept;
    void ShowOnCompass() noexcept;
    bool Current() const noexcept;
    void ResetView() noexcept;
    void OnSetWaypoint(const SetWaypointEvent& event) noexcept;
    void OnRemoveWaypoint(const RemoveWaypointEvent&) noexcept;
    void OnNotifySetWaypoint(const NotifySetWaypoint& frame) noexcept;
    void OnRoster(const NotifyPartyInfo&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDraw() noexcept;

    World& m_world;
    TransportService& m_transport;
    uint64_t m_membership{}, m_request{}, m_consent{}, m_lastFrame{};
    uint32_t m_mode{};
    bool m_resync{};
    Gardner::SessionBoundary::Stamp m_session{};
    Gardner::PartyMap::Peers m_peers{};
    std::array<Outside, 3> m_outside{};
    std::array<uint32_t, std::tuple_size_v<Gardner::PartyMap::Peers>> m_friends{};
    uint32_t m_wanted{Gardner::PartyMap::Both};
    int m_drawn{-1}, m_compass{-1};
    bool m_dotted{};
    Clock::time_point m_received{};
    std::mutex m_lock;
    Panel m_panel{};
    entt::scoped_connection m_set, m_remove, m_notify, m_roster, m_disconnect, m_update, m_draw;
};
