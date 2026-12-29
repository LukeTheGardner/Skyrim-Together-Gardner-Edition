#include <BuildInfo.h>
#include <cmath>
#include <TiltedOnlinePCH.h>

#include <Gardner/Edition.h>
#include <Services/OverlayService.h>

#include <OverlayApp.hpp>

#include <D3D11Hook.hpp>
#include <OverlayRenderHandlerD3D11.hpp>

#include <Systems/RenderSystemD3D11.h>

#include <World.h>

#include <Services/AutosaveService.h>
#include <Services/OverlayClient.h>
#include <Services/MapService.h>
#include <Services/PapyrusService.h>
#include <Services/StepService.h>
#include <Services/StoryService.h>
#include <Services/TransportService.h>

#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/NotifyPlayerList.h>
#include <Messages/NotifyPlayerLeft.h>
#include <Messages/NotifyPlayerJoined.h>
#include <Messages/NotifyPlayerDialogue.h>
#include <Messages/NotifyPlayerLevel.h>
#include <Messages/NotifyPlayerCellChanged.h>
#include <Messages/NotifyTeleport.h>
#include <Messages/TeleportRequest.h>
#include <Games/Skyrim/Interface/UI.h>
#include <Utils.h>
#include <Messages/RequestPlayerHealthUpdate.h>
#include <Messages/NotifyPlayerHealthUpdate.h>

#include <Structs/GridCellCoords.h>
#include <Gardner/GeneratedPlaces.h>
#include <Gardner/Homes.h>

#include <Events/ConnectedEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/ConnectionErrorEvent.h>
#include <Events/UpdateEvent.h>
#include <Events/PartyJoinedEvent.h>
#include <Events/PartyLeftEvent.h>

#include <PlayerCharacter.h>
#include <AI/Movement/PlayerControls.h>
#include <Forms/TESNPC.h>
#include <Forms/TESQuest.h>
#include <Forms/TESWorldSpace.h>
#include <Forms/TESObjectCELL.h>
#include <Games/ActorExtension.h>

using TiltedPhoques::OverlayRenderHandler;
using TiltedPhoques::OverlayRenderHandlerD3D11;

struct D3D11RenderProvider final : OverlayApp::RenderProvider, OverlayRenderHandlerD3D11::Renderer
{
    explicit D3D11RenderProvider(RenderSystemD3D11* apRenderSystem)
        : m_pRenderSystem(apRenderSystem)
    {
    }

    OverlayRenderHandler* Create() override
    {
        auto* pHandler = new OverlayRenderHandlerD3D11(this);
        pHandler->SetVisible(true);

        return pHandler;
    }

    [[nodiscard]] HWND GetWindow() override { return m_pRenderSystem->GetWindow(); }

    [[nodiscard]] IDXGISwapChain* GetSwapChain() const noexcept override { return m_pRenderSystem->GetSwapChain(); }
    [[nodiscard]] ID3D11Device* GetDevice() const noexcept override { return m_pRenderSystem->GetDevice(); }
    [[nodiscard]] ID3D11DeviceContext* GetDeviceContext() const noexcept override { return m_pRenderSystem->GetDeviceContext(); }

private:
    RenderSystemD3D11* m_pRenderSystem;
};

String GetCellName(const GameId& aWorldSpaceId, const GameId& aCellId) noexcept
{
    auto& modSystem = World::Get().GetModSystem();

    String cellName = "UNKNOWN";

    if (aWorldSpaceId)
    {
        const uint32_t worldSpaceId = modSystem.GetGameId(aWorldSpaceId);
        TESWorldSpace* pWorldSpace = Cast<TESWorldSpace>(TESForm::GetById(worldSpaceId));
        if (pWorldSpace)
            cellName = pWorldSpace->GetName();
    }
    else
    {
        const uint32_t cellId = modSystem.GetGameId(aCellId);
        TESObjectCELL* pCell = Cast<TESObjectCELL>(TESForm::GetById(cellId));
        if (pCell)
            cellName = pCell->GetName();
    }

    return cellName;
}

