#include <Services/CalendarService.h>

#include <GameServer.h>
#include <World.h>

#include <Events/PlayerJoinEvent.h>
#include <Events/UpdateEvent.h>

#include <Messages/NotifyTimeSkip.h>
#include <Messages/RequestPlayerTimeUpdate.h>
#include <Messages/RequestTimeSkip.h>
#include <Messages/ServerTimeSettings.h>

#include "Game/Player.h"

namespace
{
// The time in a player's game. Whatever a mod or a damaged save made of it, it must not stop the clock here.
DateTime Readable(DateTime aTime) noexcept
{
    auto& model = aTime.m_timeModel;
    model.Time = std::isfinite(model.Time) ? std::clamp(model.Time, 0.f, 24.f) : 12.f;
    model.Day = std::clamp(model.Day, 1u, 31u);
    model.Month = std::min(model.Month, 11u);
    return aTime;
}
}

CalendarService::CalendarService(World& aWorld, entt::dispatcher& aDispatcher)
    : m_world(aWorld)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&CalendarService::OnUpdate>(this);
    m_joinConnection = aDispatcher.sink<PlayerJoinEvent>().connect<&CalendarService::OnPlayerJoin>(this);
    m_playerTimeConnection = aDispatcher.sink<PacketEvent<RequestPlayerTimeUpdate>>().connect<&CalendarService::OnPlayerTimeUpdate>(this);
    m_timeSkipConnection = aDispatcher.sink<PacketEvent<RequestTimeSkip>>().connect<&CalendarService::OnTimeSkipRequest>(this);
}

void CalendarService::OnUpdate(const UpdateEvent&) noexcept
{
    if (!m_lastTick)
        m_lastTick = GameServer::Get()->GetTick();

    auto now = GameServer::Get()->GetTick();

    // client got ahead, we wait
    if (now < m_lastTick)
        return;

    auto delta = now - m_lastTick;
    m_lastTick = now;

    for (auto it = m_clocks.begin(); it != m_clocks.end();)
    {
        auto& [realm, clock] = *it;
        Vector<Player*> players;
        for (Player* pPlayer : m_world.GetPlayerManager())
            if (pPlayer->GetRealm() == realm)
                players.push_back(pPlayer);

        // The time of a world ends with the last player in it.
        if (players.empty())
        {
            it = m_clocks.erase(it);
            continue;
        }

        clock.Time.Update(delta);
        clock.Passed += clock.Time.GetDeltaTime(delta);
        UpdateTimeSkip(clock, players);

        const bool shared = players.size() > 1;
        if (clock.Changed || clock.Shared != shared)
        {
            clock.Changed = false;
            clock.Shared = shared;
            clock.ToldAt = now;

            ServerTimeSettings timeMsg;
            timeMsg.timeModel = clock.Time.m_timeModel;
            timeMsg.Tick = now;
            timeMsg.Alone = !shared;
            for (const Player* pPlayer : players)
                pPlayer->Send(timeMsg);
        }
        ++it;
    }
}

void CalendarService::OnPlayerJoin(const PlayerJoinEvent& acEvent) noexcept
{
    // Note that this doesn't set timescale because the server config should set that.
    Clock own{Readable(acEvent.PlayerTime)};
    own.Time.m_timeModel.TimeScale = m_timeScale;
    Enter(acEvent.pPlayer->GetRealm(), own);
}

void CalendarService::ChangeRealm(const Gardner::Realm aFrom, const Gardner::Realm aTo) noexcept
{
    // Whoever is still logging in has no clock yet, OnPlayerJoin starts it.
    if (const auto it = m_clocks.find(aFrom); it != m_clocks.end())
        Enter(aTo, it->second);
}

void CalendarService::Enter(const Gardner::Realm aRealm, const Clock& acOwn) noexcept
{
    const auto [it, founded] = m_clocks.try_emplace(aRealm, acOwn);
    if (founded)
        return;

    auto& clock = it->second;
    // the player with the furthest date is used
    if (acOwn.Time.GetTimeInDays() > clock.Time.GetTimeInDays())
    {
        clock.Time.m_timeModel.Day = acOwn.Time.m_timeModel.Day;
        clock.Time.m_timeModel.Month = acOwn.Time.m_timeModel.Month;
        clock.Time.m_timeModel.Year = acOwn.Time.m_timeModel.Year;
    }
    clock.Changed = true;
}

double CalendarService::GetHoursPassed(const Gardner::Realm aRealm) const noexcept
{
    const auto it = m_clocks.find(aRealm);
    return it != m_clocks.end() ? it->second.Passed : 0.;
}

