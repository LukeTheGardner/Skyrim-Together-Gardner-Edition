#pragma once

#include <Gardner/Story.h>
#include <span>

struct World;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyQuestStep;
struct TESQuest;

/**
 * @brief Lets a quest step that one member of the party takes in a talk count for the others who are there.
 *
 * Every save keeps its own quests. This player's quest goes on only if it has come to the same point here, and this player
 * could have said the same line right now, to somebody who is there in their own game too. They also get what the line
 * gives. Choices, oaths and a price that hurts need their yes. What was only made for a quest is handed over like that. The table leaves out what only works for the speaker.
 */
struct StepService
{
    StepService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~StepService() noexcept = default;

    TP_NOCOPYMOVE(StepService);

    // The quests of the table that this player is on right now, and the stage that each has reached. Only for private notes.
    [[nodiscard]] Vector<std::pair<uint32_t, uint16_t>> Current() const noexcept;
    // The steps of others that still wait here. Only for private notes.
    [[nodiscard]] Vector<std::pair<uint32_t, uint16_t>> Waiting() const noexcept;

    // What the journal calls a quest that this player has taken on, or nothing if it is not in there or its name can't be told
    [[nodiscard]] const char* NameInJournal(uint32_t aQuest) const noexcept;
    // The newest open goal of such a quest, or nothing
    [[nodiscard]] const char* GoalInJournal(uint32_t aQuest) const noexcept;

    // Whether the steps of others count here. A player may want to have every talk themselves.
    void Toggle() noexcept;
    [[nodiscard]] bool IsOff() const noexcept { return m_off; }
    // Whether they also count if this player was somewhere else. They wait until this player has come as far or the game ends.
    void ToggleAnywhere() noexcept;
    [[nodiscard]] bool IsAnywhere() const noexcept { return m_anywhere; }

    // The player says yes to what a companion has just done. Returns whether there was such a question.
    bool Accept() noexcept;
    [[nodiscard]] bool Asks() const noexcept { return m_question != 0; }
    [[nodiscard]] bool WasInvited(uint32_t aQuest) const noexcept { return m_invited.contains(aQuest); }

    // This player has been told already how to go on in a quest that a companion has begun.
    // The same talk can begin another one, and one word about it is enough.
    void Invited(uint32_t aQuest, uint32_t aSpeaker, const String& acPlayer) noexcept;

    // A step was taken over, and what comes with it is still due. A save from now would lack that for ever.
    [[nodiscard]] bool Owes() const noexcept { return !m_taken.empty(); }

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnQuestStep(const NotifyQuestStep& acMessage) noexcept;
    void Roster(std::span<const uint32_t> aMembers) noexcept;
    [[nodiscard]] bool CanRecall(uint32_t aPlayer, uint32_t aQuest, uint16_t aStage) const noexcept;
    [[nodiscard]] bool Recall(const NotifyQuestStep& acMessage, uint64_t aToken) noexcept;

private:
    using Stages = Vector<uint16_t>;

    // A quest with steps that runs here, as it was at the last look
    struct Seen
    {
        Stages Done{};
        bool Accepted{};
        Vector<std::pair<uint16_t, uint32_t>> Speakers{}; // whoever had a role that its lines ask for
    };

    // A step of somebody else that waits until this player's own game is ready for it. Stage 0 only waits to see whether
    // this player accepts the quest as well.
    struct Offer
    {
        uint32_t Quest{};
        uint16_t Stage{};
        uint32_t Speaker{};
        String Player{}; // by name, because a number is only good for one connection
        uint32_t Looks{};
        uint32_t Talk{};  // The steps that came together have the same number.
        Vector<uint32_t> Goals{}; // where the quest leads the companion
        bool Anywhere{};  // It counts wherever this player is.
        uint32_t Tries{};
        uint32_t Seen{};  // how often it has been looked at
        Stages Before{}, Since{};
        bool Met{}; // This player has talked to the same person or was asked before, and did not accept the quest.
        bool Far{}; // They were too far away to hear it.
        uint32_t Id{}; // The companion's number, as long as it is good. The name is for whoever comes back under another one.
        uint32_t Round{}; // how often the companion's quest had begun anew by then
        bool Next{}; // The companion has taken the same job on once more, and it waits until this player's last one is over.
        bool Past{}; // It was said when the quest was over here. It only counts in an older save.
        bool Again{}; // So far only the server has repeated it.
        bool Ready{}; // This player's own quest has come as far.
        uint32_t Gone{}; // how many looks the companion has been out of the party for
        bool OnTheWay{}; // It was said while this player was still behind the door.
        bool Kept{}; // It was said too far away or too early for this player. It waits like one that counts anywhere, until they stand beside the same person.
        uint64_t SyncToken{}, SyncWait{};
        bool Matched{};
        uint64_t RecallUntil{}; // a recovered offer is always one question with its own expiry
    };

