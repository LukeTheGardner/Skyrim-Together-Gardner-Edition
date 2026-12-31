#pragma once

#include <Gardner/MissionSync.h>
#include <Gardner/SessionBoundary.h>
#include <string>
#include <string_view>
#include <set>

struct World;
struct TransportService;
struct UpdateEvent;
struct NotifyMissionSync;
struct NotifyMissionRecall;
struct TESQuest;

// Observes each save independently. This service cannot call a quest setter.
// The only consumer of the narrow catch-up predicate is an already legal
// StepService dialogue offer, at the local NPC, with matching history.
struct MissionService
{
    MissionService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    TP_NOCOPYMOVE(MissionService);

    void Command(std::string_view aText) noexcept;
    void Expect(uint32_t aPlayer, uint64_t aToken, uint32_t aQuest, uint16_t aStage, uint64_t aNow) noexcept;
    [[nodiscard]] bool Hint() const noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    void Roster(std::span<const uint32_t> aMembers) noexcept;
    void OnPeer(const NotifyMissionSync& acMessage) noexcept;
    void OnRecall(const NotifyMissionRecall& acMessage) noexcept;
    [[nodiscard]] bool StillMissing(uint32_t aPlayer, uint64_t aToken, uint32_t aQuest, uint16_t aStage, uint64_t aNow) const noexcept;
    [[nodiscard]] uint64_t Token(uint32_t aPlayer) const noexcept;
    [[nodiscard]] bool CanMatch(uint32_t aPlayer, uint64_t aToken) const noexcept
    {
        return m_mode == Mode::Auto && aToken && Token(aPlayer) == aToken;
    }
    [[nodiscard]] bool MatchesOffer(uint32_t aPlayer, uint64_t aToken, uint32_t aQuest, uint16_t aStage,
                                    uint32_t aBase, std::span<const uint16_t> aBefore, uint64_t aNow) const noexcept;
    [[nodiscard]] bool WarnTravel(uint32_t aTarget, uint32_t aCell, uint32_t aWorld, float aX, float aY) noexcept;

private:
    enum class Mode : uint8_t { Off, Watch, Auto };
    using State = Gardner::Missions::State;
    using Sample = Gardner::Missions::Sample;
    using Difference = Gardner::Missions::Difference;
    struct Run
    {
        uint32_t Number{};
        bool Accepted{}, Ended{};
    };
    struct Partner
    {
        Gardner::Missions::Peer View{};
        uint64_t Token{};
    };
    struct Gap
    {
        Difference Kind{Difference::None};
        uint64_t Since{};
        bool Told{};
        uint64_t NextRequest{};
        uint32_t LastCell{};
        uint16_t Requested{};
        State Mine{}, Theirs{}; // as the log has them
    };
    using GapKey = std::pair<uint32_t, uint32_t>;
    struct Request
    {
        uint64_t Token{}, Nonce{}, At{};
        uint32_t Player{}, Quest{};
        uint16_t Stage{};
    };
    enum class Result : uint8_t { Pending, Observed, Unconfirmed };
    struct Receipt
    {
        uint64_t At{};
        Result Outcome{};
        State Expected{};
    };
    // A journey that was held once. The friend may walk on and a page may get lost before the second click.
    enum class Warned : uint8_t { None, Job, Village };
    struct Journey
    {
        uint64_t Until{};
        uint32_t Player{};
        Warned About{};
    };

    void Reset() noexcept;
    void CheckReceipts(uint64_t aNow) noexcept;
    [[nodiscard]] std::string LocalHint(uint32_t aQuest) const noexcept;
    void CheckLocal(uint64_t aNow, bool aQuiet) noexcept;
    void Publish(uint64_t aNow) noexcept;
    void CompareAll(uint64_t aNow, bool aQuiet) noexcept;
    void AskForRecord(Gap& aGap, uint32_t aPlayer, uint32_t aQuest, uint16_t aStage, uint64_t aNow) noexcept;
    void Status(std::string_view aId) noexcept;
    [[nodiscard]] bool Active() const noexcept;
    struct Readers
    {
        const void *Runs{}, *Displayed{}, *Done{}, *Failed{};
    };
    [[nodiscard]] Readers Functions() const noexcept;
    [[nodiscard]] bool Observe(TESQuest* apQuest, State& aState, bool aBusy, const Readers& acReaders) const noexcept;
    [[nodiscard]] std::string Describe(uint32_t aPlayer, uint32_t aQuest, Difference aKind) const noexcept;
    void Tell(const std::string& acLine) const noexcept;
    [[nodiscard]] bool HeardLately(uint32_t aQuest, Difference aKind, uint64_t aNow) const noexcept;

    World& m_world;
    TransportService& m_transport;
    Mode m_mode{Mode::Auto};
    Gardner::SessionBoundary::Stamp m_session{};
    uint64_t m_member{}, m_epoch{}, m_sequence{}, m_next{}, m_tokens{}, m_lastNotice{}, m_previous{};
    Gardner::Missions::Schedule m_schedule{};
    std::array<Run, Gardner::Missions::kCount> m_runs{};
    uint64_t m_lastMetrics{}, m_totalMicros{}, m_sweeps{}, m_peakMicros{};
    std::map<uint32_t, Sample> m_mine;
    std::map<uint32_t, Partner> m_peers;
    std::map<GapKey, Gap> m_gaps;
    std::map<std::pair<uint32_t, uint16_t>, Receipt> m_receipts;
    Journey m_journey{};
    Request m_request{};
    uint64_t m_nonce{}, m_nextRequest{}, m_bedroomSince{}, m_jobSince{};
    bool m_bedroomTold{}, m_jobTold{};
    // When the player has last heard which hint. It outlives a load and a gap in the line, or the same words would come again and again.
    std::map<std::pair<uint32_t, Difference>, uint64_t> m_heard;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_syncConnection;
    entt::scoped_connection m_recallConnection;
};
