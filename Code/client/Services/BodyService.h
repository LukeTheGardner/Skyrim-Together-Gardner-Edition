#pragma once

struct World;
struct TransportService;
struct UpdateEvent;
struct NotifyBodyRest;

/**
 * @brief Tells where the body of an NPC of this player has come to rest.
 */
struct BodyService
{
    BodyService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~BodyService() noexcept = default;

    TP_NOCOPYMOVE(BodyService);

private:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnBodyRest(const NotifyBodyRest& acMessage) noexcept;

    World& m_world;
    TransportService& m_transport;
    uint64_t m_nextLook{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_restConnection;
};