float CalculateHealthPercentage(Actor* apActor) noexcept
{
    const float maxHealth = apActor->GetActorPermanentValue(ActorValueInfo::kHealth);
    const float tempModHealth = apActor->healthModifiers.temporaryModifier;

    const float total = maxHealth + tempModHealth;
    if (!std::isfinite(total) || total <= 0.f)
        return 0.f;
    const float health = apActor->GetActorValue(ActorValueInfo::kHealth);

    return std::isfinite(health) ? std::clamp(health / total * 100.f, 0.f, 100.f) : 0.f;
}

OverlayService::OverlayService(World& aWorld, TransportService& transport, entt::dispatcher& aDispatcher)
    : m_world(aWorld)
    , m_transport(transport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&OverlayService::OnUpdate>(this);
    m_connectedConnection = aDispatcher.sink<ConnectedEvent>().connect<&OverlayService::OnConnectedEvent>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&OverlayService::OnDisconnectedEvent>(this);
    m_connectionErrorConnection = aDispatcher.sink<ConnectionErrorEvent>().connect<&OverlayService::OnConnectionError>(this);
    m_chatMessageConnection = aDispatcher.sink<NotifyChatMessageBroadcast>().connect<&OverlayService::OnChatMessageReceived>(this);
    m_playerJoinedConnection = aDispatcher.sink<NotifyPlayerJoined>().connect<&OverlayService::OnPlayerJoined>(this);
    m_playerLeftConnection = aDispatcher.sink<NotifyPlayerLeft>().connect<&OverlayService::OnPlayerLeft>(this);
    m_playerDialogueConnection = aDispatcher.sink<NotifyPlayerDialogue>().connect<&OverlayService::OnPlayerDialogue>(this);
    m_playerAddedConnection = m_world.on_destroy<WaitingFor3D>().connect<&OverlayService::OnWaitingFor3DRemoved>(this);
    m_playerRemovedConnection = m_world.on_destroy<PlayerComponent>().connect<&OverlayService::OnPlayerComponentRemoved>(this);
    m_playerLevelConnection = aDispatcher.sink<NotifyPlayerLevel>().connect<&OverlayService::OnPlayerLevel>(this);
    m_cellChangedConnection = aDispatcher.sink<NotifyPlayerCellChanged>().connect<&OverlayService::OnPlayerCellChanged>(this);
    m_teleportConnection = aDispatcher.sink<NotifyTeleport>().connect<&OverlayService::OnNotifyTeleport>(this);
    m_playerHealthConnection = aDispatcher.sink<NotifyPlayerHealthUpdate>().connect<&OverlayService::OnNotifyPlayerHealthUpdate>(this);
    m_partyJoinedConnection = aDispatcher.sink<PartyJoinedEvent>().connect<&OverlayService::OnPartyJoinedEvent>(this);
    m_partyLeftConnection = aDispatcher.sink<PartyLeftEvent>().connect<&OverlayService::OnPartyLeftEvent>(this);
}

OverlayService::~OverlayService() noexcept
{
}

void OverlayService::Create(RenderSystemD3D11* apRenderSystem) noexcept
{
    m_pProvider = TiltedPhoques::MakeUnique<D3D11RenderProvider>(apRenderSystem);
    m_pOverlay = new OverlayApp(m_pProvider.get(), new ::OverlayClient(m_transport, m_pProvider->Create()));

    if (!m_pOverlay->Initialize())
    {
        spdlog::error("Overlay could not be initialized");
        if (int32_t exitCode = CefGetExitCode())
        {
            spdlog::critical("CEF failed to initialize, exit code {}. See 'cef_types.h' for description", exitCode);
        }
    }

    m_pOverlay->GetClient()->Create();
}

