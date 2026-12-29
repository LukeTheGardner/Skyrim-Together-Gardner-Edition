#include <Services/RideService.h>
#include <Components.h>
#include <GameServer.h>
#include <World.h>
#include <Gardner/PartyDrop.h>
#include <Gardner/Furniture.h>
#include <Events/UpdateEvent.h>
#include <Events/PlayerLeaveEvent.h>
#include <Messages/NotifyMount.h>
#include <Messages/RequestRideSeat.h>
#include <Messages/NotifyRideSeat.h>

using Gardner::RideOp;

RideService::RideService(World& world, entt::dispatcher& dispatcher) noexcept : m_world(world)
{
    m_request = dispatcher.sink<PacketEvent<RequestRideSeat>>().connect<&RideService::OnRequest>(this);
    m_update = dispatcher.sink<UpdateEvent>().connect<&RideService::OnUpdate>(this);
    m_leave = dispatcher.sink<PlayerLeaveEvent>().connect<&RideService::OnLeave>(this);
}

bool RideService::JustTold(const NotifyMount& mount) const noexcept
{
    const auto it = m_told.find({mount.RiderId, mount.RiderOwnershipEpoch, mount.MountId, mount.MountOwnershipEpoch});
    return it != m_told.end() && GameServer::Get()->GetTick() - it->second < Gardner::Saddle::kSameNews;
}

void RideService::Mounted(Player* player, const NotifyMount& mount) noexcept
{
    // Once somebody changes the horse, or a horse its rider, the ride before is news again.
    const auto now = GameServer::Get()->GetTick();
    std::erase_if(m_told, [&](const auto& acTold)
    {
        return acTold.first[0] == mount.RiderId || acTold.first[2] == mount.MountId || now - acTold.second >= Gardner::Saddle::kSameNews;
    });
    m_told[{mount.RiderId, mount.RiderOwnershipEpoch, mount.MountId, mount.MountOwnershipEpoch}] = now;

    // Record a native success only after the existing authority transfer.
    if (!player->GetCharacter() || static_cast<uint32_t>(*player->GetCharacter()) != mount.RiderId)
        return End(mount.MountId);
    if (const auto last = m_mounts.find(player->GetId()); last != m_mounts.end() && last->second.Binding.Horse != mount.MountId)
        End(last->second.Binding.Horse);
    std::erase_if(m_mounts, [&](const auto& acRide) { return acRide.second.Binding.Horse == mount.MountId; });
    auto& record = m_mounts[player->GetId()];
    record = {};
    auto& seat = record.Binding;
    seat.Driver = player->GetId();
    seat.DriverActor = mount.RiderId;
    seat.DriverEpoch = mount.RiderOwnershipEpoch;
    seat.Horse = mount.MountId;
    seat.Authority = mount.MountOwnershipEpoch;
    seat.DriverMember = player->GetParty().MembershipId;
    record.Saddle.At = now;
}

void RideService::End(const uint32_t aHorse) noexcept
{
    std::erase_if(m_mounts, [&](const auto& acRide) { return acRide.second.Binding.Horse == aHorse; });
    m_world.GetCharacterService().HideHorse(static_cast<entt::entity>(aHorse));
}

// What the latest movement since they mounted shows. Nothing if there was none.
std::optional<bool> RideService::Sits(const Mount& acRecord) const noexcept
{
    const auto& seat = acRecord.Binding;
    const auto& rider = m_world.get<MovementComponent>(static_cast<entt::entity>(seat.DriverActor));
    const auto& horse = m_world.get<MovementComponent>(static_cast<entt::entity>(seat.Horse));
    if (rider.SampleEpoch != seat.DriverEpoch || rider.ReceivedAt <= acRecord.Saddle.At)
        return std::nullopt;
    // Only two positions from the same moment can be compared.
    const auto apart = std::max(rider.ReceivedAt, horse.ReceivedAt) - std::min(rider.ReceivedAt, horse.ReceivedAt);
    if (horse.ReceivedAt > acRecord.Saddle.At && apart < 500 && !Gardner::WithinReach(horse.Position, rider.Position, 1000.f))
        return false;
    const auto pose = Gardner::ReadPose(rider.Variables);
    return pose == Gardner::Pose::Unknown ? std::nullopt : std::optional(pose == Gardner::Pose::Mounted);
}

void RideService::ReviewRides(const uint64_t aNow) noexcept
{
    Vector<uint32_t> over;
    for (auto& [id, record] : m_mounts)
    {
        const auto& seat = record.Binding;
        const auto horse = static_cast<entt::entity>(seat.Horse);
        const auto rider = static_cast<entt::entity>(seat.DriverActor);
        const auto* pPlayer = m_world.GetPlayerManager().GetById(id);
        const bool bound = m_world.valid(horse) && m_world.valid(rider) && m_world.all_of<OwnerComponent, MovementComponent>(horse) &&
                           m_world.all_of<OwnerComponent, MovementComponent>(rider) && m_world.Owns(pPlayer, horse) &&
                           m_world.get<OwnerComponent>(rider).IsCurrentOwner(pPlayer, seat.DriverEpoch);
        if (bound)
            record.Saddle.See(Sits(record), aNow);
        if (!bound || record.Saddle.Over(aNow))
            over.push_back(seat.Horse);
    }
    for (const auto horse : over)
        End(horse);
}

