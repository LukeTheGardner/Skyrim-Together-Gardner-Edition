#include <Services/CalendarService.h>

#include <Events/DisconnectedEvent.h>
#include <Events/TimeSkipRequestEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyTimeSkip.h>
#include <Messages/RequestPlayerTimeUpdate.h>
#include <Messages/RequestTimeSkip.h>
#include <Messages/ServerTimeSettings.h>
#include <World.h>

#include <Forms/TESObjectCELL.h>
#include <Interface/Menus/SleepWaitMenu.h>
#include <Services/OverlayService.h>
#include <Services/PartyService.h>
#include <PlayerCharacter.h>
#include <TimeManager.h>
#include <Gardner/Clock.h>
#include <Gardner/SessionBoundary.h>

constexpr float kTransitionSpeed = 5.f;
constexpr uint64_t kReportInterval = 1000;

bool CalendarService::s_gameClockLocked = false;
bool CalendarService::s_timeSkipConfirmed = false;
Gardner::GameLead CalendarService::s_lead{};
uint64_t CalendarService::s_leadLoad = 0;

static TimeModel GetGameTime() noexcept
{
    const auto* pGameTime = TimeData::Get();
    TimeModel time;
    time.TimeScale = pGameTime->TimeScale->f;
    time.Time = pGameTime->GameHour->f;
    time.Year = pGameTime->GameYear->f;
    time.Month = pGameTime->GameMonth->f;
    time.Day = pGameTime->GameDay->f;
    return time;
}

static bool SameMoment(const TimeModel& acFirst, const TimeModel& acSecond) noexcept
{
    return Gardner::SameMoment(acFirst.Time, acSecond.Time, acFirst.Day == acSecond.Day && acFirst.Month == acSecond.Month && acFirst.Year == acSecond.Year);
}

static bool IsPlayerSleepingOrWaiting() noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    return pPlayer && pPlayer->IsSleepingOrWaiting();
}

// While the player sleeps or waits with the party the game runs its own clock, so the hourly updates see the right time.
bool CalendarService::AllowGameTick() noexcept
{
    return !s_gameClockLocked || (s_timeSkipConfirmed && IsPlayerSleepingOrWaiting());
}

// A save that was made while its age was ahead of the party's hour still has that age. The first step of the game's own clock would
// make it anew from the midnights and the hour.
void CalendarService::ReadAge() noexcept
{
    const auto load = Gardner::g_boundary.Load();
    const auto* pGameTime = TimeData::Get();
    if (s_leadLoad == load || !pGameTime || !pGameTime->GameDaysPassed || !pGameTime->GameHour)
        return;

    s_lead = Gardner::GameLead::Saved(pGameTime->GameDaysPassed->f, pGameTime->MidnightsPassed, pGameTime->GameHour->f);
    s_leadLoad = load;
}

// The hour of a party can be behind the one a guest came with. The game's own clock does not know that and would turn the
// save back, while it counts a wait and after the guest has left.
void CalendarService::KeepAge() noexcept
{
    if (!(s_lead.Days > 0.) || s_leadLoad != Gardner::g_boundary.Load())
        return;

    auto* pGameTime = TimeData::Get();
    const double age = s_lead.Follow(pGameTime->MidnightsPassed, pGameTime->GameHour->f, IsPlayerSleepingOrWaiting());
    pGameTime->GameDaysPassed->f = std::max(pGameTime->GameDaysPassed->f, static_cast<float>(age));
}

void CalendarService::RememberAge() noexcept
{
    const auto* pGameTime = TimeData::Get();
    s_lead = Gardner::GameLead::Of(m_age, pGameTime->MidnightsPassed, pGameTime->GameHour->f);
    s_leadLoad = Gardner::g_boundary.Load();
}

CalendarService::CalendarService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport)
    : m_world(aWorld), m_transport(aTransport)
{
    m_timeUpdateConnection = aDispatcher.sink<ServerTimeSettings>().connect<&CalendarService::OnTimeUpdate>(this);
    m_timeSkipRequestConnection = aDispatcher.sink<TimeSkipRequestEvent>().connect<&CalendarService::OnTimeSkipRequest>(this);
    m_notifyTimeSkipConnection = aDispatcher.sink<NotifyTimeSkip>().connect<&CalendarService::OnNotifyTimeSkip>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&CalendarService::HandleUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&CalendarService::OnDisconnected>(this);
}

