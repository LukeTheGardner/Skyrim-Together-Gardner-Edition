#include <Services/RideService.h>
#include <Services/CharacterService.h>
#include <Services/PlayerService.h>
#include <Services/TradeService.h>
#include <Services/PartyDropService.h>
#include <Services/ImguiService.h>
#include <Services/PlaytestService.h>
#include <BSGraphics/BSGraphicsRenderer.h>
#include <Components.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESRace.h>
#include <ExtraData/ExtraData.h>
#include <Games/ActorExtension.h>
#include <Interface/UI.h>
#include <Games/Skyrim/Interface/Menus/HUDMenuUtils.h>
#include <Gardner/PartyDrop.h>
#include <Gardner/Furniture.h>
#include <Messages/RequestRideSeat.h>
#include <Messages/NotifyRideSeat.h>
#include <PlayerCharacter.h>
#include <World.h>
#include <imgui.h>

using Gardner::RideOp;

RideService::RideService(World& world, entt::dispatcher& dispatcher, TransportService& transport) noexcept
    : m_world(world), m_transport(transport)
{
    m_update = dispatcher.sink<UpdateEvent>().connect<&RideService::OnUpdate>(this);
    m_notify = dispatcher.sink<NotifyRideSeat>().connect<&RideService::OnSeat>(this);
    m_disconnect = dispatcher.sink<DisconnectedEvent>().connect<&RideService::OnDisconnect>(this);
    m_draw = m_world.ctx().at<ImguiService>().OnDraw.connect<&RideService::OnDraw>(this);
}

void RideService::Message(const char* text) noexcept
{
    m_world.GetOverlayService().SendSystemMessage(text);
}

void RideService::Clear() noexcept
{
    m_seat = {};
    m_until = m_pulse = m_sample = m_handle = 0;
    m_preview = m_joining = false;
    std::scoped_lock guard(m_lock);
    m_visible = false;
}

void RideService::OnDisconnect(const DisconnectedEvent&) noexcept
{
    Clear();
    m_last = 0;
}

bool RideService::Send(RideOp op) noexcept
{
    if (!m_transport.IsOnline() || !Gardner::g_boundary.Current(m_session))
        return false;
    RequestRideSeat msg;
    msg.Op = op;
    msg.Seat = m_seat;
    msg.Sequence = ++m_sequence;
    return m_transport.Send(msg);
}

Actor* RideService::Resolve() noexcept
{
    auto& party = m_world.GetPartyService();
    const auto me = m_transport.GetLocalPlayerId();
    const bool driver = me == m_seat.Driver;
    auto* player = PlayerCharacter::Get();
    auto* window = BSGraphics::GetMainWindow();
    auto* ui = UI::Get();
    if (!m_transport.IsOnline() || !Gardner::g_boundary.Current(m_session) ||
        !player || !player->parentCell || !player->parentCell->IsAttached() ||
        !window || !window->IsForeground() || !ui || PlaytestService::Writing() ||
        !party.IsInParty() || !party.GetMembershipId() || (!driver && me != m_seat.Passenger) ||
        party.GetMembershipId() != (driver ? m_seat.DriverMember : m_seat.PassengerMember) ||
        m_world.ctx().at<TradeService>().IsTrading() || m_world.ctx().at<PlayerService>().IsRescuing() ||
        m_world.ctx().at<PartyDropService>().IsBusy())
        return nullptr;
    for (const auto* menu : {"Main Menu", "Loading Menu", "ContainerMenu", "InventoryMenu", "Dialogue Menu", "Console", "MapMenu"})
        if (ui->GetMenuOpen(BSFixedString(menu)))
            return nullptr;
    auto& actors = m_world.GetCharacterService();
    const auto& ride = actors.RecentRide();
    if (driver && (!ride.Ridden || ride.Dismounted || ride.Authority != m_seat.Authority || ride.NetworkId != m_seat.Horse))
        return nullptr;
    const auto id = Utils::FindEntityByServerId(m_seat.Horse);
    if (!id || !m_world.all_of<FormIdComponent>(*id))
        return nullptr;
    const auto ref = m_world.get<FormIdComponent>(*id).Id;
    const auto* local = m_world.try_get<LocalComponent>(*id);
    const auto* remote = m_world.try_get<RemoteComponent>(*id);
    if (driver ? !local || remote || ride.Horse != ref || local->OwnershipEpoch != m_seat.Authority :
                 !remote || local || remote->CachedRefId != ref || remote->OwnershipEpoch != m_seat.Authority)
        return nullptr;
    auto* horse = Cast<Actor>(TESForm::GetById(ref));
    if (!horse || horse->formID != ref || !horse->IsMount() || !horse->race || horse->race->formID != 0x131FD ||
        horse->GetCommandingActor() || horse->GetCurrentScene() || horse->extraData.HasQuestObjectAlias() ||
        horse->extraData.Contains(ExtraDataType::AliasInstanceArray) || horse->GetExtension()->IsPlayer())
        return nullptr;
    for (auto* actor : {horse, static_cast<Actor*>(player)})
        if (actor->parentCell != player->parentCell || actor->IsDeleted() || actor->IsDisabled() ||
            actor->IsStillLoading() || !actor->GetNiNode() || actor->IsDead() || actor->IsInCombat() ||
            actor->actorState.IsBleedingOut())
            return nullptr;
    if (!Gardner::WithinReach(player->position, horse->position, 250.f))
        return nullptr;
    if (m_seat.Id)
    {
        const auto partner = driver ? m_seat.Passenger : m_seat.Driver;
        const auto& roster = party.GetPartyMembers();
        if (std::find(roster.begin(), roster.end(), partner) == roster.end())
            return nullptr;
        auto* other = actors.ResolveRemotePlayer(partner);
        if (!other || other->parentCell != player->parentCell || other->IsDead() ||
            !Gardner::WithinReach(other->position, horse->position, 250.f))
            return nullptr;
    }
    const auto handle = horse->GetHandle().handle.iBits;
    if (!handle || (m_handle && handle != m_handle))
        return nullptr;
    m_handle = handle;
    return horse;
}

