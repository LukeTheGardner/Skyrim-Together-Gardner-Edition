#pragma once

#include <Gardner/Playtest.h>
#include <mutex>

struct World;
struct NotifyActorValueChanges;
struct NotifyDeathStateChange;
struct NotifyHealthChangeBroadcast;
struct NotifyInventoryChanges;
struct NotifyOwnershipTransfer;
struct NotifyTeleport;
struct CharacterSpawnRequest;
struct HitEvent;

// Only the lab host creates this service. The game thread owns snapshots
// and the file. The window and draw callbacks share only editor state.
struct PlaytestService
{
    PlaytestService(World& aWorld, entt::dispatcher& aDispatcher);
    ~PlaytestService() noexcept;
    TP_NOCOPYMOVE(PlaytestService);

    static void Install(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    static bool Writing() noexcept;
    static bool Handle(HWND aWindow, UINT aMessage, WPARAM aKey, LPARAM aParam) noexcept;
    static void Update() noexcept;

private:
    enum class Finish { None, Save, Skip };
    struct Prompt
    {
        Gardner::Playtest::Editor Edit;
        Gardner::SessionBoundary::Stamp Session;
        SYSTEMTIME Time{};
        uint64_t Tick{}, DoneAt{};
        uint32_t Id{};
        Finish Done{};
        bool Pending{}, Saved{}, Private{};
    };

    static bool Start() noexcept;
    bool Ready() const noexcept;
    void Tick() noexcept;
    void Draw() noexcept;
    void End(const char* apResult) noexcept;
    bool Append(std::string aRecord) noexcept;
    bool Snapshot(const Prompt& acPrompt) noexcept;

    void Record(const char* apKind, uint32_t aServer, uint32_t aEpoch = 0, uint32_t aRelated = 0, float aValue = 0.f) noexcept;
    void OnPosture(const NotifyActorValueChanges&) noexcept;
    void OnDeath(const NotifyDeathStateChange&) noexcept;
    void OnImpact(const NotifyHealthChangeBroadcast&) noexcept;
    void OnInventory(const NotifyInventoryChanges&) noexcept;
    void OnTransfer(const NotifyOwnershipTransfer&) noexcept;
    void OnTeleport(const NotifyTeleport&) noexcept;
    void OnSpawn(const CharacterSpawnRequest&) noexcept;
    void OnHit(const HitEvent&) noexcept;

    World& m_world;
    Gardner::Playtest::Recent m_recent;
    std::mutex m_lock;
    Prompt m_prompt{};
    uint64_t m_lastDraw{}, m_readyAt{}, m_toastUntil{};
    bool m_blockHeld{true};
    uint32_t m_serial{};
    std::string m_toast, m_stem;
    HANDLE m_file{INVALID_HANDLE_VALUE};
    bool m_failed{};
    entt::scoped_connection m_draw, m_posture, m_death, m_impact, m_inventory, m_transfer, m_teleport, m_spawn, m_hit;
};
