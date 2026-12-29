#pragma once

#include <Events/PacketEvent.h>
#include <Structs/GroundDrop.h>
#include <chrono>
#include <map>
#include <vector>

struct RequestGroundDrop;

struct World;
struct UpdateEvent;
struct RequestObjectInventoryChanges;
struct RequestInventoryChanges;
struct RequestInventorySnapshot;
struct RequestEquipmentChanges;
struct DrawWeaponRequest;
struct PlayerLeaveCellEvent;

/**
 * @brief Relays inventory/equipment changes and updates the server side state.
 */
class InventoryService
{
public:
    InventoryService(World& aWorld, entt::dispatcher& aDispatcher);
    static bool ShareCommonLoot() noexcept;

    /**
     * @brief Relays inventory changes to other clients and updates server side inventories.
     */
    void OnInventoryChanges(const PacketEvent<RequestInventoryChanges>& acMessage) noexcept;
    /**
     * @brief Replaces an actor's server side inventory with its owner's and relays it to other clients.
     */
    void OnInventorySnapshot(const PacketEvent<RequestInventorySnapshot>& acMessage) noexcept;
    /**
     * @brief Relays equipment changes to other clients and updates server side equipment.
     */
    void OnEquipmentChanges(const PacketEvent<RequestEquipmentChanges>& acMessage) noexcept;
    /**
     * @brief Relays weapon draw changes to other clients and updates server side weapon draw state.
     */
    void OnWeaponDrawnRequest(const PacketEvent<DrawWeaponRequest>& acMessage) noexcept;

private:
    using Clock = std::chrono::steady_clock;
    struct Exchange
    {
        GroundDrop Drop{};
        Clock::time_point Seen{};
        uint64_t Membership{}, ReceiverMembership{};
        uint32_t Receiver{};
    };

    void OnGroundDrop(const PacketEvent<RequestGroundDrop>& acMessage) noexcept;
    void ExpireGroundDrops(const UpdateEvent&) noexcept;
    void CloseDrop(const Exchange& acTrade, bool aSuccess) noexcept;
    std::map<uint32_t, Exchange> m_drops;
    // How the latest handoffs have ended that somebody had claimed
    std::vector<Exchange> m_ended;
    entt::scoped_connection m_groundConnection, m_expiryConnection;

    World& m_world;
    uint64_t m_nextSequence{};

    entt::scoped_connection m_inventoryChangeConnection;
    entt::scoped_connection m_inventorySnapshotConnection;
    entt::scoped_connection m_equipmentChangeConnection;
    entt::scoped_connection m_drawWeaponConnection;
};