// A game only tells of a horse when its player gets on. Whoever connects in the saddle, or gets a new number for the horse on
// the way, would ride on air for everybody else.
void RideService::FindRiders(const uint64_t aNow) noexcept
{
    if (aNow < m_nextLook)
        return;
    m_nextLook = aNow + 250;
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        const auto rider = pPlayer->GetCharacter();
        if (!rider || m_mounts.contains(pPlayer->GetId()) || !m_world.valid(*rider) ||
            !m_world.all_of<OwnerComponent, CharacterComponent, MovementComponent, CellIdComponent>(*rider) || m_world.get<CharacterComponent>(*rider).IsDead())
            continue;
        const auto& motion = m_world.get<MovementComponent>(*rider);
        if (!m_world.get<OwnerComponent>(*rider).IsCurrentOwner(pPlayer, motion.SampleEpoch) || aNow - motion.ReceivedAt >= 2000 ||
            Gardner::ReadPose(motion.Variables) != Gardner::Pose::Mounted)
            continue;
        const auto& cell = m_world.get<CellIdComponent>(*rider);
        const auto view = m_world.view<OwnerComponent, CharacterComponent, MovementComponent, CellIdComponent, RealmComponent>();
        std::optional<entt::entity> horse;
        float reach = 200.f;
        for (const auto entity : view)
        {
            const auto& actor = view.get<CharacterComponent>(entity);
            const auto& position = view.get<MovementComponent>(entity).Position;
            if (view.get<OwnerComponent>(entity).GetOwner() != pPlayer || !actor.IsMount() || actor.IsDead() ||
                !view.get<CellIdComponent>(entity).IsInRange(cell, false) || !Gardner::WithinReach(position, motion.Position, reach))
                continue;
            horse = entity;
            reach = glm::distance(position, motion.Position);
        }
        if (horse)
            m_world.GetCharacterService().StartRide(pPlayer, *horse);
    }
}

// True while another player sits on this horse.
bool RideService::Ridden(uint32_t aHorse, uint32_t aExcept) const noexcept
{
    for (const auto& [id, record] : m_mounts)
        if (id != aExcept && record.Binding.Horse == aHorse && record.Saddle.Taken())
            return true;
    return false;
}

bool RideService::RiddenBy(uint32_t aHorse, uint32_t aPlayer) const noexcept
{
    const auto it = m_mounts.find(aPlayer);
    return it != m_mounts.end() && it->second.Binding.Horse == aHorse && it->second.Saddle.Taken();
}

uint32_t RideService::RiderOf(uint32_t aHorse) const noexcept
{
    for (const auto& [id, record] : m_mounts)
        if (record.Binding.Horse == aHorse && record.Saddle.Taken())
            return record.Binding.DriverActor;
    return 0;
}

bool RideService::Eligible(const Gardner::Seat& seat, uint64_t now) noexcept
{
    const auto it = m_mounts.find(seat.Driver);
    if (it == m_mounts.end() || now < it->second.Saddle.At || now - it->second.Saddle.At > 120000)
        return false;
    const auto& proof = it->second.Binding;
    if (seat.DriverActor != proof.DriverActor || seat.DriverEpoch != proof.DriverEpoch ||
        seat.DriverMember != proof.DriverMember || seat.Horse != proof.Horse || seat.Authority != proof.Authority)
        return false;
    auto* driver = m_world.GetPlayerManager().GetById(seat.Driver);
    auto* guest = m_world.GetPlayerManager().GetById(seat.Passenger);
    if (!driver || !guest || driver == guest || !driver->GetCharacter() || !guest->GetCharacter() ||
        static_cast<uint32_t>(*driver->GetCharacter()) != seat.DriverActor ||
        static_cast<uint32_t>(*guest->GetCharacter()) != seat.PassengerActor ||
        !seat.DriverMember || !seat.PassengerMember || driver->GetParty().MembershipId != seat.DriverMember ||
        guest->GetParty().MembershipId != seat.PassengerMember || !driver->GetParty().JoinedPartyId ||
        driver->GetParty().JoinedPartyId != guest->GetParty().JoinedPartyId)
        return false;
    const auto* party = m_world.GetPartyService().GetPlayerParty(driver);
    if (!party || party->Members.size() != 2)
        return false;
    const auto& cell = driver->GetCellComponent();
    const auto current = [&](const CellIdComponent& c) { return c.Cell == cell.Cell && c.WorldSpaceId == cell.WorldSpaceId; };
    if (!cell || !current(guest->GetCellComponent()))
        return false;
    const auto sample = [&](uint32_t id, Player* p, uint32_t epoch, bool horse) -> const MovementComponent*
    {
        const auto actor = static_cast<entt::entity>(id);
        if (!m_world.valid(actor) || !m_world.all_of<OwnerComponent, CharacterComponent, MovementComponent, CellIdComponent>(actor))
            return nullptr;
        const auto& owner = m_world.get<OwnerComponent>(actor);
        const auto& body = m_world.get<CharacterComponent>(actor);
        const auto& motion = m_world.get<MovementComponent>(actor);
        if (owner.GetOwner() != p || owner.OwnershipEpoch != epoch || motion.SampleEpoch != epoch ||
            !current(m_world.get<CellIdComponent>(actor)) || body.IsDead() ||
            (horse ? !body.IsMount() || body.IsPlayer() : !body.IsPlayer() || body.IsWeaponDrawn()) ||
            !motion.ReceivedAt || motion.ReceivedAt <= p->GetCellChangedAt() || now < motion.ReceivedAt ||
            now - motion.ReceivedAt > 1800 || (p == driver && motion.ReceivedAt <= it->second.Saddle.At))
            return nullptr;
        return &motion;
    };
    const auto* horse = sample(seat.Horse, driver, seat.Authority, true);
    const auto* rider = sample(seat.DriverActor, driver, seat.DriverEpoch, false);
    const auto* other = sample(seat.PassengerActor, guest, seat.PassengerEpoch, false);
    return horse && rider && other && Gardner::ReadPose(rider->Variables) == Gardner::Pose::Mounted &&
           Gardner::ReadPose(other->Variables) == Gardner::Pose::Free &&
           Gardner::WithinReach(horse->Position, rider->Position, 200.f) &&
           Gardner::WithinReach(other->Position, horse->Position, 250.f);
}

