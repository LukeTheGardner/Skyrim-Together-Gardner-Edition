#pragma once

#include <Gardner/Need.h>
#include <Gardner/Story.h>
#include <Gardner/Stuck.h>
#include <chrono>
#include <optional>

struct World;
struct Actor;
struct TESQuest;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyNpcApart;

/**
 * @brief Knows whom this player's own save still needs, so that a partner's game can't decide what becomes of them.
 */
struct StoryService
{
    StoryService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~StoryService() noexcept = default;

    TP_NOCOPYMOVE(StoryService);

    // Leaves an NPC to this save if the games disagree about whether they live and this save has a reason to insist.
    bool PartWays(entt::entity aEntity, Actor* apActor, bool aDeadThere, uint32_t aStriker = 0) noexcept;
    // Whom this save's quests see as the killer when a player's last blow has landed
    [[nodiscard]] Actor* Killer(entt::entity aEntity, Actor* apActor, uint32_t aStriker) const noexcept;
    // Keeps this player out of it when somebody finds the body of an NPC whom another player has struck down. The victim of a
    // contract that both have can fall without a killer from here on.
    void Disown(entt::entity aEntity, Actor* apActor, uint32_t aStriker) const noexcept;
    // Whether a partner's last blow must not kill an NPC that this game runs
    [[nodiscard]] bool Survives(entt::entity aEntity, Actor* apActor) const noexcept;
    // Whether this save's quest could not count the death of an enemy yet
    [[nodiscard]] bool TooEarly(const Actor* apActor) const noexcept;
    // Whether somebody of this save falls with the party's one even if this player only comes when that is over
    [[nodiscard]] bool FallsLate(Actor* apActor, const FormIdComponent& acForm) const noexcept;
    // For how many milliseconds this player has had the order to kill somebody, see AssignCharacterRequest
    [[nodiscard]] uint64_t HeldFor(const Actor* apActor) const noexcept;
    void FallNow(entt::entity aEntity, Actor* apActor, uint32_t aStriker) const noexcept;
    // Why this save can't leave an NPC to a partner's game right now
    [[nodiscard]] Gardner::Need NeedOf(entt::entity aEntity, Actor* apActor) noexcept;
    // Answers a question from the quest tables about this save. Some ask about whoever speaks.
    [[nodiscard]] int32_t Answer(const Gardner::Story::Check& acCheck, uint32_t aSpeaker = 0) const noexcept;
    // What somebody asks about this player before they say something
    [[nodiscard]] int32_t Trait(const Gardner::Story::Check& acCheck, uint32_t aSpeaker) const noexcept;
    // Whom this player talks to, or has talked to within a while
    [[nodiscard]] uint32_t SpokeWith(uint64_t aNow, uint64_t aWithin) const noexcept { return aNow < m_spokeAt + aWithin ? m_spokeWith : 0; }
    // Whether they have talked to somebody within a while, whoever came after that
    [[nodiscard]] bool SpokeTo(uint32_t aWho, uint64_t aNow, uint64_t aWithin) const noexcept { const auto it = m_spoken.find(aWho); return it != m_spoken.end() && aNow < it->second + aWithin; }
    // Everybody they have talked to within a while, the last one first
    [[nodiscard]] Vector<uint32_t> Spoken(uint64_t aNow, uint64_t aWithin) const noexcept;
    // Nobody goes on speaking while a menu stops the game, so afterwards the last words are as long ago as before.
    void StandStill(uint64_t aFor) noexcept { m_spokeAt += m_spokeAt ? aFor : 0; for (const auto& [who, at] : m_spoken) m_spoken[who] = at + aFor; }
    static constexpr uint32_t kSomebody = 0xFF000000; // stands for everybody whom no save has a place for
    // Whether this player can talk to somebody right now. Whoever has no place in every save has to come over to this game first,
    // if a partner's runs them. The talk then begins by itself.
    [[nodiscard]] bool MayTalk(Actor* apActor) noexcept;
    void Tell(Actor* apActor, const char* apNews) const noexcept;
    // The session has ended, and with it the time of the server. Somebody whom a partner's game ran looks at their plan again soon.
    void RouseLater(uint32_t aFormId) noexcept;

    // For HelpService. The quest whose talk hides all others that somebody could have with this player, and the one that tells them
    // where to be, or zero. If there are several, the game goes by the one with the highest priority.
    [[nodiscard]] Gardner::Stuck::Word TalkOf(const Actor* apActor, uint32_t aQuest) const noexcept;
    [[nodiscard]] uint32_t PlanOf(const Actor* apActor) const noexcept;
    // Whether somebody would fight this player
    [[nodiscard]] bool IsFoe(Actor* apActor) const noexcept;
    // Lets somebody look at their plans once more. Returns whether they could.
    [[nodiscard]] bool LookAgain(Actor* apActor) const noexcept;

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnNpcApart(const NotifyNpcApart& acMessage) noexcept;

private:
    void FindOwnDeaths(uint64_t aNow) noexcept;
    void WatchOrders() noexcept;
    void OpenShutIn() noexcept;
    void FindSent(uint64_t aNow) noexcept;
    [[nodiscard]] uint32_t TaskOf(TESQuest* apQuest, uint16_t aRole) const noexcept;
    void BeginTalk(const UpdateEvent&) noexcept;
    void ReviewNeeds(uint64_t aNow) noexcept;
    uint32_t VictimOf(entt::entity aEntity, Actor* apActor, bool aPaused, uint64_t aNow, uint32_t& aFacing) noexcept;
    void SettlePrivate(entt::entity aEntity, Actor* apActor, uint64_t aNow) noexcept;
    void HoldBack(entt::entity aEntity, Actor* apActor, bool aShared) noexcept;

    World& m_world;
    entt::dispatcher& m_dispatcher;
    TransportService& m_transport;

    uint64_t m_nextCheck{};
    std::chrono::steady_clock::time_point m_nextDoors{};
    uint32_t m_speaker{};
    uint32_t m_spokeWith{};
    uint64_t m_spokeAt{};
    Map<uint32_t, uint64_t> m_spoken{}; // when this player has last talked to each of them
    // Whom this player wants to talk to, and how long they wait for an answer
    uint32_t m_asked{};
    uint64_t m_askedUntil{};
    // Since when this player has been on the quests that ask for a death, by the quest. Nobody can say that of one that a save has
    // brought along. The list outlives a load: an order from before this player died is as old as it was.
    struct Order
    {
        bool Taken{};
        std::optional<std::chrono::steady_clock::time_point> Since{};
    };
    Map<uint32_t, Order> m_orders{};
    std::chrono::steady_clock::time_point m_nextOrders{};
    uint64_t m_ordersOf{};
    // Everybody whom this save's quests tell what to do, and what that is
    Map<uint32_t, Gardner::Errand> m_sent{};
    uint64_t m_nextSent{};
    // What the server knows of this save's needs, and of whom its NPCs attack
    Map<uint32_t, Gardner::Need> m_told{};
    Map<uint32_t, Gardner::Errand> m_toldErrands{};
    Map<uint32_t, uint32_t> m_toldAttacks{};
    Map<uint32_t, uint32_t> m_toldFacing{};
    Set<uint32_t> m_toldAlong{};
    Set<uint32_t> m_toldFights{}; // those of them that this game ran
    uint64_t m_nextReport{};
    struct Released
    {
        uint32_t Id;
        std::chrono::steady_clock::time_point Since;
    };
    Vector<Released> m_released{};
    std::chrono::steady_clock::time_point m_rouseAt{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_talkConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_apartConnection;
};
