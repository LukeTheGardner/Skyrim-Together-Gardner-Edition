#pragma once

#include <Structs/Tableware.h>
#include <Gardner/Realm.h>
#include <map>
struct RequestTableware;

#include <Events/PacketEvent.h>

struct World;
struct PlayerLeaveCellEvent;
struct ActivateRequest;
struct LockChangeRequest;
struct AssignObjectsRequest;

/**
 * @brief Manages (interactive) objects and relays interactions with said objects.
 */
class ObjectService
{
public:
    ObjectService(World& aWorld, entt::dispatcher& aDispatcher);

    // Drops every chest of a world that nobody of it stands near any more.
    void LeaveRealm(Gardner::Realm aRealm) noexcept;

private:
    void OnPlayerLeaveCellEvent(const PlayerLeaveCellEvent& acEvent) noexcept;
    template <class T> void Retire(T&& aSelect) noexcept;
    void OnAssignObjectsRequest(const PacketEvent<AssignObjectsRequest>&) noexcept;
    void OnActivate(const PacketEvent<ActivateRequest>&) const noexcept;
    void OnWay(const PacketEvent<ActivateRequest>&) const noexcept;
    void OnLockChange(const PacketEvent<LockChangeRequest>&) const noexcept;

    void OnTableware(const PacketEvent<RequestTableware>& acMessage) noexcept;
    std::map<std::pair<uint32_t, uint32_t>, Vector3_NetQuantize> m_dishes;
    entt::scoped_connection m_tablewareConnection;
    World& m_world;

    entt::scoped_connection m_leaveCellConnection;
    entt::scoped_connection m_assignObjectConnection;
    entt::scoped_connection m_activateConnection;
    entt::scoped_connection m_lockChangeConnection;
};
