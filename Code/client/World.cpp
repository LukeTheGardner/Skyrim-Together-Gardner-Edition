#include <TiltedOnlinePCH.h>

#include "World.h"

#include <Services/DiscoveryService.h>
#include <Services/InputService.h>
#include <Services/TransportService.h>
#include <Services/RunnerService.h>
#include <Services/ImguiService.h>
#include <Services/PapyrusService.h>
#include <Services/ObjectService.h>
#include <Services/QuestService.h>
#include <Services/ActorValueService.h>
#include <Services/InventoryService.h>
#include <Services/PartyDropService.h>
#include <Services/PlaytestService.h>
#include <Services/MagicService.h>
#include <Services/CommandService.h>
#include <Services/CalendarService.h>
#include <Services/StringCacheService.h>
#include <Services/PlayerService.h>
#include <Services/CombatService.h>
#include <Services/WeatherService.h>
#include <Services/MapService.h>
#include <Services/TradeService.h>
#include <Services/RideService.h>
#include <Services/StepService.h>
#include <Services/MissionService.h>
#include <Services/BodyService.h>
#include <Services/BossService.h>
#include <Services/HomeService.h>
#include <Services/HelpService.h>
#include <Services/WordService.h>
#include <Services/BystanderService.h>
#include <Services/ShelfService.h>
#include <Services/PassageService.h>
#include <Services/AutosaveService.h>

#include <Events/PreUpdateEvent.h>
#include <Interface/UI.h>
#include <Components.h>
#include <Games/References.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Events/UpdateEvent.h>

#include <ModCompat/BehaviorVar.h>  

World::World()
    : m_runner(m_dispatcher)
    , m_transport(*this, m_dispatcher)
    , m_modSystem(m_dispatcher)
    , m_lastFrameTime{std::chrono::high_resolution_clock::now()}
{
    ctx().emplace<ImguiService>();
    ctx().emplace<DiscoveryService>(*this, m_dispatcher);
    ctx().emplace<OverlayService>(*this, m_transport, m_dispatcher);
    ctx().emplace<InputService>(ctx().at<OverlayService>());
    ctx().emplace<CharacterService>(*this, m_dispatcher, m_transport);
    ctx().emplace<DebugService>(m_dispatcher, *this, m_transport, ctx().at<ImguiService>());
    ctx().emplace<PapyrusService>(m_dispatcher);
    ctx().emplace<ObjectService>(*this, m_dispatcher, m_transport);
    ctx().emplace<CalendarService>(*this, m_dispatcher, m_transport);
    ctx().emplace<QuestService>(*this, m_dispatcher);
    ctx().emplace<PartyService>(*this, m_dispatcher, m_transport);
    ctx().emplace<ActorValueService>(*this, m_dispatcher, m_transport);
    ctx().emplace<InventoryService>(*this, m_dispatcher, m_transport);
    ctx().emplace<PartyDropService>(*this, m_dispatcher, m_transport);
    ctx().emplace<MagicService>(*this, m_dispatcher, m_transport);
    ctx().emplace<CommandService>(*this, m_transport, m_dispatcher);
    ctx().emplace<PlayerService>(*this, m_dispatcher, m_transport);
    ctx().emplace<StringCacheService>(m_dispatcher);
    ctx().emplace<CombatService>(*this, m_transport, m_dispatcher);
    ctx().emplace<WeatherService>(*this, m_transport, m_dispatcher);
    ctx().emplace<MapService>(*this, m_dispatcher, m_transport);
    ctx().emplace<TradeService>(*this, m_dispatcher, m_transport);
    ctx().emplace<RideService>(*this, m_dispatcher, m_transport);
    ctx().emplace<StoryService>(*this, m_dispatcher, m_transport);
    ctx().emplace<StepService>(*this, m_dispatcher, m_transport);
    ctx().emplace<BossService>(*this, m_dispatcher, m_transport);
    ctx().emplace<HomeService>(*this, m_dispatcher, m_transport);
    ctx().emplace<HelpService>(*this, m_dispatcher);
    ctx().emplace<WordService>(*this, m_dispatcher, m_transport);
    ctx().emplace<MissionService>(*this, m_dispatcher, m_transport);
    ctx().emplace<BodyService>(*this, m_dispatcher, m_transport);
    ctx().emplace<BystanderService>(m_dispatcher);
    ctx().emplace<ShelfService>(*this, m_dispatcher, m_transport);
    ctx().emplace<PassageService>(*this, m_dispatcher, m_transport);
    ctx().emplace<AutosaveService>(*this, m_dispatcher);

    PlaytestService::Install(*this, m_dispatcher);
    BehaviorVar::Get()->Init();
}