// Every save holds how fast its time goes by. The server's speed counts for as long as the session lasts.
void CalendarService::SetTimeScale(const float aScale) noexcept
{
    auto* pTimeScale = TimeData::Get()->TimeScale;
    if (!m_ownTimeScale)
        m_ownTimeScale = pTimeScale->f;
    pTimeScale->f = m_setTimeScale = aScale;
}

void CalendarService::OnTimeUpdate(const ServerTimeSettings& acMessage) noexcept
{
    const auto& world = acMessage.timeModel;
    DateTime shown = m_onlineTime;
    if (s_gameClockLocked)
        shown.AddHours(-GetHoursToSweep());
    else
    {
        shown = GetGameTime();
        m_age = TimeData::Get()->GameDaysPassed->f;
    }

    // The date stays the player's own. It goes along with the hour, also back over midnight.
    m_sweep = Gardner::ShorterWay(shown.m_timeModel.Time, world.Time);
    m_fadeTimer = 0.f;
    m_onlineTime = shown;
    m_onlineTime.AddHours(m_sweep);
    if (m_world.GetServerSettings().SyncPlayerCalendar)
        m_onlineTime = world;
    m_onlineTime.m_timeModel.TimeScale = world.TimeScale;
    m_lastTick = m_toldAt = acMessage.Tick;

    // Alone the server has the time from this game, so there is nothing to change unless somebody set it.
    m_alone = acMessage.Alone;
    if (!s_gameClockLocked && m_alone && SameMoment(shown.m_timeModel, m_onlineTime.m_timeModel))
        SetTimeScale(world.TimeScale);
    else
        s_gameClockLocked = true;
}

void CalendarService::OnTimeSkipRequest(const TimeSkipRequestEvent& acEvent) noexcept
{
    // OK can be pressed once more in the moment in which the wait begins.
    if (!s_timeSkipConfirmed)
        SendTimeSkip(acEvent.Hours);
}

void CalendarService::OnNotifyTimeSkip(const NotifyTimeSkip& acMessage) noexcept
{
    if (acMessage.Hours <= 0.f)
    {
        if (acMessage.ReadyCount > 0)
        {
            const auto text = fmt::format("{} of {} players are ready to sleep or wait. Waiting for {}.", acMessage.ReadyCount,
                                          acMessage.RequiredCount, GetNames(acMessage.Missing));
            // The menu covers the messages of the game.
            if (m_timeSkipPending)
                m_world.GetOverlayService().SendSystemMessage(text);
            else
                Utils::ShowHudMessage(String(text));
        }
        return;
    }

    m_skippedAt = acMessage.Tick;
    m_onlineTime.AddHours(acMessage.Hours);
    if (s_gameClockLocked)
        m_timeSkipEndDays = std::max(m_timeSkipEndDays, m_age) + acMessage.Hours / 24.;

    if (std::exchange(m_timeSkipPending, false))
    {
        SleepWaitMenu::Confirm(acMessage.Hours);
        s_timeSkipConfirmed = SleepWaitMenu::IsConfirmPending();
        if (s_timeSkipConfirmed)
            RememberAge();
    }
    else
    {
        // The menu was closed in the last moment, or the game was silent for a minute.
        const auto hours = acMessage.Hours == 1.f ? std::string("An hour") : fmt::format("{:g} hours", acMessage.Hours);
        Utils::ShowHudMessage(String(hours + " went by while the others slept or waited."));
    }
}

std::string CalendarService::GetNames(const Vector<uint32_t>& acPlayers) const noexcept
{
    const auto& others = m_world.GetPartyService().GetPlayers();
    std::string names;
    for (size_t i = 0; i < acPlayers.size(); ++i)
    {
        if (i > 0)
            names += i + 1 == acPlayers.size() ? " and " : ", ";
        const auto player = others.find(acPlayers[i]);
        names += acPlayers[i] == m_transport.GetLocalPlayerId() ? "you" : player != others.end() ? player->second.c_str() : "somebody";
    }
    return names;
}

