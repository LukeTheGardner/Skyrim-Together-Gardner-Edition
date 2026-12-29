#include <Services/WeatherService.h>
#include <Services/DiscoveryService.h>
#include <Services/QuestService.h>

#include <Events/PreUpdateEvent.h>
#include <Events/UpdateEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/PartyJoinedEvent.h>
#include <Events/PartyLeftEvent.h>
#include <Events/PartyRoleEvent.h>
#include <Events/WeatherHeldEvent.h>

#include <Messages/RequestWeatherChange.h>
#include <Messages/NotifyWeatherChange.h>
#include <Messages/RequestCurrentWeather.h>

#include <PlayerCharacter.h>
#include <Sky/Sky.h>
#include <Forms/TESGlobal.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESQuest.h>
#include <Forms/TESWeather.h>
#include <Forms/TESWorldSpace.h>

namespace
{
// The map has a weather of its own, which should not be synced. The one before comes back when it closes.
bool IsMapOpen() noexcept
{
    const auto* pSky = Sky::Get();
    const auto* pWeather = pSky ? pSky->GetWeather() : nullptr;
    return pWeather && pWeather->formID == 0xA6858;
}

// Zero without a sky, and for the map
uint32_t ShownWeather() noexcept
{
    const auto* pSky = Sky::Get();
    const auto* pWeather = pSky && !IsMapOpen() ? pSky->GetWeather() : nullptr;
    return pWeather ? pWeather->formID : 0;
}

// The world or the interior around the player
uint32_t CurrentPlace() noexcept
{
    const auto* pPlayer = PlayerCharacter::Get();
    const auto* pSpace = pPlayer ? pPlayer->GetWorldSpace() : nullptr;
    return pSpace ? pSpace->formID : pPlayer && pPlayer->parentCell ? pPlayer->parentCell->formID : 0;
}

// What the land around somebody can have for a weather. Nothing in a room, and for somebody who is not here.
std::span<const uint32_t> WeathersAround(const Actor* apActor) noexcept
{
    const auto* pSpace = apActor ? apActor->GetWorldSpace() : nullptr;
    return pSpace ? Gardner::WeathersOf(pSpace->formID, apActor->position.x, apActor->position.y) : std::span<const uint32_t>{};
}

// Whether a quest or a place of the game itself holds this weather right now
bool HeldByStory(uint32_t aWeather) noexcept
{
    const auto runs = [](uint32_t aQuest, uint16_t aLast)
    {
        auto* pQuest = Cast<TESQuest>(TESForm::GetById(aQuest));
        return pQuest && pQuest->IsRunning() && !pQuest->IsStageDone(aLast);
    };
    const auto isNear = [](float aX, float aY, float aReach)
    {
        const auto* pPlayer = PlayerCharacter::Get();
        return CurrentPlace() == 0x3C && std::abs(pPlayer->position.x - aX) < aReach && std::abs(pPlayer->position.y - aY) < aReach;
    };
    switch (aWeather)
    {
    // The beginning in Helgen
    case 0x12F89:
    case 0xC821E: return runs(0x3372B, 250);
    // Alduin wakes a dragon
    case 0xC8220:
    {
        const auto* pScene = Cast<BGSScene>(TESForm::GetById(0xB399B));
        return pScene && pScene->isPlaying;
    }
    // The dragon mounds in the snow, at Kynesgrove for a quest and near Windhelm for as long as somebody is close
    case 0xC8221: return runs(0x32926, 110) || isNear(100493.f, 39494.f, 12288.f);
    // Two camps of the Glenmoril witches
    case 0xC821F: return isNear(-79264.f, -54046.f, 4096.f) || isNear(145132.f, -118507.f, 4096.f);
    default: return Gardner::StoryWeather(aWeather);
    }
}
}

WeatherService::WeatherService(World& aWorld, TransportService& aTransport, entt::dispatcher& aDispatcher)
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_preUpdateConnection = aDispatcher.sink<PreUpdateEvent>().connect<&WeatherService::OnPreUpdate>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&WeatherService::OnUpdate>(this);
    m_disconnectConnection = aDispatcher.sink<DisconnectedEvent>().connect<&WeatherService::OnDisconnected>(this);
    m_partyJoinedConnection = aDispatcher.sink<PartyJoinedEvent>().connect<&WeatherService::OnPartyJoinedEvent>(this);
    m_partyLeftConnection = aDispatcher.sink<PartyLeftEvent>().connect<&WeatherService::OnPartyLeftEvent>(this);
    m_partyRoleConnection = aDispatcher.sink<PartyRoleEvent>().connect<&WeatherService::OnPartyRoleEvent>(this);
    m_playerAddedConnection = m_world.on_destroy<WaitingFor3D>().connect<&WeatherService::OnWaitingFor3DRemoved>(this);
    m_playerRemovedConnection = m_world.on_destroy<PlayerComponent>().connect<&WeatherService::OnPlayerComponentRemoved>(this);
    m_weatherChangeConnection = aDispatcher.sink<NotifyWeatherChange>().connect<&WeatherService::OnWeatherChange>(this);
    m_weatherHeldConnection = aDispatcher.sink<WeatherHeldEvent>().connect<&WeatherService::OnWeatherHeld>(this);
}