void OverlayService::Render() noexcept
{
    auto pPlayer = PlayerCharacter::Get();
    bool inGame = pPlayer && pPlayer->GetNiNode();
    if (inGame && !m_inGame)
        SetInGame(true);
    else if (!inGame && m_inGame)
        SetInGame(false);

    m_pOverlay->GetClient()->Render();
}

void OverlayService::Reset() const noexcept
{
    m_pOverlay->GetClient()->Reset();
}

void OverlayService::Reload() noexcept
{
    SetInGame(false);
    SetActive(false);
    GetOverlayApp()->GetClient()->GetBrowser()->Reload();
    Initialize();
    SetInGame(true);
    m_pOverlay->ExecuteAsync("enterGame");
    SetActive(true);
}

void OverlayService::Initialize() noexcept
{
    m_pOverlay->ExecuteAsync("init");
}

void OverlayService::SetActive(bool aActive) noexcept
{
    if (!m_inGame)
        return;
    if (m_active == aActive)
        return;

    m_active = aActive;

    m_pOverlay->ExecuteAsync(m_active ? "activate" : "deactivate");
}

bool OverlayService::GetActive() const noexcept
{
    return m_active;
}

void OverlayService::SetInGame(bool aInGame) noexcept
{
    if (m_inGame == aInGame)
        return;
    m_inGame = aInGame;

    if (m_inGame)
    {
        SetVersion(Gardner::kEdition);
        m_pOverlay->ExecuteAsync("enterGame");
    }
    else
    {
        m_pOverlay->ExecuteAsync("exitGame");
        // TODO: this does nothing, since m_inGame is false
        SetActive(false);
    }
}

bool OverlayService::GetInGame() const noexcept
{
    return m_inGame;
}

void OverlayService::SetVersion(const std::string& acVersion)
{
    if (!m_pOverlay)
        return;

    auto pArguments = CefListValue::Create();

    pArguments->SetString(0, acVersion);
    m_pOverlay->ExecuteAsync("setVersion", pArguments);
}

void OverlayService::SendSystemMessage(const std::string& acMessage)
{
    if (!m_pOverlay)
        return;

    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, kSystemMessage);
    pArguments->SetString(1, acMessage);

    m_pOverlay->ExecuteAsync("message", pArguments);
}

void OverlayService::SetPlayerHealthPercentage(uint32_t aFormId) const noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    if (!pActor)
    {
        spdlog::error("{}: cannot find actor for form id {:X}", __FUNCTION__, aFormId);
        return;
    }

    float percentage = CalculateHealthPercentage(pActor);

    auto view = m_world.view<FormIdComponent, PlayerComponent>();
    auto entityIt = std::find_if(view.begin(), view.end(), [view, aFormId](auto aEntity) { return view.get<FormIdComponent>(aEntity).Id == aFormId; });

    if (entityIt == view.end())
    {
        spdlog::error("{}: cannot find player entity for form id {:X}", __FUNCTION__, aFormId);
        return;
    }

    const auto& playerComponent = view.get<PlayerComponent>(*entityIt);

    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, playerComponent.Id);
    pArguments->SetDouble(1, static_cast<double>(percentage));
    m_pOverlay->ExecuteAsync("setHealth", pArguments);
}

