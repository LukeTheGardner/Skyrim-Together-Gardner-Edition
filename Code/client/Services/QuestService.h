#pragma once

#include <World.h>
#include <Gardner/BountySession.h>
#include <filesystem>

struct NotifyQuestUpdate;
struct PartyLeftEvent;
struct UpdateEvent;
struct DisconnectedEvent;
struct TESQuest;

// One loaded character. The server can ask about a watched encounter, never select a quest stage.
class QuestService final
{
public:
    QuestService(World& aWorld, entt::dispatcher& aDispatcher);
    TP_NOCOPYMOVE(QuestService);

    static void SetGameRoot(const std::filesystem::path& acPath, bool aReviewedRuntime) noexcept;
    static void SignalLoad() noexcept;
    static uint64_t LoadGeneration() noexcept;
    void HandleCommand(std::string_view aCommand, uint64_t aLoad) noexcept;

private:
    using Session = Gardner::BountySession;
    void OnLegacyUpdate(const NotifyQuestUpdate&) noexcept;
    void OnBounty(const NotifyBounty& acMessage) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnPartyLeft(const PartyLeftEvent&) noexcept;
    void Send(const Session::Command& acCommand) noexcept;
    void Apply(uint64_t aNow, const Session::Command& acCommand) noexcept;
    void Cancel(Session::Mode aPolicy, bool aNewSave) noexcept;
    void Message(const std::string& acText) noexcept;
    void Status() noexcept;
    [[nodiscard]] bool Enabled() const noexcept;
    [[nodiscard]] bool Ready() const noexcept;
    [[nodiscard]] Session::Observation Observe(Gardner::Bounty aRule, TESQuest*& apQuest) noexcept;

    World& m_world;
    entt::scoped_connection m_legacyConnection;
    entt::scoped_connection m_bountyConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectConnection;
    entt::scoped_connection m_partyLeftConnection;
    bool m_reportedLegacyUpdate{};
    bool m_checkedScripts{};
    bool m_noLooseOverrides{};
    uint64_t m_load{};
    uint64_t m_sequence{};
    uint64_t m_nextUpdate{};
    Session m_session{};
    std::array<Gardner::Reason, Gardner::kRules> m_observations{};
};
