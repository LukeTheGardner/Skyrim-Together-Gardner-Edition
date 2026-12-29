#pragma once
#include <Gardner/Ride.h>
#include <Gardner/SessionBoundary.h>
#include <mutex>
#include <string_view>

struct TransportService;
struct World;
struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyRideSeat;
struct Actor;

struct RideService
{
    RideService(World&, entt::dispatcher&, TransportService&) noexcept;
    void Command(std::string_view) noexcept;
private:
    Actor* Resolve() noexcept;
    void Message(const char*) noexcept;
    bool Send(Gardner::RideOp) noexcept;
    void Clear() noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnSeat(const NotifyRideSeat&) noexcept;
    void OnDisconnect(const DisconnectedEvent&) noexcept;
    void OnDraw() noexcept;
    void LogSeat(Actor* apHorse) const noexcept;

    World& m_world;
    TransportService& m_transport;
    Gardner::SessionBoundary::Stamp m_session{};
    Gardner::Seat m_seat{};
    bool m_preview{}, m_joining{};
    uint64_t m_sequence{}, m_last{}, m_until{}, m_pulse{}, m_sample{};
    uint32_t m_handle{};
    std::mutex m_lock;
    float m_x{}, m_y{};
    bool m_visible{};
    entt::scoped_connection m_update, m_notify, m_disconnect, m_draw;
};