void WeatherService::OnPreUpdate(const PreUpdateEvent& acEvent) noexcept
{
    const auto load = QuestService::LoadGeneration();
    const auto* pPlayer = PlayerCharacter::Get();
    if (load == m_load || !pPlayer)
        return;

    // Another save has another sky.
    m_load = load;
    m_ownWeather = {};
    m_spellWeather = {};

    // What a session leaves in a save. The player service takes both away in its next update.
    const auto* pEncounters = Cast<TESGlobal>(TESForm::GetById(0xB8EC1));
    const auto* pBase = Cast<TESNPC>(pPlayer->baseForm);
    m_savedInSession = (pEncounters && pEncounters->f == 0.f) || (pBase && pBase->actorData.IsEssential());
    m_reviewSave = true;
}

void WeatherService::OnUpdate(const UpdateEvent& acEvent) noexcept
{
    // Its script should have let go of it by now.
    if (m_spellWeather.Overdue(ShownWeather(), Cast<Actor>(TESForm::GetById(m_spellWeather.Caster)) != nullptr, acEvent.Delta))
        Sky::Get()->ReleaseWeatherOverride();

    // This game goes on by itself, so the leader's weather may not stay held. An open map would bring it back.
    if (auto* pSky = Sky::Get(); pSky && m_holds && !m_forcedWeatherId && !IsMapOpen())
    {
        m_holds = false;
        pSky->ReleaseWeatherOverride();
    }

    ReviewSave();
    // Offline as well, so that it is known when a party begins.
    WatchOwnWeather(acEvent.Delta);
    if (m_transport.IsOnline())
        RunWeatherUpdates(acEvent.Delta);
}

void WeatherService::OnDisconnected(const DisconnectedEvent& acEvent) noexcept
{
    // Another save has another sky.
    if (acEvent.ChangedSave)
    {
        m_forcedWeatherId = 0;
        m_holds = false;
    }
    ToggleGameWeatherSystem(true);
}

void WeatherService::OnPartyJoinedEvent(const PartyJoinedEvent& acEvent) noexcept
{
    if (!acEvent.IsLeader)
    {
        if (IsLeaderNearby())
            ToggleGameWeatherSystem(false);
    }
    else
    {
        Sky* pSky = Sky::Get();
        if (!pSky)
            return;

        TESWeather* pWeather = pSky->GetWeather();
        if (!pWeather)
        {
            m_cachedWeatherId = 0;
            return;
        }

        // Potentially sets cached weather to map weather.
        // When the player closes the map, it'll send out the proper weather on the next update.
        m_cachedWeatherId = pWeather->formID;

        // This is the map weather, should not be synced.
        if (pWeather->formID == 0xA6858)
            return;

        RequestWeatherChange request{};

        auto& modSystem = m_world.GetModSystem();
        if (!modSystem.GetServerModId(pWeather->formID, request.Id))
        {
            spdlog::error(__FUNCTION__ ": weather server ID not found, form id: {:X}", pWeather->formID);
            return;
        }

        m_transport.Send(request);
    }
}

void WeatherService::OnPartyLeftEvent(const PartyLeftEvent& acEvent) noexcept
{
    ToggleGameWeatherSystem(true);
}

void WeatherService::OnPartyRoleEvent(const PartyRoleEvent& acEvent) noexcept
{
    // The sky still shows the former leader's weather. What this game has chosen itself is the party's weather from now on.
    if (acEvent.IsLeader)
        ToggleGameWeatherSystem(true);
    OnPartyJoinedEvent(PartyJoinedEvent(acEvent.IsLeader));
}

