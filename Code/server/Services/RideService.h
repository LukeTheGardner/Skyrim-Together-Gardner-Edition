#pragma once
#include <Events/PacketEvent.h>
#include <Gardner/Ride.h>
#include <array>
#include <map>

struct World;
struct Player;
struct NotifyMount;
struct RequestRideSeat;
struct UpdateEvent;
struct PlayerLeaveEvent;

struct RideService
{
    RideService(World&, entt::dispatcher&) noexcept;
    void Mounted(Player*, const NotifyMount&) noexcept;
    // Whether everybody was told of this very ride less than a second ago
    bool JustTold(const NotifyMount&) const noexcept;
    bool Ridden(uint32_t aHorse, uint32_t aExcept) const noexcept;
    bool RiddenBy(uint32_t aHorse, uint32_t aPlayer) const noexcept;
    // The avatar on this horse, 0 if there is none
    uint32_t RiderOf(uint32_t aHorse) const noexcept;
    // Nobody sits on this horse any more, or it goes to another player's game.
    void End(uint32_t aHorse) noexcept;
private:
    struct Mount { Gardner::Seat Binding{}; Gardner::Saddle Saddle{}; };
    World& m_world;
    std::map<uint32_t, Mount> m_mounts;
    // Rider and horse with their epochs, and when it was told
    std::map<std::array<uint32_t, 4>, uint64_t> m_told;
    std::map<uint32_t, uint64_t> m_sequences;
    std::map<uint64_t, Gardner::SeatLease> m_active;
    uint64_t m_next{};
    uint64_t m_nextLook{};
    entt::scoped_connection m_request, m_update, m_leave;
    std::optional<bool> Sits(const Mount& acRecord) const noexcept;
    void ReviewRides(uint64_t aNow) noexcept;
    void FindRiders(uint64_t aNow) noexcept;
    bool Eligible(const Gardner::Seat&, uint64_t) noexcept;
    void Send(const Gardner::Seat&, Gardner::RideOp) noexcept;
    void OnRequest(const PacketEvent<RequestRideSeat>&) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnLeave(const PlayerLeaveEvent&) noexcept;
};