void RideService::Command(std::string_view args) noexcept
{
    if (args == "leave")
    {
        if (m_seat.Id)
            Send(RideOp::Leave);
        Clear();
        return Message("Seat preview cleared. Normal riding is unchanged.");
    }
    if (args == "join" && m_seat.Id && !m_preview && !m_joining && m_seat.Passenger == m_transport.GetLocalPlayerId())
    {
        if (Resolve() && Send(RideOp::Join))
        {
            m_joining = true;
            return Message("Requested the passenger preview. Stay beside the horse.");
        }
        return Message("Seat no longer available.");
    }
    if (args != "offer" || m_seat.Driver)
        return Message("Seat preview only. Use /ride offer while riding, /ride join to measure, /ride leave to clear.");
    const auto& ride = m_world.GetCharacterService().RecentRide();
    if (!ride.Authority || !ride.Ridden || ride.Dismounted)
        return Message("Mount an ordinary horse after forming a party first.");
    m_session = Gardner::g_boundary.Capture();
    auto view = m_world.view<LocalComponent, FormIdComponent>();
    for (auto e : view)
    {
        if (view.get<FormIdComponent>(e).Id != 0x14)
            continue;
        const auto& owner = view.get<LocalComponent>(e);
        m_seat = {0, m_world.GetPartyService().GetMembershipId(), 0, ride.NetworkId, ride.Authority,
                  m_transport.GetLocalPlayerId(), owner.Id, owner.OwnershipEpoch};
        if (Resolve() && Send(RideOp::Offer))
        {
            m_until = m_world.GetTick() + 3000;
            return Message("Requested a seat preview for your nearby teammate. No physical boarding.");
        }
        break;
    }
    Clear();
    Message("Seat unavailable. Check party, horse and combat state.");
}

void RideService::OnSeat(const NotifyRideSeat& msg) noexcept
{
    const auto& seat = msg.Seat;
    if (!seat.Id || !m_transport.IsOnline())
        return;
    if (msg.Op == RideOp::Open && seat.Id > m_last)
    {
        const bool driver = seat.Driver == m_transport.GetLocalPlayerId();
        if (driver)
        {
            auto proof = seat;
            proof.Id = proof.PassengerMember = proof.Passenger = proof.PassengerActor = proof.PassengerEpoch = 0;
            if (m_seat != proof || !Gardner::g_boundary.Current(m_session))
                return;
        }
        else if (m_seat.Driver || seat.Passenger != m_transport.GetLocalPlayerId())
            return;
        else
            m_session = Gardner::g_boundary.Capture();
        m_seat = seat;
        m_last = seat.Id;
        if (!Resolve())
        {
            Send(RideOp::Leave);
            return Clear();
        }
        m_until = m_world.GetTick() + 15000;
        return Message(driver ? "Seat preview offered for 15 seconds." :
                       "Type /ride join to preview the rear seat. This will not move you.");
    }
    if (m_seat != seat)
        return;
    if (msg.Op == RideOp::Closed)
    {
        Clear();
        return Message("Seat preview ended.");
    }
    if (msg.Op == RideOp::Preview && !m_preview && (m_joining || seat.Driver == m_transport.GetLocalPlayerId()) && Resolve())
    {
        m_preview = true;
        m_until = m_world.GetTick() + 60000;
        Message("Rear seat measurement active. Use /ride leave to exit.");
    }
}