namespace
{
bool ReadyForTravel(PlayerCharacter* apPlayer) noexcept
{
    auto* ui = UI::Get();
    return apPlayer && apPlayer->parentCell && apPlayer->parentCell->IsAttached() && !apPlayer->IsDead() &&
           !apPlayer->actorState.IsBleedingOut() && !apPlayer->IsStillLoading() && ui &&
           !ui->GetMenuOpen(BSFixedString("Loading Menu")) && !ui->GetMenuOpen(BSFixedString("Main Menu")) &&
           !ui->GetMenuOpen(BSFixedString("ContainerMenu")) && !ui->GetMenuOpen(BSFixedString("Journal Menu"));
}

int32_t ReadOwnQuest(const Gardner::Story::Check& acCheck) noexcept
{
    return World::Get().GetStoryService().Answer(acCheck);
}

bool OpenedByOwnStory(uint32_t aCell, uint32_t aWorld) noexcept
{
    return Gardner::Opened(Gardner::Places::Closed, Gardner::Places::Checks, aCell, aWorld, ReadOwnQuest);
}

// Tells a player what keeps them where they are, or nothing if they can leave.
const char* ReasonToStay(PlayerCharacter* apPlayer) noexcept
{
    const auto* pCell = apPlayer->parentCell;
    const uint32_t cell = pCell->formID, world = pCell->worldspace ? pCell->worldspace->formID : 0;
    const auto* pScene = apPlayer->GetCurrentScene();
    // This one only says whether a script has switched travel off. IsFastTravelEnabled may count the place as well.
    const void* pTravel = World::Get().ctx().at<PapyrusService>().Get("Game", "IsFastTravelControlsEnabled");

    Gardner::Departure from;
    from.Needed = Gardner::Needed(Gardner::Places::Held, Gardner::Places::Checks, cell, world, ReadOwnQuest);
    from.Scene = (pScene && pScene->isPlaying) || !BSInputEnableManager::IsMovementControlsEnabled();
    from.Fight = apPlayer->IsInCombat();
    from.Forbidden = pTravel && !GlobalPapyrusFunction<bool>(pTravel)();
    from.Stranded = Gardner::Stranded(Gardner::Places::Closed, Gardner::Places::Checks, cell, world, ReadOwnQuest);
    switch (Gardner::Leave(from))
    {
    case Gardner::Refusal::None: break;
    case Gardner::Refusal::Story: return "Your own story needs you here right now.";
    case Gardner::Refusal::Scene: return "Wait for the scene to end before teleporting.";
    case Gardner::Refusal::Fight: return "Finish the fight before teleporting.";
    case Gardner::Refusal::Forbidden: return "The game does not allow travel right now.";
    }
    return nullptr;
}

Gardner::Spot SpotIn(const TESObjectCELL* apCell, const NiPoint3& acPosition) noexcept
{
    return {apCell->worldspace ? apCell->worldspace->formID : apCell->formID, acPosition.x, acPosition.y, acPosition.z};
}

// What the way to a friend costs from here. Whoever has got into a place of somebody else's story gets out of it for free,
// because without gold they would be locked in.
int32_t FareFrom(PlayerCharacter* apPlayer) noexcept
{
    const auto* pCell = apPlayer->parentCell;
    if (auto* pKey = TESForm::GetById(Gardner::TownHomeKey(pCell->formID)); pKey && !apPlayer->GetItemCountInInventory(pKey))
        return 0;
    return Gardner::Stranded(Gardner::Places::Closed, Gardner::Places::Checks, pCell->formID, pCell->worldspace ? pCell->worldspace->formID : 0, ReadOwnQuest) ?
               0 : Gardner::Travel::kFare;
}

// To the other end of the same room is no journey. Somebody may only stand behind a gate.
// Outdoors the border of a cell can lie between the two.
bool IsNear(const PlayerCharacter* apPlayer, const uint32_t aCell, const uint32_t aWorld, const glm::vec3& acPosition) noexcept
{
    return SpotIn(apPlayer->parentCell, apPlayer->position).Away({aWorld ? aWorld : aCell, acPosition.x, acPosition.y, acPosition.z}) < 1024.f * 1024.f;
}

// Tells a player that they can't pay for the way, or nothing if they can.
std::string TooPoor(PlayerCharacter* apPlayer, const int32_t aFare) noexcept
{
    const int32_t gold = aFare ? apPlayer->GetGoldAmount() : 0;
    return gold < aFare ? fmt::format("Travelling to a friend costs {} gold, and you have {}.", aFare, gold) : std::string{};
}
}

