#pragma once

#include <optional>
#include <Gardner/Respawn.h>
#include <Gardner/Rescue.h>
#include <Gardner/RecentDrop.h>
#include <map>

struct World;
struct TransportService;

struct UpdateEvent;
struct ConnectedEvent;
struct DisconnectedEvent;
struct ServerSettings;
struct GridCellChangeEvent;
struct CellChangeEvent;
struct PlayerDialogueEvent;
struct PlayerLevelEvent;

struct NotifyPlayerRespawn;
struct NotifyRescue;

/**
 * @brief Handles logic related to the local player.
 */
struct PlayerService
{
    PlayerService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~PlayerService() noexcept = default;

    TP_NOCOPYMOVE(PlayerService);

    void RequestRescue() noexcept;
    // What the screen says beside a downed teammate, and whether the key is theirs
    struct RescuePrompt
    {
        std::string Text;
        bool TakesKey{};
    };
    [[nodiscard]] RescuePrompt OfferRescue(bool aKey) noexcept;
    bool IsRescuing() const noexcept { return m_help.Offer.Target != 0 || m_down.Offer.Target != 0; }

protected:
    void OnUpdate(const UpdateEvent& acEvent) noexcept;
    void OnConnected(const ConnectedEvent& acEvent) noexcept;
    void OnDisconnected(const DisconnectedEvent& acEvent) noexcept;
    void OnServerSettingsReceived(const ServerSettings& acSettings) noexcept;
    void OnNotifyPlayerRespawn(const NotifyPlayerRespawn& acMessage) const noexcept;
    void OnGridCellChangeEvent(const GridCellChangeEvent& acEvent) const noexcept;
    void OnCellChangeEvent(const CellChangeEvent& acEvent) const noexcept;
    void OnPlayerDialogueEvent(const PlayerDialogueEvent& acEvent) const noexcept;
    void OnPlayerLevelEvent(const PlayerLevelEvent& acEvent) const noexcept;

private:
    void SettleWorld() noexcept;
    void ReturnGameSettings() noexcept;
    void RepairEncounters() noexcept;
    void RepairMortality() noexcept;
    void HelpUp(bool aStuck) noexcept;
    /**
     * @brief Run the respawn timer, and if it hits 0, respawn the player.
     */
    void RunRespawnUpdates() noexcept;
    bool LeftToQuest(bool aDown) noexcept;
    void RememberWay() noexcept;
    void GetUp() noexcept;
    void RunPostDeathUpdates() noexcept;
    /**
     * @brief Make sure difficulty doesn't get changed while connected
     */
    void RunDifficultyUpdates() const noexcept;
    void RunLevelUpdates() noexcept;
    void RunBeastFormDetection() noexcept;

    void ToggleDeathSystem(bool aSet) noexcept;

    using RescueClock = std::chrono::steady_clock;
    struct RescueContext
    {
        Gardner::RescueSignal Offer{};
        Gardner::SessionBoundary::Stamp Stamp{};
        // The worldspace outdoors, the cell indoors.
        uint32_t Place{}, Handle{};
        RescueClock::time_point Started{};
    };
    struct DownState : RescueContext
    {
        RescueClock::time_point NextPulse{}, Applied{}, FirstUp{};
        int Seconds{};
        bool Faded{}, Restored{};
    };
    struct HelpState : RescueContext
    {
        uint32_t Potion{};
        RescueClock::time_point Claimed{};
        bool Spent{};
        bool Unsure{}; // the count of the potions does not say whether one is gone
    };
    struct HoldState
    {
        RescueClock::time_point Since{}, NextLook{};
        Gardner::RescueSignal Whom{}; // the fall that the key is held for
        uint32_t Payment{};
        bool Free{};
    };
    DownState m_down{};
    HelpState m_help{};
    HoldState m_hold{};
    std::map<uint32_t, RescueContext> m_rescueOffers;
    uint64_t m_downCycle{}, m_consent{};
    entt::scoped_connection m_rescueConnection;
    bool BeginRescue() noexcept;
    const RescueContext* NearestRescue() noexcept;
    uint32_t RescuePayment() noexcept;
    void UpdateRescue() noexcept;
    void OnRescue(const NotifyRescue&) noexcept;
    bool LocalRescue(const RescueContext& acContext, bool aHelping) const noexcept;
    bool NearRescue(const Gardner::RescueSignal& acData, bool aHelping, uint32_t* apHandle = nullptr, float* apSquared = nullptr) const noexcept;
    bool SendRescue(Gardner::RescueSignal aData, Gardner::RescueAction aAction) noexcept;
    void EndDown(bool aCancel) noexcept;
    void EndHelp(bool aSaved) noexcept;

    World& m_world;
    entt::dispatcher& m_dispatcher;
    TransportService& m_transport;

    std::chrono::steady_clock::time_point m_respawnDeadline;
    int32_t m_serverDifficulty = 6;
    std::optional<int32_t> m_previousDifficulty{};
    std::optional<float> m_previousGreeting{};
    std::optional<float> m_previousKillMove{};
    std::optional<float> m_previousWorldEncounters{};
    std::optional<bool> m_ownEncounters{};
    uint64_t m_lastBeside{}, m_lastLed{};
    uint64_t m_nextWorldCheck{};
    uint64_t m_repairedLoad{};
    uint64_t m_mortalLoad{};
    bool m_essentialLeft{};
    uint32_t m_stuckLooks{};
    bool m_originalEssential{};
    bool m_originalBaseEssential{};
    bool m_originalGodMode{};
    bool m_greetingsMuted{};
    uint16_t m_lastLevel{};
    uint32_t m_lastRace{};
    Gardner::RespawnCycle m_respawn{};
    Gardner::QuestDefeat m_questDefeat{};
    Gardner::RespawnTrail m_trail{};
    std::chrono::steady_clock::time_point m_nextLook{};
    bool m_isDeathSystemEnabled{};
    uint32_t m_hostilityCell{};

    bool m_knockdownStart = false;
    std::chrono::steady_clock::time_point m_knockdownDeadline;

    bool m_godmodeStart = false;
    std::chrono::steady_clock::time_point m_godmodeDeadline;

    uint32_t m_cachedMainSpellId = 0;
    uint32_t m_cachedSecondarySpellId = 0;
    uint32_t m_cachedPowerId = 0;

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_connectedConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_settingsConnection;
    entt::scoped_connection m_notifyRespawnConnection;
    entt::scoped_connection m_gridCellChangeConnection;
    entt::scoped_connection m_cellChangeConnection;
    entt::scoped_connection m_playerDialogueConnection;
    entt::scoped_connection m_playerLevelConnection;
};