World::~World() = default;

void World::ResetReplication() noexcept
{
    // Drop only session entities. The EnTT context owns the long-lived services.
    ctx().at<MagicService>().ResetSession();
    ctx().at<DiscoveryService>().ResetSession();
    clear<LocalComponent>();
    clear();
    m_serverSettings = {};
    m_modSystem.Reset();
}

void World::Update() noexcept
{
    const auto cNow = std::chrono::high_resolution_clock::now();
    const auto cDelta = cNow - m_lastFrameTime;
    m_lastFrameTime = cNow;

    const auto cDeltaSeconds = std::chrono::duration_cast<std::chrono::duration<double>>(cDelta).count();

    auto* pUi = UI::Get();
    const bool menu = pUi && pUi->GetMenuOpen(BSFixedString("Main Menu"));
    if (menu && (m_wasPlaying || m_transport.HasLink()))
        Gardner::g_boundary.SignalLoad();
    m_wasPlaying = !menu && pUi && PlayerCharacter::Get() && PlayerCharacter::Get()->parentCell;

    const auto load = Gardner::g_boundary.Load();
    if (!PreparedFor(load))
    {
        const bool hadLink = m_transport.HasLink();
        const bool company = GetPartyService().GetPartyMembers().size() > 1; // forgotten with the link
        // Never resolve a previous save's FormIDs against the newly loaded character.
        if (hadLink)
            m_transport.Close(false);
        ResetReplication();
        m_observedLoad = load;
        if (hadLink)
        {
            NotifyChatMessageBroadcast local;
            local.MessageType = kLocalChat;
            local.PlayerName = "Gardner (private)";
            local.ChatMessage = company ? "Save changed. Disconnected and cleared pending sync. Reconnect with the same character within ten minutes "
                                          "and your party invites you back." :
                                          "Save changed. Disconnected and cleared pending sync. Reconnect when ready.";
            m_dispatcher.trigger(local);
        }
    }

    // Release the private editor even when a load pauses gameplay dispatch.
    PlaytestService::Update();

    // A normal cell load only pauses gameplay dispatch. No new session or quest credit.
    if (pUi && pUi->GetMenuOpen(BSFixedString("Loading Menu")))
        return;

    if (load != Gardner::g_boundary.Load())
        return;
    m_dispatcher.trigger(PreUpdateEvent(cDeltaSeconds));

    // Force run this before so we get the tasks scheduled to run
    if (load != Gardner::g_boundary.Load())
        return;
    m_runner.OnUpdate(UpdateEvent(cDeltaSeconds));
    if (load == Gardner::g_boundary.Load())
        m_dispatcher.trigger(UpdateEvent(cDeltaSeconds));
}

RunnerService& World::GetRunner() noexcept
{
    return m_runner;
}

TransportService& World::GetTransport() noexcept
{
    return m_transport;
}

ModSystem& World::GetModSystem() noexcept
{
    return m_modSystem;
}

uint64_t World::GetTick() const noexcept
{
    return m_transport.GetTick();
}

void World::Create() noexcept
{
    if (!entt::locator<World>::has_value())
    {
        entt::locator<World>::emplace();
    }
}

World& World::Get() noexcept
{
    return entt::locator<World>::value();
}
