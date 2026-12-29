#pragma once

#include <Events/PacketEvent.h>
#include <Gardner/PartyMap.h>
#include <unordered_map>

struct World;
struct Player;
struct RequestSetWaypoint;
struct RequestRemoveWaypoint;
struct UpdateEvent;

struct MapService
{
    MapService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    TP_NOCOPYMOVE(MapService);

private:
    struct Entry
    {
        Gardner::PartyMap::Publication Published{};
        uint32_t PlayerId{}, Slot{};
        uint64_t NextRefresh{};
    };
    Entry* Resolve(Player* player, uint64_t membership) noexcept;
    void Publish(Player* recipient, bool reliable) noexcept;
    void RefreshParty(Player* player) noexcept;
    void OnSetWaypointRequest(const PacketEvent<RequestSetWaypoint>& event) noexcept;
    void OnRemoveWaypointRequest(const PacketEvent<RequestRemoveWaypoint>& event) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;

    World& m_world;
    std::unordered_map<uint64_t, Entry> m_entries;
    uint64_t m_sequence{};
    entt::scoped_connection m_set, m_remove, m_update;
};