// The way is paid at one moment only, when the traveller stands beside the friend. Whatever stops them before that costs nothing.
void OverlayService::WatchTravel() noexcept
{
    if (!m_travel.Pending && !m_travel.Destination)
        return;
    using Gardner::Travel;
    auto* player = PlayerCharacter::Get();
    const auto stand = !ReadyForTravel(player) ? Travel::Stand::Busy :
                       m_travel.Reached(SpotIn(player->parentCell, player->position)) ? Travel::Stand::There : Travel::Stand::Elsewhere;
    const auto state = m_travel.Poll(Gardner::Travel::Clock::now(), stand, Gardner::g_boundary.Capture());
    if (state == Travel::Result::Timeout)
    {
        SendSystemMessage("Teleport could not be confirmed. Wait until both players have loaded and try once.");
        spdlog::info("Gardner travel timed out");
    }
    else if (state == Travel::Result::Arrived)
    {
        const int32_t before = player->GetGoldAmount();
        const int32_t fare = std::min(m_travel.TakeFare(), before);
        spdlog::info("Gardner travel destination cell ready, {} gold due", fare);
        if (fare > 0)
        {
            player->PayGold(fare);
            if (player->GetGoldAmount() == before - fare)
                Utils::ShowHudMessage(String(fmt::format("You paid {} gold for the journey.", fare)));
            else
                spdlog::warn("Gardner travel could not confirm the payment. No retry.");
        }
        m_world.ctx().at<AutosaveService>().Note();
    }
}

void OverlayService::OnUpdate(const UpdateEvent&) noexcept
{
    WatchTravel();
    RunDebugDataUpdates();
    RunPlayerHealthUpdates();
    RunPartyOptionUpdates();
}

void OverlayService::OnConnectedEvent(const ConnectedEvent& acEvent) noexcept
{
    m_pOverlay->ExecuteAsync("connect");
    m_partyOptions.reset();

    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, acEvent.PlayerId);
    m_pOverlay->ExecuteAsync("setLocalPlayerId", pArguments);
}

void OverlayService::OnDisconnectedEvent(const DisconnectedEvent& acEvent) noexcept
{
    m_travel.Reset();
    auto pArguments = CefListValue::Create();
    pArguments->SetBool(0, acEvent.Returns);
    m_pOverlay->ExecuteAsync("disconnect", pArguments);
}

void OverlayService::OnWaitingFor3DRemoved(entt::registry& aRegistry, entt::entity aEntity) const noexcept
{
    if (!m_transport.IsOnline() || !m_pOverlay || !m_world.all_of<FormIdComponent>(aEntity))
        return;
    const auto* pPlayerComponent = m_world.try_get<PlayerComponent>(aEntity);
    if (!pPlayerComponent)
        return;

    const auto& formIdComponent = m_world.get<FormIdComponent>(aEntity);

    Actor* pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
    if (!pActor)
    {
        spdlog::error("{}: cannot find actor for form id {:X}", __FUNCTION__, formIdComponent.Id);
        return;
    }

    // Their figure goes by the name that the party menu shows. The host can give another one than that of the character.
    const auto& players = m_world.GetPartyService().GetPlayers();
    auto* pNpc = Cast<TESNPC>(pActor->baseForm);
    if (const auto player = players.find(pPlayerComponent->Id); pNpc && pNpc->IsTemporary() && player != players.end() && !player->second.empty())
        pNpc->fullName.value = BSFixedString(player->second.c_str());

    float percentage = CalculateHealthPercentage(pActor);

    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, pPlayerComponent->Id);
    pArguments->SetInt(1, static_cast<int>(percentage));

    m_pOverlay->ExecuteAsync("setPlayer3dLoaded", pArguments);
}

void OverlayService::OnPlayerComponentRemoved(entt::registry& aRegistry, entt::entity aEntity) const noexcept
{
    if (!m_transport.IsOnline() || !m_pOverlay)
        return;
    const auto& playerComponent = m_world.get<PlayerComponent>(aEntity);

    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, playerComponent.Id);

    m_pOverlay->ExecuteAsync("setPlayer3dUnloaded", pArguments);
}

