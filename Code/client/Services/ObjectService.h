#pragma once

#include <chrono>
#include <map>
#include <Gardner/SessionBoundary.h>
#include <Messages/NotifyActivate.h>
#include <Structs/Inventory.h>
#include <Structs/Tableware.h>

struct TESObjectREFR;
struct NotifyTableware;
struct UpdateEvent;
namespace Gardner
{
struct Touched;
}

#include <Events/EventDispatcher.h>
#include <Games/Events.h>

struct ServerTimeSettings;
struct DisconnectedEvent;
struct World;
struct ActivateEvent;
struct TransportService;
struct LockChangeEvent;
struct NotifyLockChange;
struct CellChangeEvent;
struct WorldChangedEvent;
struct AssignObjectsResponse;

/**
 * @brief Handles objects in the environment.
 */
class ObjectService final : public BSTEventSink<TESActivateEvent>
{
public:
    ObjectService(World&, entt::dispatcher&, TransportService&);

    // How this game sees an object at the moment, for the rule about activations that a partner's game repeats
    static Gardner::Touched Look(TESObjectREFR* apObject) noexcept;
    // Whether a gate, a bridge, a picture or blades let people through, in the numbers of a door, or 0 if this game can't say
    static uint8_t LookAtGate(const TESObjectREFR* apGate, uint8_t aScript, const char** apWhyNot = nullptr) noexcept;
    // Whether a menu has stopped this game. No script runs then and nothing moves, so whatever is used for a friend would only pile
    // up and shut again what it has opened.
    static bool StandsStill() noexcept;

private:
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnCellChange(const CellChangeEvent&) noexcept;
    void OnWorldChanged(const WorldChangedEvent&) noexcept;
    void ForgetBindings() noexcept;
    void DiscoverObjects(bool aRetry) noexcept;
    void RetryDiscovery() noexcept;
    void RetryTreasure(TESObjectREFR* apOpening = nullptr) noexcept;
    bool CatchUpTreasure(TESObjectREFR* apChest, const Inventory& acCurrent, const Inventory& acRemote) noexcept;
    std::chrono::steady_clock::time_point m_treasureAt{};
    Gardner::SessionBoundary::Stamp m_scanSession{};
    std::chrono::steady_clock::time_point m_scanAt{};
    uint32_t m_scanCell{};
    uint8_t m_scansLeft{};
    void OnAssignObjectsResponse(const AssignObjectsResponse&) noexcept;
    void OnActivate(const ActivateEvent&) noexcept;
    void OnActivateNotify(const NotifyActivate&) noexcept;
    bool Repeat(const NotifyActivate&) noexcept;
    void RepeatWaiting(const UpdateEvent&) noexcept;
    void OnLockChange(const LockChangeEvent&) noexcept;
    void OnLockChangeNotify(const NotifyLockChange&) noexcept;

    BSTEventResult OnEvent(const TESActivateEvent*, const EventDispatcher<TESActivateEvent>*) override;

    entt::entity CreateObjectEntity(const uint32_t acFormId, const uint32_t acServerId) noexcept;

    struct RestingObject
    {
        glm::vec3 Last{}, Published{};
        uint32_t Rest{};
        bool Shared{};
    };
    void OnTableware(const NotifyTableware& acMessage) noexcept;
    void WatchTableware(const UpdateEvent&) noexcept;
    std::map<uint32_t, RestingObject> m_dishes;
    entt::scoped_connection m_tablewareConnection, m_watchConnection;
    std::chrono::steady_clock::time_point m_watchAt{};
    Gardner::SessionBoundary::Stamp m_tableSession{};
    uint64_t m_membership{};

    // What a linked chest held when this player left its cell. Void after a load, a disconnect or a change of worlds.
    struct SeenTreasure
    {
        Gardner::SessionBoundary::Stamp Session{};
        Inventory Ordinary{};
    };
    std::map<uint32_t, SeenTreasure> m_seenTreasure;

    // What partners have used while this game stood still, by what it moves, and where and with whom this player was
    struct Used
    {
        NotifyActivate Message{};
        uint32_t Cell{};
        uint64_t Membership{};
        Gardner::SessionBoundary::Stamp Session{};
    };
    std::map<uint32_t, Used> m_waiting;
    entt::scoped_connection m_waitingConnection;

    World& m_world;
    TransportService& m_transport;

    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_cellChangeConnection;
    entt::scoped_connection m_worldChangedConnection;
    entt::scoped_connection m_onActivateConnection;
    entt::scoped_connection m_activateConnection;
    entt::scoped_connection m_lockChangeConnection;
    entt::scoped_connection m_lockChangeNotifyConnection;
    entt::scoped_connection m_assignObjectConnection;
};
