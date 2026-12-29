#pragma once

#include <Gardner/OpenTakes.h>
#include <Gardner/RecentDrop.h>
#include <Structs/Inventory.h>
#include <unordered_map>
#include <unordered_set>

struct TESObjectREFR;

struct World;
struct TransportService;

struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyObjectInventoryChanges;
struct NotifyInventoryChanges;
struct InventoryChangeEvent;
struct EquipmentChangeEvent;
struct NotifyEquipmentChanges;
struct NotifyInventorySnapshot;
struct NotifyDeathStateChange;
struct Inventory;
struct Actor;

/**
 * @brief Manages inventories of actors and containers.
 *
 * The initial contents of actor inventories are synced through spawn messages through CharacterService
 * @see CharacterService
 * The initial contents of container inventories are synced through the ObjectService
 * @see ObjectService
 * The InventoryService manages any changes to both the current equipment of actors,
 * and the contents of both actor and object inventories.
 */
struct InventoryService
{
    InventoryService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~InventoryService() noexcept = default;

    TP_NOCOPYMOVE(InventoryService);

    /**
     * @brief Check weapon state.
     * @see RunWeaponStateUpdates
     */
    void OnUpdate(const UpdateEvent& acUpdateEvent) noexcept;
    void RememberDrop(uint32_t aHandle, uint32_t aBase) noexcept;
    void RecoverDrop() noexcept;
    void BeginLoot(TESObjectREFR* apSource) noexcept;
    const Gardner::RecentDrop& LatestDrop() const noexcept { return m_drop; }
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    uint64_t NextSequence() noexcept { return ++m_sent; }
    static void QueueGeneratedLoot(World& aWorld, entt::entity aEntity, const Inventory& acTarget, bool aActor) noexcept;
    static void CancelPending(World& aWorld, entt::entity aEntity) noexcept;
    static void RepairOutfit(Actor* apActor, const Inventory* apOwner, uint32_t aReplica = 0) noexcept;
    static bool MaySearch(Actor* apBody, bool aPlayer) noexcept;
    static bool MayOpen(TESObjectREFR* apObject) noexcept;
    // Whether a chest or a body near this player still waits for the loot that the party shares, or lies between two rolls
    [[nodiscard]] bool AwaitsLoot() const noexcept;
    static bool TakeOverBody(World& aWorld, entt::entity aEntity, Actor* apBody) noexcept;
    static void CatchUpBody(World& aWorld, entt::entity aEntity, Actor* apBody, const Inventory& acTaken) noexcept;
    static void BindInventory(World& aWorld, entt::entity aEntity, Actor* apActor, const Inventory& acServers, bool aDisposable, bool aSettled = false) noexcept;
    /**
     * @brief Sends out inventory changes made by the local client.
     */
    void OnInventoryChangeEvent(const InventoryChangeEvent& acEvent) noexcept;
    /**
     * @brief Sends out equipment changes made by the local client.
     */
    void OnEquipmentChangeEvent(const EquipmentChangeEvent& acEvent) noexcept;

    /**
     * @brief Applies inventory changes sent by the server.
     */
    void OnNotifyInventoryChanges(const NotifyInventoryChanges& acMessage) noexcept;
    /**
     * @brief Applies equipment changes sent by the server.
     */
    void OnNotifyEquipmentChanges(const NotifyEquipmentChanges& acMessage) noexcept;
    /**
     * @brief Applies an owner's full inventory to a remote actor.
     */
    void OnNotifyInventorySnapshot(const NotifyInventorySnapshot& acMessage) noexcept;
    void OnNotifyDeath(const NotifyDeathStateChange& acMessage) noexcept;

    /**
     * @brief Applies a full inventory from the server to a remote actor, or to its pending spawn if its 3D isn't loaded yet.
     */
    static void ApplyRemoteInventory(World& aWorld, entt::entity aEntity, const Inventory& acInventory) noexcept;
    /**
     * @brief Applies an equipment change relayed from an actor's owner.
     */
    static void ApplyEquipmentChange(Actor* apActor, const NotifyEquipmentChanges& acMessage) noexcept;

private:
    /**
     * Checks whether local actors their weapon draw states have changed,
     * and if so, send the new states to the server.
     */
    void RunWeaponStateUpdates() noexcept;
    void UpdateAvatarGear() noexcept;
    static void DressAvatar(World& aWorld, entt::entity aEntity) noexcept;
    void SendAvatarGear(Actor* apActor, uint32_t aId, uint32_t aEpoch) noexcept;
    static void RepairWeapons(Actor* apActor, const Inventory& acTarget) noexcept;
    std::optional<Inventory> m_lastGear;
    uint32_t m_gearActor{}, m_gearEpoch{};
    void ProcessGeneratedLoot() noexcept;
    void ProcessOutfits() noexcept;
    void ProcessBodies() noexcept;
    static bool FillBody(World& aWorld, entt::entity aEntity, Actor* apBody) noexcept;
    void ResolvePendingDrop() noexcept;
    void CheckLoot() noexcept;
    Inventory WithoutTakes(uint32_t aServerId, Inventory aList) noexcept;
    bool ReturnTake(entt::entity aEntity, TESObjectREFR* apSource, const NotifyInventoryChanges& acMessage) noexcept;
    struct LootMenu
    {
        Gardner::SessionBoundary::Stamp Session{};
        Gardner::RecentDrop::Clock::time_point Started{}, Closed{};
        entt::entity Entity{entt::null};
        uint32_t Form{}, Server{}, Epoch{}, Cell{};
        bool Opened{};
        Inventory Before{};
        std::unordered_map<GameId, int32_t> Bag; // how many of these this player had already
        std::unordered_set<GameId> Observed;
    };
    std::optional<LootMenu> m_loot;
    Gardner::OpenTakes m_takes;

    World& m_world;
    entt::dispatcher& m_dispatcher;
    TransportService& m_transport;

    bool AcceptSequence(uint64_t aSequence) noexcept
    {
        if (aSequence <= m_seen)
            return false;
        m_seen = aSequence;
        return true;
    }

    Gardner::RecentDrop m_drop;
    // What was dropped before it, and what is just on its way back into the bag
    std::vector<Gardner::RecentDrop> m_earlier;
    Gardner::RecentDrop m_returning;
    Gardner::RecentDrop::Clock::time_point m_returnedAt{};
    int64_t m_carried{};
    int32_t m_pieces{};
    uint64_t m_sent{};
    uint64_t m_seen{};
    entt::scoped_connection m_disconnectConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_inventoryConnection;
    entt::scoped_connection m_equipmentConnection;
    entt::scoped_connection m_inventoryChangeConnection;
    entt::scoped_connection m_equipmentChangeConnection;
    entt::scoped_connection m_inventorySnapshotConnection;
    entt::scoped_connection m_deathConnection;
};
