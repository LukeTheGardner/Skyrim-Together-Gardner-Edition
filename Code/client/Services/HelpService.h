#pragma once

#include <Games/Primitives.h>
#include <Gardner/SessionBoundary.h>
#include <Gardner/Stuck.h>
#include <chrono>
#include <string>

struct World;
struct Actor;
struct UpdateEvent;

/**
 * @brief Tells a player who asks why somebody whom their quests lead to does nothing, and does the little that is safe about it.
 *
 * It never starts a scene or puts anybody somewhere else. Without being asked it writes into the log, and it ends the few quests that
 * nothing in the game can end any more.
 */
struct HelpService
{
    HelpService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~HelpService() noexcept = default;

    TP_NOCOPYMOVE(HelpService);

    // The player has typed /stuck.
    void Answer() noexcept;
    // The player wants to talk to a partner's one who only stands here for their own.
    void Meet(const Actor* apShown) const noexcept;

private:
    using Clock = std::chrono::steady_clock;

    struct Found
    {
        uint32_t Person{};
        uint16_t Goal{};
        bool Followed{}; // The compass shows a quest that leads to them.
        bool Free{};     // Nothing is in the way of at least one of their goals.
        float Distance{};
        Gardner::Stuck::Sight Sight{};
        Gardner::Stuck::Cause Cause{};
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    // Nothing from before a load or another connection says anything about this save.
    void Forget() noexcept;
    // Everybody whom an open goal leads to, each of them once
    [[nodiscard]] Vector<Found> Find() const noexcept;
    [[nodiscard]] Gardner::Stuck::Sight Look(Actor* apActor, uint32_t aQuest, const Set<uint32_t>& acDoubles) const noexcept;
    [[nodiscard]] std::string Explain(const Found& acFound) const noexcept;
    [[nodiscard]] std::string PartIn(const Gardner::Stuck::Sight& acSight) const noexcept;
    [[nodiscard]] std::string WordsAbout(const Actor* apOwn) const noexcept;
    void Note(const Found& acFound) const noexcept;
    // Whether nothing can end the quest any more, see Tables::Over
    [[nodiscard]] bool IsOver(const Gardner::Stuck::Ended& acEnded) const noexcept;
    void EndWhatIsOver(Clock::time_point aNow) noexcept;
    // The time before that begins anew. What was tried stays tried.
    void WaitAnew() noexcept;

    World& m_world;

    Gardner::SessionBoundary::Stamp m_session{};
    uint32_t m_place{};
    Clock::time_point m_nextLook{}, m_noteAt{};
    // Who has looked at their plans once more, and when it shows whether that has helped
    struct
    {
        uint32_t Person{}, Quest{}, Package{};
        NiPoint3 At{};
        Clock::time_point Until{};
    } m_nudge{};
    Map<uint32_t, Clock::time_point> m_nudged{};
    // Since when a quest could end here, and since when nothing has been in the way of it. Each one is tried once in a loaded save.
    struct Ending
    {
        Clock::time_point Since{}, Quiet{};
        bool Tried{};
    };
    Map<uint32_t, Ending> m_endings{};

    entt::scoped_connection m_updateConnection;
};
