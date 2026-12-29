#pragma once

#include <Events/PacketEvent.h>
#include <DateTime.h>
#include <Gardner/Clock.h>
#include <Gardner/Realm.h>
#include <Structs/GameId.h>
#include <map>

struct World;
struct UpdateEvent;
struct PlayerJoinEvent;
struct RequestPlayerTimeUpdate;
struct RequestTimeSkip;
struct Player;

/**
 * @brief Manages time and date of every world.
 *
 * The players of a party share one clock. Whoever is alone in their world keeps the clock of their own game, and the
 * one here follows it.
 */
class CalendarService
{
public:
    CalendarService(World& aWorld, entt::dispatcher& aDispatcher);

    // we use these types for SOL
    // this is done this way because SOL
    // provides direct support for these
    using TTime = std::pair<int, int>;

    // Counts for every world unless one is given.
    bool SetTime(int aHour, int aMinutes, float aScale, std::optional<Gardner::Realm> aRealm = std::nullopt) noexcept;
    bool SetDate(int aDay, int aMonth, float aYear) noexcept;

    // returns hours, minutes
    static TTime GetRealTime() noexcept;

    // The speed of time in a new world.
    float GetTimeScale() const noexcept { return m_timeScale; }
    bool SetTimeScale(float aScale) noexcept;

    // Whoever founds a party or leaves one takes the time along. Whoever comes to others lives by theirs.
    void ChangeRealm(Gardner::Realm aFrom, Gardner::Realm aTo) noexcept;

    // The hours that have really gone by in a world. Its date can also jump, to that of a guest.
    double GetHoursPassed(Gardner::Realm aRealm) const noexcept;

private:
    struct Clock
    {
        DateTime Time;
        // Whether several players live by it, as they were told last.
        bool Shared{};
        uint64_t ToldAt{};
        bool Changed{true};
        Gardner::WaitVote Told{};
        // Whom the others were told to wait for
        Vector<uint32_t> Missing{};
        double Passed{};
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnPlayerJoin(const PlayerJoinEvent&) noexcept;
    void OnPlayerTimeUpdate(const PacketEvent<RequestPlayerTimeUpdate>&) noexcept;
    void OnTimeSkipRequest(const PacketEvent<RequestTimeSkip>&) noexcept;
    void UpdateTimeSkip(Clock& aClock, const Vector<Player*>& acPlayers) noexcept;
    void Enter(Gardner::Realm aRealm, const Clock& acOwn) noexcept;

    std::map<Gardner::Realm, Clock> m_clocks;
    uint64_t m_lastTick = 0;
    float m_timeScale = 20.f;

    World& m_world;

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_joinConnection;
    entt::scoped_connection m_playerTimeConnection;
    entt::scoped_connection m_timeSkipConnection;
};
