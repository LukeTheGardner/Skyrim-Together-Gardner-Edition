#pragma once

#include "Events/ConnectedEvent.h"
#include "Events/DisconnectedEvent.h"

#include <atomic>
#include <Gardner/Motion.h>
#include <Gardner/Reconnect.h>
#include <Gardner/SessionBoundary.h>
#include <Client.hpp>

struct ImguiService;
struct UpdateEvent;
struct ClientMessage;
struct AuthenticationResponse;
struct NotifySettingsChange;

struct World;

using TiltedPhoques::Client;

/**
 * @brief Handles communication with the server.
 */
struct TransportService : Client
{
    TransportService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~TransportService() noexcept = default;

    TP_NOCOPYMOVE(TransportService);

    bool Send(const ClientMessage& acMessage, TiltedPhoques::EPacketFlags aPacketFlags = TiltedPhoques::kReliable) const noexcept;

    void OnConsume(const void* apData, uint32_t aSize) override;
    void OnConnected() override;
    void OnDisconnected(EDisconnectReason aReason) override;
    void OnUpdate() override;

    [[nodiscard]] bool IsOnline() const noexcept { return m_connected && SameLoad(); }
    [[nodiscard]] bool IsConnected() const noexcept { return IsOnline() && Client::IsConnected(); }
    [[nodiscard]] bool HasLink() const noexcept { return m_connecting || m_connected; }
    bool ConnectLab() noexcept;
    // The player wants to leave, or to end the wait for a lost connection.
    void Leave() noexcept;
    [[nodiscard]] bool HasReturned() const noexcept { return m_reconnect.Fresh(static_cast<uint64_t>(m_lastPollTime)); }
    const uint32_t& GetLocalPlayerId() const noexcept { return m_localPlayerId; }

    // Times below are in ms on the networking library's local clock, which keeps running while the game thread is stalled

    // When the message being handled arrived from the network, it may have waited out a long frame since.
    // Only meaningful while a received message is being handled.
    [[nodiscard]] double GetMessageReceiveTime() const noexcept;
    // When received messages were last picked up, everything that arrived before then has been handled
    [[nodiscard]] double GetLastPollTime() const noexcept { return m_lastPollTime; }

    // The server's time in ms for all that is sent and compared, see SteadyTick
    [[nodiscard]] uint64_t GetTick() const noexcept;

protected:
    // Event handlers
    void HandleUpdate(const UpdateEvent& acEvent) noexcept;
    void HandleConnected(const ConnectedEvent& acEvent) noexcept;
    void HandleDisconnected(const DisconnectedEvent& acEvent) noexcept;

    // Packet handlers
    void HandleAuthenticationResponse(const AuthenticationResponse& acMessage) noexcept;
    void HandleNotifySettingsChange(const NotifySettingsChange& acMessage) noexcept;

private:
    World& m_world;
    entt::dispatcher& m_dispatcher;
    bool SameLoad() const noexcept { return m_linkLoad.load() == Gardner::g_boundary.Load(); }
    std::atomic_bool m_connected{false};
    std::atomic_bool m_connecting{false};
    std::atomic_uint64_t m_linkLoad{};
    void TryAgain() noexcept;
    Gardner::Reconnect m_reconnect{};
    bool m_full{}; // The server had no place, perhaps because it still keeps the one of the lost connection.
    uint32_t m_localPlayerId{};
    using Client::Connect;
    using Client::ConnectByIp;
    double m_lastPollTime{};
    Gardner::SteadyTick m_steadyTick{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_sendServerMessageConnection;
    entt::scoped_connection m_settingsChangeConnection;
    entt::scoped_connection m_connectedConnection;
    entt::scoped_connection m_disconnectedConnection;
    std::function<void(UniquePtr<ServerMessage>&)> m_messageHandlers[kServerOpcodeMax];
};
