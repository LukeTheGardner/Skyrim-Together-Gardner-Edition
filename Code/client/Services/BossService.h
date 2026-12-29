#pragma once

#include <Gardner/Boss.h>

struct World;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyBossWound;

/**
 * @brief Lets the party fight Harkon and Miraak together although every save has its own.
 *
 * Nobody sees the boss of a partner. What one of them loses, the others lose as well.
 */
struct BossService
{
    BossService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~BossService() noexcept = default;

    TP_NOCOPYMOVE(BossService);

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnBossWound(const NotifyBossWound& acMessage) noexcept;

private:
    struct Fight
    {
        Gardner::BossHealth Health{};
        bool Told{};
    };

    World& m_world;
    entt::dispatcher& m_dispatcher;
    TransportService& m_transport;

    std::array<Fight, std::size(Gardner::kBossFights)> m_fights{};
    uint64_t m_nextLook{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_woundConnection;
};