void OverlayService::OnChatMessageReceived(const NotifyChatMessageBroadcast& acMessage) noexcept
{
    if (acMessage.MessageType == kSystemMessage && acMessage.ChatMessage.starts_with("Gardner session ends in ") &&
        m_transport.IsOnline() && PlayerCharacter::Get())
        Utils::ShowHudMessage(acMessage.ChatMessage);
    if (!m_pOverlay)
        return;

    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, (int)acMessage.MessageType);
    pArguments->SetString(1, acMessage.ChatMessage.c_str());
    pArguments->SetString(2, acMessage.PlayerName.c_str());

    m_pOverlay->ExecuteAsync("message", pArguments);
}

void OverlayService::OnPlayerDialogue(const NotifyPlayerDialogue& acMessage) noexcept
{
    if (!m_pOverlay)
        return;

    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, kPlayerDialogue);
    pArguments->SetString(1, acMessage.Text.c_str());
    pArguments->SetString(2, acMessage.Name.c_str());

    m_pOverlay->ExecuteAsync("message", pArguments);
}

void OverlayService::OnConnectionError(const ConnectionErrorEvent& acConnectedEvent) const noexcept
{
    auto pArgs = CefListValue::Create();
    pArgs->SetString(0, acConnectedEvent.ErrorDetail.c_str());
    m_pOverlay->ExecuteAsync("triggerError", pArgs);
}

void OverlayService::OnPlayerJoined(const NotifyPlayerJoined& acMessage) noexcept
{
    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, acMessage.PlayerId);
    pArguments->SetString(1, acMessage.Username.c_str());
    pArguments->SetInt(2, acMessage.Level);

    String cellName = GetCellName(acMessage.WorldSpaceId, acMessage.CellId);
    pArguments->SetString(3, cellName.c_str());

    m_pOverlay->ExecuteAsync("playerConnected", pArguments);
}

void OverlayService::OnPlayerLeft(const NotifyPlayerLeft& acMessage) noexcept
{
    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, acMessage.PlayerId);
    pArguments->SetString(1, acMessage.Username.c_str());
    m_pOverlay->ExecuteAsync("playerDisconnected", pArguments);
}

void OverlayService::OnPlayerLevel(const NotifyPlayerLevel& acMessage) noexcept
{
    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, acMessage.PlayerId);
    pArguments->SetInt(1, acMessage.NewLevel);
    m_pOverlay->ExecuteAsync("setLevel", pArguments);
}

void OverlayService::OnPlayerCellChanged(const NotifyPlayerCellChanged& acMessage) const noexcept
{
    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, acMessage.PlayerId);
    String cellName = GetCellName(acMessage.WorldSpaceId, acMessage.CellId);
    pArguments->SetString(1, cellName.c_str());
    m_pOverlay->ExecuteAsync("setCell", pArguments);
}

void OverlayService::RequestTeleport(uint32_t aTarget) noexcept
{
    if (!m_transport.IsConnected() || !aTarget || aTarget == m_transport.GetLocalPlayerId())
        return;
    auto* player = PlayerCharacter::Get();
    if (!ReadyForTravel(player))
    {
        SendSystemMessage("Wait for loading and recovery to finish before teleporting.");
        return;
    }
    if (const char* pReason = ReasonToStay(player))
    {
        SendSystemMessage(pReason);
        spdlog::info("Gardner travel not requested: {}", pReason);
        return;
    }
    const auto* pFriend = m_world.GetCharacterService().ResolveRemotePlayer(aTarget);
    const auto* pThere = pFriend ? pFriend->parentCell : nullptr;
    const bool beside = pThere && IsNear(player, pThere->formID, pThere->worldspace ? pThere->worldspace->formID : 0, pFriend->position);
    if (const auto poor = TooPoor(player, beside ? 0 : FareFrom(player)); !poor.empty())
    {
        SendSystemMessage(poor);
        spdlog::info("Gardner travel not requested, not enough gold");
        return;
    }
    TeleportRequest request{};
    request.PlayerId = aTarget;
    request.Ticket = m_travel.Begin(Gardner::Travel::Clock::now(), player->parentCell->formID, Gardner::g_boundary.Capture());
    if (!request.Ticket)
        return;
    if (!m_transport.Send(request))
    {
        m_travel.Reset();
        return;
    }
    spdlog::info("Gardner travel requested");
}