    // A step that was taken over and that the quest may not show yet
    struct Taken
    {
        Offer Step{};
        const Gardner::Story::Way* pWay{};
        std::chrono::steady_clock::time_point At{}; // The server's time ends with the connection.
        // Who had the roles that the line's gains name. The quest may be over when they are handed out.
        Vector<uint32_t> Roles{};
        Vector<int64_t> Carried{}; // how much of each gain this player had before their own words
        Vector<int64_t> Last{}; // and at the last look
        // When this player has last talked to the same person since. Their own words may have brought it as well.
        std::optional<std::chrono::steady_clock::time_point> Own{};
        uint32_t Shown{}; // which of the gains the bag has shown since then, one bit for each
        uint32_t Alone{}; // which of them it has shown so clearly that they count without the others
        bool Had{}; // This player had accepted the quest before.
    };

    // When this player was last asked about a step, and what they said to it
    enum class Reply : uint8_t
    {
        kNone, // The question ended before its time, because somebody has loaded a save or said it once more.
        kNo,
        kYes,
    };
    struct Asked
    {
        uint64_t At{};
        Reply Got{};
        bool Elsewhere{}; // It said that this player's own quest leads somewhere else.
        bool Passed{};    // This player has walked on without an answer before.
        uint64_t RetryToken{};
        uint32_t RetrySpeaker{};
        uint16_t RetryStage{}; // Ordinary non-choice steps share a question key.
        bool Retried{};
    };

    // Which of a companion's rounds belongs to which of this player's own
    struct Shared
    {
        uint32_t Round{};
        uint32_t Own{};
    };

    void Forget() noexcept;
    void Join(uint64_t aMembership) noexcept;
    [[nodiscard]] bool IsFrom(const Offer& acOffer, uint32_t aMember, const String& acName) const noexcept;
    [[nodiscard]] bool InParty(const Offer& acOffer) const noexcept;
    [[nodiscard]] uint32_t TellerOf(const Offer& acOffer) const noexcept;
    [[nodiscard]] bool Keeps(uint32_t aQuest, uint32_t aRound) const noexcept;
    [[nodiscard]] bool IsThere(const Offer& acOffer) const noexcept;
    [[nodiscard]] bool IsReady() const noexcept;
    [[nodiscard]] bool IsArriving() const noexcept;
    [[nodiscard]] static uint64_t DecisionOf(const Offer& acOffer) noexcept;
    [[nodiscard]] static uint64_t DecisionOf(uint32_t aTalk, const Gardner::Story::Step* apStep) noexcept;
    void Decided(uint64_t aDecision) noexcept;
    [[nodiscard]] bool SpokeTo(uint32_t aSpeaker, uint64_t aNow, uint64_t aWithin) const noexcept;
    [[nodiscard]] uint32_t SpeakerOf(uint32_t aQuest, const Vector<uint16_t>& acStages, const Vector<uint32_t>& acSpoken, const Seen* apBefore, bool aSure = false) const noexcept;
    [[nodiscard]] Vector<std::pair<uint16_t, uint32_t>> SpeakersOf(TESQuest* apQuest) const noexcept;
    void Tell(uint64_t aNow, bool aFresh) noexcept;
    bool Follow(uint64_t aNow) noexcept;
    void Settle(uint64_t aNow) noexcept;
    void Welcome(uint64_t aNow) noexcept;
    void Wait(Offer aOffer) noexcept;
    [[nodiscard]] int32_t Answer(const Offer& acOffer, const Gardner::Story::Check& acCheck) const noexcept;
    [[nodiscard]] Gardner::Story::Verdict Weigh(const Offer& acOffer, TESQuest* apQuest, const Gardner::Story::Way** apWay = nullptr) const noexcept;
    [[nodiscard]] std::string Reason(const Offer& acOffer, TESQuest* apQuest) const noexcept;
    [[nodiscard]] bool Came(Taken& aTaken) const noexcept;
    [[nodiscard]] bool CanReceive(const Gardner::Story::Way& acWay) const noexcept;
    void Receive(const Taken& acTaken, uint32_t aCame) const noexcept;
    [[nodiscard]] Vector<uint32_t> GoalsOf(TESQuest* apQuest) const noexcept;
    [[nodiscard]] bool LeadsElsewhere(const Offer& acOffer, TESQuest* apQuest) const noexcept;
    [[nodiscard]] const Gardner::Story::Step* NeedsYes(const Offer& acOffer, TESQuest* apQuest) const noexcept;
    [[nodiscard]] bool Runs(uint32_t aQuest) const noexcept;
    [[nodiscard]] bool Accepted(TESQuest* apQuest) const noexcept;
    [[nodiscard]] bool Behind(const Offer& acOffer, TESQuest* apQuest) const noexcept;
    void Remind(const Offer& acOffer, TESQuest* apQuest) noexcept;
    void Announce(const String& acName, TESQuest* apQuest, uint64_t aNow) noexcept;
    [[nodiscard]] bool Agreed(const Offer& acOffer, TESQuest* apQuest, uint64_t aNow) noexcept;
    [[nodiscard]] const Asked* Rests(const Offer& acOffer, const Gardner::Story::Step& acStep, uint64_t aNow) const noexcept;
    void Close(uint32_t aQuest) noexcept;

