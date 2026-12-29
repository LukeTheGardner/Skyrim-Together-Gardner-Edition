#pragma once

#include <DateTime.h>
#include <Events/EventDispatcher.h>
#include <Games/Events.h>
#include <Gardner/GameDays.h>

struct ServerTimeSettings;
struct NotifyTimeSkip;
struct TimeSkipRequestEvent;
struct DisconnectedEvent;
struct World;
struct UpdateEvent;
struct TransportService;

/**
 * @brief Handles time sync.
 *
 * The clock of a party replaces the game's own. Alone in a world the game keeps its clock, so waiting, a sentence or a
 * journey takes as long as it does offline, and the server follows.
 */
class CalendarService final : public BSTEventSink<TESActivateEvent>
{
public:
    CalendarService(World&, entt::dispatcher&, TransportService&);

    static bool AllowGameTick() noexcept;
    // Call these before and after every step of the game's own clock.
    static void ReadAge() noexcept;
    static void KeepAge() noexcept;
    // Others live by the same clock. Sleeping and waiting takes all of them.
    static bool IsClockShared() noexcept { return s_gameClockLocked; }

private:
    void OnTimeUpdate(const ServerTimeSettings&) noexcept;
    void OnTimeSkipRequest(const TimeSkipRequestEvent&) noexcept;
    void OnNotifyTimeSkip(const NotifyTimeSkip&) noexcept;
    void HandleUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

    std::string GetNames(const Vector<uint32_t>& acPlayers) const noexcept;
    float GetHoursToSweep() const noexcept;
    void SendGameTime() noexcept;
    void SendTimeSkip(float aHours) noexcept;
    void SetTimeScale(float aScale) noexcept;
    // The game's own clock takes over from here, for good or for a wait.
    void RememberAge() noexcept;

    entt::scoped_connection m_timeUpdateConnection;
    entt::scoped_connection m_timeSkipRequestConnection;
    entt::scoped_connection m_notifyTimeSkipConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;

    // The world's hour with this player's own date.
    DateTime m_onlineTime;
    float m_sweep = 0.f; // hours the shown clock was behind it when it began to turn, negative if ahead
    float m_fadeTimer = 0.f;
    bool m_alone = false;
    bool m_timeSkipPending = false;
    static bool s_gameClockLocked;
    static bool s_timeSkipConfirmed; // the wait menu counts the hours the party has skipped
    static Gardner::GameLead s_lead; // what that clock does not know of the save's age
    static uint64_t s_leadLoad;      // no other save has it

    std::optional<float> m_ownTimeScale; // what this save had before the session
    float m_setTimeScale = 0.f;
    double m_age = 0.; // GameDaysPassed without its rounding
    double m_timeSkipEndDays = 0.; // what it has to be after them
    uint64_t m_lastTick = 0;
    uint64_t m_toldAt = 0;
    uint64_t m_skippedAt = 0;
    uint64_t m_nextReport = 0;
    World& m_world;
    TransportService& m_transport;
};