// TODO: OnPlayerComponentAdded() instead? Does PlayerComponent exist already by then?
void WeatherService::OnWaitingFor3DRemoved(entt::registry& aRegistry, entt::entity aEntity) noexcept
{
    if (!m_transport.IsOnline())
        return;
    const auto* pPlayerComponent = m_world.try_get<PlayerComponent>(aEntity);
    if (!pPlayerComponent)
        return;

    const auto& partyService = m_world.GetPartyService();
    if (!partyService.IsInParty() || partyService.IsLeader())
        return;

    if (partyService.GetLeaderPlayerId() == pPlayerComponent->Id)
        ToggleGameWeatherSystem(false);
}

void WeatherService::OnPlayerComponentRemoved(entt::registry& aRegistry, entt::entity aEntity) noexcept
{
    if (!m_transport.IsOnline())
        return;
    const auto& playerComponent = m_world.get<PlayerComponent>(aEntity);

    const auto& partyService = m_world.GetPartyService();
    if (!partyService.IsInParty() || partyService.IsLeader())
        return;

    if (partyService.GetLeaderPlayerId() == playerComponent.Id)
        ToggleGameWeatherSystem(true);
}

void WeatherService::OnWeatherChange(const NotifyWeatherChange& acMessage) noexcept
{
    auto& modSystem = m_world.GetModSystem();
    const uint32_t weatherId = modSystem.GetGameId(acMessage.Id);
    TESWeather* pWeather = Cast<TESWeather>(TESForm::GetById(weatherId));

    if (!pWeather)
    {
        spdlog::error(__FUNCTION__ ": weather not found, form id: {:X}", acMessage.Id.ModId + acMessage.Id.BaseId);
        return;
    }

    m_cachedWeatherId = weatherId;
    RunWeatherUpdates(0.);
}

void WeatherService::OnWeatherHeld(const WeatherHeldEvent& acEvent) noexcept
{
    if (m_ownWeather.Id != acEvent.FormId)
        spdlog::info("Weather {:X} is held by a script", acEvent.FormId);
    m_ownWeather = {acEvent.FormId};
    if (!HeldByStory(acEvent.FormId))
        m_spellWeather.Hold(acEvent.FormId);
    // It took the place of the leader's weather, even if it is the same one.
    m_forcedWeatherId = 0;
    m_holds = false;
}

// The spell of another player changes the weather here as well.
void WeatherService::OnRemoteSpell(const uint32_t aCasterId, const int32_t aSeconds) noexcept
{
    m_spellWeather.Cast(aCasterId, aSeconds);
}

// Saves from older versions hold the weather of the leader who was there, and one that was made during another player's spell
// holds that of the spell. Nothing in the game would ever end it.
void WeatherService::ReviewSave() noexcept
{
    const uint32_t shown = ShownWeather();
    if (!m_reviewSave || !shown || shown == m_forcedWeatherId || !CurrentPlace())
        return;

    m_reviewSave = false;
    if (HeldByStory(shown))
    {
        m_ownWeather = {shown};
    }
    else if (m_savedInSession && DiscoveryService::UsesDefaultModlist())
    {
        m_ownWeather = {};
        Sky::Get()->ReleaseWeatherOverride();
        spdlog::info("Let go of weather {:X} after loading a save from a session", shown);
    }
}

void WeatherService::WatchOwnWeather(const double acDelta) noexcept
{
    if (m_ownWeather.Id && Sky::Get() && !IsMapOpen())
        m_ownWeather.Watch(ShownWeather(), CurrentPlace(), acDelta);
}

void WeatherService::RunWeatherUpdates(const double acDelta) noexcept
{
    ++m_chosenWeather.Frames;

    Sky* pSky = Sky::Get();
    if (!pSky)
        return;

    const bool leads = m_world.GetPartyService().IsLeader();
    // Somebody else may lead by now, the answer to a request can come too late, and nobody hears about the sky over a
    // leader who is far away.
    if (!leads && (m_cachedWeatherId || m_forcedWeatherId) && !IsLeaderNearby())
        ToggleGameWeatherSystem(true);
    if (!leads && !m_ownWeather.Id && !IsMapOpen() && LeavesLeadersWeather(acDelta))
        return;

    TESWeather* pWeather = pSky->GetWeather();
    if (!pWeather)
    {
        if (leads)
            m_cachedWeatherId = 0;
        else if (!m_ownWeather.Id)
            SetCachedWeather();

        return;
    }

    // This is the map weather, should not be synced.
    if (pWeather->formID == 0xA6858)
        return;

    if (!leads && m_ownWeather.Id)
        return;

    // Have to manually check each frame because there's no singular SetWeather being used in-game.
    if (pWeather->formID == m_cachedWeatherId)
        return;

    if (leads)
    {
        m_cachedWeatherId = pWeather->formID;

        RequestWeatherChange request{};

        auto& modSystem = m_world.GetModSystem();
        if (!modSystem.GetServerModId(pWeather->formID, request.Id))
        {
            spdlog::error(__FUNCTION__ ": weather server ID not found, form id: {:X}", pWeather->formID);
            return;
        }

        m_transport.Send(request);
    }
    else if (m_cachedWeatherId)
    {
        if (pWeather->formID != m_forcedWeatherId && m_chosenWeather.Insists(pWeather->formID, CurrentPlace()))
        {
            // Every hold of the official files is known. Without other mods it is the climate, or an old session left it in the save.
            const bool stays = m_holds || HeldByStory(pWeather->formID) || !DiscoveryService::UsesDefaultModlist();
            spdlog::info("Weather {:X} comes back at once every time, {}", pWeather->formID, stays ? "so it stays" : "so the party's is held");
            if (stays)
            {
                m_ownWeather = {pWeather->formID};
                return;
            }
            m_holds = true;
        }
        SetCachedWeather();
    }
}