    World& m_world;
    TransportService& m_transport;

    Map<uint32_t, Seen> m_seen{};
    Map<uint32_t, uint32_t> m_rounds{}; // how often each quest has ended here after it was accepted, since a save was loaded
    Map<uint32_t, Map<String, Shared>> m_shared{}; // the last job of each quest that a companion has spoken for, by name
    Vector<Offer> m_offers{};
    Vector<Taken> m_taken{};
    // The party that the offers come from, and the number of its last talk
    uint64_t m_offered{};
    uint64_t m_caughtUp{}; // the party that this player has asked for what it had told before
    Vector<uint32_t> m_around{}; // and its members since then
    uint32_t m_talks{};
    // The quests that somebody else has accepted, the decision that this player is asked about right now, and those they have said yes to
    Set<uint32_t> m_theirs{};
    uint64_t m_question{};
    uint64_t m_questionAt{};
    Set<uint64_t> m_agreed{};
    Set<uint32_t> m_catchingUp{}; // the quests in which they have said yes to everything that was said without them
    // Quests that somebody has taken on for this player and that are not in the journal yet, with their name and where theirs lead,
    // and all of them
    struct Joining
    {
        String Player{};
        Vector<uint32_t> Goals{};
        uint64_t At{};
    };
    Map<uint32_t, Joining> m_joining{};
    Set<uint32_t> m_joined{};
    // When this player was last told that somebody spoke for them and was last asked about a step, which quests they were
    // told to accept in a talk, and in which ones they know that they are behind
    Map<uint32_t, uint64_t> m_told{};
    Map<uint64_t, Asked> m_asked{};
    Set<uint32_t> m_refused{}; // the quests that this player was asked to take on and did not
    Set<uint32_t> m_invited{}, m_behind{};
    struct
    {
        uint32_t Speaker{};
        String Player{};
        uint64_t At{};
    } m_invitation{};
    uint64_t m_nextLook{};
    Vector<std::pair<uint32_t, uint16_t>> m_heard{}; // steps that wait for the end of what a scene says
    uint64_t m_tick{}; // the last update by both clocks
    std::chrono::steady_clock::time_point m_time{};
    uint64_t m_membership{};
    // Where this player was at the last look, and whether a door or a journey came after it
    uint32_t m_place{};
    bool m_late{};
    uint64_t m_arrivedAt{}; // when this player was first seen on the other side
    uint64_t m_backAt{}; // when somebody was last seen joining the party or coming back to it
    uint64_t m_load{};
    bool m_hasLoaded{}; // in this session
    bool m_loaded{}; // The party has not heard yet where the quests of the loaded save stand.
    bool m_off{};
    bool m_anywhere{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_stepConnection;
};