void CalendarService::OnPlayerTimeUpdate(const PacketEvent<RequestPlayerTimeUpdate>& acMessage) noexcept
{
    const auto it = m_clocks.find(acMessage.pPlayer->GetRealm());
    if (it == m_clocks.end())
        return;

    // It can cross with a new time from here, or with somebody who comes to live by the same clock.
    auto& clock = it->second;
    if (clock.Shared || clock.Changed || clock.ToldAt != acMessage.Packet.Tick)
        return;

    auto& time = clock.Time;
    const float scale = time.m_timeModel.TimeScale;
    const float before = time.GetTimeInDays();
    time = Readable(acMessage.Packet.PlayerTime);
    time.m_timeModel.TimeScale = scale;
    clock.Passed += std::max(time.GetTimeInDays() - before, 0.f) * 24.;
}

void CalendarService::OnTimeSkipRequest(const PacketEvent<RequestTimeSkip>& acMessage) noexcept
{
    // Counted with the next update, like everybody who comes, goes or falls silent.
    if (acMessage.Packet.Tick == acMessage.pPlayer->GetSkippedAt())
        acMessage.pPlayer->SetWaitHours(acMessage.Packet.Hours);
}

void CalendarService::UpdateTimeSkip(Clock& aClock, const Vector<Player*>& acPlayers) noexcept
{
    const auto now = GameServer::Get()->GetTick();

    Gardner::WaitVote vote;
    NotifyTimeSkip notify;
    for (const Player* pPlayer : acPlayers)
    {
        // Nobody waits for a player who is not in the world yet.
        if (pPlayer->GetCellComponent() && vote.Add(pPlayer->GetWaitHours(), Gardner::SilentFor(pPlayer->GetHeardAt(), now)))
            notify.Missing.push_back(pPlayer->GetId());
    }

    // One may agree in the same moment as another one changes their mind.
    if (!vote.DiffersFrom(aClock.Told) && (!vote.Ready || notify.Missing == aClock.Missing))
        return;
    aClock.Told = vote;
    aClock.Missing = notify.Missing;

    notify.Hours = vote.Skip();
    notify.ReadyCount = vote.Ready;
    notify.RequiredCount = vote.Required;
    notify.Tick = now;
    for (Player* pPlayer : acPlayers)
        pPlayer->Send(notify);

    if (notify.Hours <= 0.f)
        return;

    aClock.Time.AddHours(notify.Hours);
    aClock.Passed += notify.Hours;
    aClock.Told = {};
    // Every game adds the hours itself. If several count the time they also get to know the exact one again.
    aClock.Changed |= aClock.Shared;
    for (Player* pPlayer : acPlayers)
    {
        pPlayer->SetWaitHours(0.f);
        pPlayer->SetSkippedAt(now);
    }
    spdlog::info("A world with {} players skipped {} hours together", acPlayers.size(), notify.Hours);
}

bool CalendarService::SetTime(int aHours, int aMinutes, float aScale, const std::optional<Gardner::Realm> aRealm) noexcept
{
    if (!aRealm)
        m_timeScale = aScale;

    if (aHours >= 0 && aHours <= 23 && aMinutes >= 0 && aMinutes <= 59)
    {
        // encode time as skyrim time
        auto minutes = static_cast<float>(aMinutes) * 0.17f;
        minutes = floor(minutes * 100) / 1000;

        for (auto& [realm, clock] : m_clocks)
        {
            if (aRealm && realm != *aRealm)
                continue;

            clock.Time.m_timeModel.TimeScale = aScale;
            clock.Time.m_timeModel.Time = static_cast<float>(aHours) + minutes;
            clock.Changed = true;
        }

        GameServer::Get()->GetWorld().GetScriptService().HandleSetTime(aHours, aMinutes, aScale);
        return true;
    }
    return false;
}

bool CalendarService::SetDate(int aDay, int aMonth, float aYear) noexcept
{
    if (aMonth >= 0 && aMonth < 12 && aYear >= 0 && aYear <= 999)
    {
        auto maxDays = DateTime::GetNumberOfDaysByMonthIndex(aMonth);
        if (aDay >= 0 && aDay < maxDays)
        {
            for (auto& [realm, clock] : m_clocks)
            {
                clock.Time.m_timeModel.Day = aDay;
                clock.Time.m_timeModel.Month = aMonth;
                clock.Time.m_timeModel.Year = aYear;
                clock.Changed = true;
            }
            return true;
        }
    }
    return false;
}

CalendarService::TTime CalendarService::GetRealTime() noexcept
{
    const auto t = std::time(nullptr);
    int h = (t / 3600) % 24;
    int m = (t / 60) % 60;
    return {h, m};
}

bool CalendarService::SetTimeScale(float aScale) noexcept
{
    if (aScale >= 0.f && aScale <= 1000.f)
    {
        m_timeScale = aScale;
        for (auto& [realm, clock] : m_clocks)
        {
            clock.Time.m_timeModel.TimeScale = aScale;
            clock.Changed = true;
        }
        return true;
    }

    return false;
}