void CalendarService::OnDisconnected(const DisconnectedEvent& acEvent) noexcept
{
    // Offline the save goes on with the age it has. A wait that has begun has remembered it already.
    if (s_gameClockLocked && !s_timeSkipConfirmed && !acEvent.ChangedSave)
        RememberAge();

    // Whoever has changed it alone during the session keeps that. Another save has its own.
    if (Gardner::SessionBoundary::MayRestore(m_ownTimeScale.has_value(), acEvent.WasOnline, acEvent.ChangedSave))
    {
        if (auto* pTimeScale = TimeData::Get()->TimeScale; pTimeScale->f == m_setTimeScale)
            pTimeScale->f = *m_ownTimeScale;
    }
    m_ownTimeScale.reset();

    // Release the process clock without looking up a newly loaded save's globals.
    s_gameClockLocked = s_timeSkipConfirmed = false;
    m_alone = m_timeSkipPending = false;
    m_timeSkipEndDays = 0.;
    m_lastTick = m_nextReport = m_skippedAt = 0;
    SleepWaitMenu::Confirm(0.f);
}

float CalendarService::GetHoursToSweep() const noexcept
{
    return m_sweep * std::max(1.f - m_fadeTimer / kTransitionSpeed, 0.f);
}

void CalendarService::SendGameTime() noexcept
{
    RequestPlayerTimeUpdate request;
    request.PlayerTime = GetGameTime();
    request.Tick = m_toldAt;
    m_transport.Send(request);

    // The server goes on from there at its own speed, and so does its copy here.
    const float scale = m_onlineTime.m_timeModel.TimeScale;
    m_onlineTime = request.PlayerTime;
    m_onlineTime.m_timeModel.TimeScale = scale;
    m_nextReport = m_lastTick + kReportInterval;
}

void CalendarService::SendTimeSkip(const float aHours) noexcept
{
    RequestTimeSkip request;
    request.Hours = aHours;
    request.Tick = m_skippedAt;
    m_timeSkipPending = m_transport.Send(request) && aHours > 0.f;
}

void CalendarService::HandleUpdate(const UpdateEvent& aEvent) noexcept
{
    if (!m_transport.IsOnline())
        return;

    // Left the menu before everyone was ready: 0 hours withdraws this player's vote.
    if (m_timeSkipPending && !SleepWaitMenu::IsOpen())
        SendTimeSkip(0.f);

    if (!m_lastTick)
        m_lastTick = m_world.GetTick();

    const auto now = m_world.GetTick();

    // we got disconnected or the client got ahead of us
    if (now < m_lastTick)
        return;

    const auto delta = now - m_lastTick;
    m_lastTick = now;

    m_onlineTime.Update(delta);

    if (!s_gameClockLocked)
    {
        // A wait, a sentence, a journey, a script or a pause has moved the game's own clock.
        if (m_alone && now >= m_nextReport && !SameMoment(GetGameTime(), m_onlineTime.m_timeModel))
            SendGameTime();
        return;
    }

    // The game moves its own clock during the skip, so leave it alone until the skip is over.
    if (s_timeSkipConfirmed)
    {
        if (SleepWaitMenu::IsConfirmPending() || IsPlayerSleepingOrWaiting())
            return;
        s_timeSkipConfirmed = false;
    }

    // Another hour takes a few seconds to come, so the clock of the world is still ahead of the shown one or behind it.
    const float before = GetHoursToSweep();
    if (m_fadeTimer < kTransitionSpeed)
        m_fadeTimer += static_cast<float>(aEvent.Delta);
    const float left = GetHoursToSweep();
    DateTime shown = m_onlineTime;
    shown.AddHours(-left);

    auto* pGameTime = TimeData::Get();
    SetTimeScale(shown.m_timeModel.TimeScale);
    pGameTime->GameDay->f = shown.m_timeModel.Day;
    pGameTime->GameMonth->f = shown.m_timeModel.Month;
    pGameTime->GameYear->f = shown.m_timeModel.Year;
    pGameTime->GameHour->f = shown.m_timeModel.Time;
    // A load, waiting or fast travel can change the age. Go on from there.
    if (static_cast<float>(m_age) != pGameTime->GameDaysPassed->f)
        m_age = pGameTime->GameDaysPassed->f;
    // Skipped hours count in full, also if this player did not wait or was woken up, like the shared clock that already moved on.
    m_age = std::max(m_age, std::exchange(m_timeSkipEndDays, 0.));
    const auto days = Gardner::GameDays::Advance(m_age, shown.GetDeltaTime(delta) + std::max(before - left, 0.f), shown.m_timeModel.Time);
    m_age = days.Passed;
    pGameTime->MidnightsPassed = days.Midnights;
    pGameTime->GameDaysPassed->f = static_cast<float>(days.Passed);

    // Alone again, the game goes on with its own clock.
    if (m_alone && !m_timeSkipPending && left == 0.f)
    {
        s_gameClockLocked = false;
        RememberAge();
        SendGameTime();
    }
}