void OverlayService::OnNotifyTeleport(const NotifyTeleport& acMessage) noexcept
{
    auto* player = PlayerCharacter::Get();
    const auto now = Gardner::Travel::Clock::now();
    const auto session = Gardner::g_boundary.Capture();
    const uint32_t origin = ReadyForTravel(player) ? player->parentCell->formID : 0;
    if (!m_transport.IsConnected() || !m_travel.Consume(now, acMessage.Ticket, origin, session))
        return;

    const auto& pos = acMessage.Position;
    auto& mods = m_world.GetModSystem();
    const uint32_t cellId = acMessage.CellId ? mods.GetGameId(acMessage.CellId) : 0;
    const uint32_t worldId = acMessage.WorldSpaceId ? mods.GetGameId(acMessage.WorldSpaceId) : 0;
    if (!cellId || (acMessage.WorldSpaceId && !worldId) || !Gardner::ValidPose(pos.x, pos.y, pos.z, 0.f, 0.f, 0.f))
    {
        SendSystemMessage("Destination unavailable. Wait for the other player to finish loading.");
        spdlog::info("Gardner travel declined destination");
        return;
    }
    // A fight or a scene may have begun since the click.
    if (const char* pReason = ReasonToStay(player))
    {
        SendSystemMessage(pReason);
        spdlog::info("Gardner travel not started: {}", pReason);
        return;
    }
    if (!OpenedByOwnStory(cellId, worldId))
    {
        SendSystemMessage("Only your own story can take you to that place.");
        spdlog::info("Gardner travel declined a place that the own story has not opened");
        return;
    }
    // The gold can have gone since the click as well.
    const int32_t fare = IsNear(player, cellId, worldId, pos) ? 0 : FareFrom(player);
    if (const auto poor = TooPoor(player, fare); !poor.empty())
    {
        SendSystemMessage(poor);
        spdlog::info("Gardner travel not started, not enough gold");
        return;
    }

    auto* cell = Cast<TESObjectCELL>(TESForm::GetById(cellId));
    if (!cell && worldId)
    {
        if (auto* space = Cast<TESWorldSpace>(TESForm::GetById(worldId)))
        {
            const auto grid = GridCellCoords::CalculateGridCellCoords(pos);
            cell = space->LoadCell(grid.X, grid.Y);
        }
    }
    if (!cell || cell->formID != cellId || (cell->worldspace ? cell->worldspace->formID : 0) != worldId ||
        !Gardner::g_boundary.Current(session) || !ReadyForTravel(player) || player->parentCell->formID != origin)
    {
        SendSystemMessage("Teleport cancelled because the location changed or could not load.");
        spdlog::info("Gardner travel cancelled during load");
        return;
    }
    const glm::vec3 delta = glm::vec3(pos) - glm::vec3(player->position);
    if (cell == player->parentCell && glm::dot(delta, delta) < 96.f * 96.f)
    {
        SendSystemMessage("You are already next to that player.");
        return;
    }

    // Position packets truncate the fractional part. Do not start the move below
    // the target's feet. No second correction or blind retry on a slow cell load.
    NiPoint3 arrival = pos;
    arrival.z += 4.f;
    m_travel.Moving(now, cellId, SpotIn(player->parentCell, player->position), SpotIn(cell, arrival), fare);
    spdlog::info("Gardner travel started");
    player->MoveTo(cell, arrival);
}

