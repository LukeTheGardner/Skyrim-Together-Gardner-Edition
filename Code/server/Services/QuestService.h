#pragma once

#include <Events/PacketEvent.h>
#include <Services/BountyLedger.h>
#include <Gardner/Combat.h>

struct World;
struct RequestQuestUpdate;
struct RequestBounty;
struct RequestQuestStep;
struct RequestEarlierSteps;
struct RequestOwnWords;
struct RequestMissionSync;
struct RequestMissionRecall;
namespace Gardner { struct QuestStep; }
struct RequestBossWound;
struct UpdateEvent;

// Party membership is never a journal or proof that a player earned a stage. Whoever is there learns what a member's quest
// did, and their own game decides whether that counts in their save.
class QuestService
{
public:
    QuestService(World& aWorld, entt::dispatcher& aDispatcher);
    TP_NOCOPYMOVE(QuestService);

    void OnImpact(uint32_t aActor, const Gardner::Impact& acImpact) noexcept;
    void OnDeath(uint32_t aActor, uint32_t aEpoch) noexcept;
    void Depart(Player* apPlayer, bool aDisconnected) noexcept;
    Gardner::BountyLedger::Counts GetCounts(uint32_t aPlayer) const noexcept;

private:
    void OnLegacyUpdate(const PacketEvent<RequestQuestUpdate>&) noexcept;
    void OnBounty(const PacketEvent<RequestBounty>& acEvent) noexcept;
    void OnQuestStep(const PacketEvent<RequestQuestStep>& acEvent) noexcept;
    void OnEarlierSteps(const PacketEvent<RequestEarlierSteps>& acEvent) noexcept;
    void OnOwnWords(const PacketEvent<RequestOwnWords>& acEvent) const noexcept;
    void OnMissionSync(const PacketEvent<RequestMissionSync>& acEvent) noexcept;
    void RecordStep(Player* apPlayer, const Gardner::QuestStep& acStep) noexcept;
    void OnMissionRecall(const PacketEvent<RequestMissionRecall>& acEvent) noexcept;
    void OnBossWound(const PacketEvent<RequestBossWound>& acEvent) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    Gardner::Reason Validate(Player* apPlayer, const Gardner::Attempt& acClaim, bool aDead, uint64_t aNow) noexcept;

    Gardner::Reason CheckEncounter(const Gardner::BountyLedger::Watch& acWatch, const Gardner::Impact& acImpact,
                                    bool aDead, uint64_t aNow) noexcept;

    World& m_world;
    Gardner::BountyLedger m_ledger;
    // Only rate and replay counters survive dispatch. Never cache another player's journal.
    struct Stream
    {
        uint64_t Membership{}, Epoch{}, Sequence{}, Observed{}, Window{};
        uint64_t RecallAt{}, Nonce{};
        size_t Pages{}, Bytes{};
    };
    TiltedPhoques::Map<uint32_t, Stream> m_missions;
    entt::scoped_connection m_legacyConnection;
    entt::scoped_connection m_bountyConnection;
    entt::scoped_connection m_stepConnection;
    entt::scoped_connection m_earlierConnection;
    entt::scoped_connection m_wordsConnection;
    entt::scoped_connection m_missionConnection;
    entt::scoped_connection m_recallConnection;
    entt::scoped_connection m_woundConnection;
    entt::scoped_connection m_updateConnection;
    uint64_t m_nextUpdate{};
    bool m_reportedLegacyUpdate{};
};