void RideService::OnUpdate(const UpdateEvent&) noexcept
{
    if (!m_until)
        return;
    const auto now = m_world.GetTick();
    if (now >= m_until || !Gardner::g_boundary.Current(m_session))
    {
        if (m_seat.Id)
            Send(RideOp::Leave);
        else
            Message("Seat preview was not confirmed.");
        return Clear();
    }
    if (!m_seat.Id)
        return;
    auto* horse = Resolve();
    if (!horse)
    {
        Send(RideOp::Leave);
        return Clear();
    }
    if (now >= m_pulse && (m_preview || m_seat.Driver == m_transport.GetLocalPlayerId()))
    {
        m_pulse = now + 900;
        if (!Send(RideOp::Heartbeat))
            return Clear();
    }
    if (!m_preview)
        return;
    if (now >= m_sample)
    {
        m_sample = now + 500;
        LogSeat(horse);
    }
    NiPoint3 point{}, screen{};
    point.z = horse->position.z + 100.f;
    const bool visible = Gardner::SeatProjection(horse->position.x, horse->position.y, point.z, horse->rotation.z, point.x, point.y) &&
                         HUDMenuUtils::WorldPtToScreenPt3(point, screen) &&
                         screen.x > 0.f && screen.x < 1.f && screen.y > 0.f && screen.y < 1.f;
    std::scoped_lock guard(m_lock);
    m_visible = visible;
    m_x = screen.x;
    m_y = 1.f - screen.y;
}

// Where the rider and the saddle really are on this PC. A passenger seat has to be built on these numbers. Reads only.
void RideService::LogSeat(Actor* apHorse) const noexcept
{
    const bool driving = m_seat.Driver == m_transport.GetLocalPlayerId();
    Actor* pRider = driving ? PlayerCharacter::Get() : m_world.GetCharacterService().ResolveRemotePlayer(m_seat.Driver);
    const auto from = [&](const NiPoint3& acPoint)
    {
        const auto at = Gardner::FromHorse(acPoint.x - apHorse->position.x, acPoint.y - apHorse->position.y,
                                           acPoint.z - apHorse->position.z, apHorse->rotation.z);
        return fmt::format("{:.0f}/{:.0f}/{:.0f}", at.Forward, at.Right, at.Up);
    };
    const auto node = [&](Actor* apActor, const char* acpName) -> std::string
    {
        auto* pRoot = apActor ? apActor->GetNiNode() : nullptr;
        BSFixedString name(acpName);
        const auto* pNode = pRoot ? pRoot->GetByName(name) : nullptr;
        return pNode ? from(pNode->worldTranslate) : "none";
    };
    spdlog::info("Seat sample driving {} horse {:.0f},{:.0f},{:.0f} heading {:.2f} saddle {} rider {} pelvis {}", driving, apHorse->position.x,
                 apHorse->position.y, apHorse->position.z, apHorse->rotation.z, node(apHorse, "SaddleBone"),
                 pRider ? from(pRider->position) : "none", node(pRider, "NPC Pelvis [Pelv]"));
}

void RideService::OnDraw() noexcept
{
    std::scoped_lock guard(m_lock);
    if (!m_visible)
        return;
    const auto size = ImGui::GetIO().DisplaySize;
    const ImVec2 center{m_x * size.x, m_y * size.y};
    auto* draw = ImGui::GetForegroundDrawList();
    draw->AddCircle(center, 6.f, IM_COL32(255, 210, 96, 255), 16, 2.f);
    draw->AddText({center.x + 10.f, center.y - 8.f}, IM_COL32(255, 230, 167, 255), "Seat preview");
}