void OverlayService::OnNotifyPlayerHealthUpdate(const NotifyPlayerHealthUpdate& acMessage) noexcept
{
    if (!m_pOverlay || !std::isfinite(acMessage.Percentage))
        return;
    const float percentage = std::clamp(acMessage.Percentage, 0.f, 100.f);

    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, acMessage.PlayerId);
    pArguments->SetDouble(1, static_cast<double>(percentage));
    // The group view may be created after the spawn callback. A health
    // notification alone does not set its isLoaded flag. Reassert it only
    // for an actual, fully loaded remote player, never a distant party member.
    auto players = m_world.view<PlayerComponent, FormIdComponent, RemoteComponent>(entt::exclude<WaitingFor3D>);
    for (auto entity : players)
    {
        if (players.get<PlayerComponent>(entity).Id != acMessage.PlayerId)
            continue;
        auto* actor = Cast<Actor>(TESForm::GetById(players.get<FormIdComponent>(entity).Id));
        if (actor && actor->GetExtension()->IsRemotePlayer() && !actor->IsStillLoading() && actor->GetNiNode() &&
            !actor->IsDisabled() && !actor->IsDeleted())
            m_pOverlay->ExecuteAsync("setPlayer3dLoaded", pArguments->Copy());
        break;
    }
    m_pOverlay->ExecuteAsync("setHealth", pArguments);
}

void OverlayService::OnPartyJoinedEvent(const PartyJoinedEvent& acEvent) noexcept
{
    if (acEvent.IsLeader)
        m_world.GetOverlayService().GetOverlayApp()->ExecuteAsync("partyCreated");
}

void OverlayService::OnPartyLeftEvent(const PartyLeftEvent& acEvent) noexcept
{
    m_world.GetOverlayService().GetOverlayApp()->ExecuteAsync("partyLeft");
}

void OverlayService::RunPartyOptionUpdates() noexcept
{
    const auto& steps = m_world.ctx().at<StepService>();
    const std::array options{m_world.ctx().at<MapService>().IsSharing(), !steps.IsOff(), steps.IsAnywhere() && !steps.IsOff()};
    if (!m_transport.IsOnline() || m_partyOptions == options)
        return;
    m_partyOptions = options;
    auto pArguments = CefListValue::Create();
    for (size_t i = 0; i < options.size(); ++i)
        pArguments->SetBool(i, options[i]);
    m_pOverlay->ExecuteAsync("partyOptions", pArguments);
}

void OverlayService::RunDebugDataUpdates() noexcept
{
    static std::chrono::steady_clock::time_point lastSendTimePoint;
    constexpr auto cDelayBetweenUpdates = 1000ms;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSendTimePoint < cDelayBetweenUpdates)
        return;

    lastSendTimePoint = now;

    auto internalStats = m_transport.GetStatistics();
    auto steamStats = m_transport.GetConnectionStatus();

    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, steamStats.m_flOutPacketsPerSec);
    pArguments->SetInt(1, steamStats.m_flInPacketsPerSec);
    pArguments->SetInt(2, steamStats.m_nPing);
    pArguments->SetInt(3, 0);
    pArguments->SetInt(4, internalStats.SentBytes);
    pArguments->SetInt(5, internalStats.RecvBytes);

    m_pOverlay->ExecuteAsync("debugData", pArguments);
}

// A new party member can miss the initial UI event. A bounded heartbeat
// supplies a fresh sample even if the character has stayed at full health.
void OverlayService::RunPlayerHealthUpdates() noexcept
{
    auto* pPlayer = PlayerCharacter::Get();
    if (!m_transport.IsOnline() || !m_world.GetPartyService().IsInParty() || !pPlayer ||
        !pPlayer->parentCell || pPlayer->IsStillLoading())
        return;

    static std::chrono::steady_clock::time_point lastSendTimePoint;
    constexpr auto cDelayBetweenUpdates = 500ms;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSendTimePoint < cDelayBetweenUpdates)
        return;

    lastSendTimePoint = now;

    const float newPercentage = CalculateHealthPercentage(pPlayer);

    RequestPlayerHealthUpdate request{};
    request.Percentage = newPercentage;

    m_transport.Send(request);
}