// The leader can be up on a mountain while this player is still in the woods at its foot. Each land has weathers of its own then, and
// this game goes on by itself until both can have the same one again. True for as long as it does.
bool WeatherService::LeavesLeadersWeather(const double acDelta) noexcept
{
    if (!m_cachedWeatherId)
        return false;
    const auto here = WeathersAround(PlayerCharacter::Get());
    const auto* pLeader = m_world.GetCharacterService().ResolveRemotePlayer(m_world.GetPartyService().GetLeaderPlayerId());
    if (Gardner::CountsHere(m_cachedWeatherId, here, WeathersAround(pLeader)))
    {
        // Somebody who walks along the edge of two lands shall not see another sky with every step.
        m_apart = std::max(0., m_apart - std::min(acDelta, 0.1));
        return m_apart > 0.;
    }
    if (m_apart <= 0.)
        spdlog::info("The leader's weather {:X} stays in their land, this one has others", m_cachedWeatherId);
    m_apart = 5.;
    // What the sky shows is still the leader's from before. It may stay if this land has it as well.
    const auto shown = std::exchange(m_forcedWeatherId, 0);
    if (shown && !m_holds && ShownWeather() == shown && !Gardner::Among(here, shown))
    {
        const bool known = m_chosenWeather.Place == CurrentPlace() && Gardner::Among(here, m_chosenWeather.Id);
        if (auto* pWeather = Cast<TESWeather>(TESForm::GetById(known ? m_chosenWeather.Id : here.front())))
            Sky::Get()->SetWeather(pWeather);
    }
    m_chosenWeather = {};
    return true;
}

void WeatherService::ToggleGameWeatherSystem(bool aToggle) noexcept
{
    if (aToggle)
    {
        // The leader's weather would stay for hours. The one that this game chose last comes back, unless that was somewhere else.
        auto* pWeather = Cast<TESWeather>(TESForm::GetById(m_chosenWeather.Id));
        if (!m_holds && pWeather && m_forcedWeatherId && ShownWeather() == m_forcedWeatherId && m_chosenWeather.Place == CurrentPlace())
            Sky::Get()->SetWeather(pWeather);
        m_forcedWeatherId = 0;
        m_chosenWeather = {};
    }
    else
        m_transport.Send(RequestCurrentWeather());

    m_cachedWeatherId = 0;
    m_apart = 0.;
}

void WeatherService::SetCachedWeather() noexcept
{
    if (m_cachedWeatherId == 0)
        return;

    TESWeather* pWeather = Cast<TESWeather>(TESForm::GetById(m_cachedWeatherId));

    if (!pWeather)
    {
        spdlog::error(__FUNCTION__ ": weather not found, form id: {:X}", m_cachedWeatherId);
        return;
    }

    Sky::Get()->ForceWeather(pWeather, m_holds);
    if (m_forcedWeatherId != m_cachedWeatherId)
        spdlog::info("The sky here follows the leader's weather {:X}", m_cachedWeatherId);
    m_forcedWeatherId = m_cachedWeatherId;
}

bool WeatherService::IsLeaderNearby() const noexcept
{
    const auto& partyService = m_world.GetPartyService();
    if (!partyService.IsInParty() || partyService.IsLeader())
        return false;

    auto view = m_world.view<PlayerComponent>();
    return std::any_of(view.begin(), view.end(), [&](const auto aEntity) { return view.get<PlayerComponent>(aEntity).Id == partyService.GetLeaderPlayerId(); });
}