void RideService::Send(const Gardner::Seat& seat, RideOp op) noexcept
{
    NotifyRideSeat msg;
    msg.Op = op;
    msg.Seat = seat;
    for (auto id : {seat.Driver, seat.Passenger})
        if (auto* p = m_world.GetPlayerManager().GetById(id);
            p && p->GetParty().MembershipId == (id == seat.Driver ? seat.DriverMember : seat.PassengerMember))
            p->Send(msg);
}

void RideService::OnRequest(const PacketEvent<RequestRideSeat>& event) noexcept
{
    const auto& msg = event.Packet;
    auto* p = event.pPlayer;
    const auto id = p->GetId();
    const auto member = p->GetParty().MembershipId;
    const auto now = GameServer::Get()->GetTick();
    if (!member || msg.Sequence <= m_sequences[id])
        return;
    m_sequences[id] = msg.Sequence;
    if (msg.Op == RideOp::Offer)
    {
        const auto it = m_mounts.find(id);
        const auto* party = m_world.GetPartyService().GetPlayerParty(p);
        if (!party || party->Members.size() != 2 || it == m_mounts.end() || msg.Seat != it->second.Binding)
            return;
        auto seat = it->second.Binding;
        for (auto* guest : party->Members)
        {
            if (guest == p || !guest->GetCharacter())
                continue;
            auto* owner = m_world.try_get<OwnerComponent>(*guest->GetCharacter());
            if (!owner)
                return;
            seat.Passenger = guest->GetId();
            seat.PassengerMember = guest->GetParty().MembershipId;
            seat.PassengerActor = static_cast<uint32_t>(*guest->GetCharacter());
            seat.PassengerEpoch = owner->OwnershipEpoch;
        }
        if (!Eligible(seat, now))
            return;
        for (const auto& [key, lease] : m_active)
        {
            const auto& other = lease.Binding;
            if (seat.Horse == other.Horse || id == other.Driver || id == other.Passenger ||
                seat.Passenger == other.Driver || seat.Passenger == other.Passenger)
                return;
        }
        seat.Id = ++m_next;
        m_active.emplace(seat.Id, Gardner::SeatLease{seat, now, now, 0});
        Send(seat, RideOp::Open);
        return;
    }
    const auto it = m_active.find(msg.Seat.Id);
    if (it == m_active.end() || it->second.Binding != msg.Seat ||
        !((msg.Seat.Driver == id && member == msg.Seat.DriverMember) ||
          (msg.Seat.Passenger == id && member == msg.Seat.PassengerMember)))
        return;
    if (msg.Op == RideOp::Leave || !Eligible(msg.Seat, now))
    {
        Send(msg.Seat, RideOp::Closed);
        m_active.erase(it);
        return;
    }
    if (it->second.Receive(msg.Seat, msg.Op, id, member, now) && msg.Op == RideOp::Join)
        Send(msg.Seat, RideOp::Preview);
}

void RideService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto now = GameServer::Get()->GetTick();
    ReviewRides(now);
    FindRiders(now);
    for (auto it = m_active.begin(); it != m_active.end();)
        if (!it->second.Active(now) || !Eligible(it->second.Binding, now))
        {
            Send(it->second.Binding, RideOp::Closed);
            it = m_active.erase(it);
        }
        else
            ++it;
}

void RideService::OnLeave(const PlayerLeaveEvent& event) noexcept
{
    m_sequences.erase(event.pPlayer->GetId());
    m_mounts.erase(event.pPlayer->GetId());
}
