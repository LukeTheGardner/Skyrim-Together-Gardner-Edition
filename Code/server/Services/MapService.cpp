#include <Services/MapService.h>
#include <GameServer.h>
#include <Events/UpdateEvent.h>
#include <Gardner/Travel.h>
#include <Messages/NotifySetWaypoint.h>
#include <Messages/RequestRemoveWaypoint.h>
#include <Messages/RequestSetWaypoint.h>

namespace PM = Gardner::PartyMap;

MapService::MapService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_set = aDispatcher.sink<PacketEvent<RequestSetWaypoint>>().connect<&MapService::OnSetWaypointRequest>(this);
    m_remove = aDispatcher.sink<PacketEvent<RequestRemoveWaypoint>>().connect<&MapService::OnRemoveWaypointRequest>(this);
    m_update = aDispatcher.sink<UpdateEvent>().connect<&MapService::OnUpdate>(this);
}

MapService::Entry* MapService::Resolve(Player* player, uint64_t membership) noexcept
{
    if (!membership || !player || player->GetParty().MembershipId != membership)
        return nullptr;
    const auto* party = m_world.GetPartyService().GetPlayerParty(player);
    if (!party || party->Members.size() > 3)
        return nullptr;
    auto it = m_entries.find(membership);
    if (it != m_entries.end())
        return it->second.PlayerId == player->GetId() ? &it->second : nullptr;

    // Slots survive promotion, removal of a different member and opt-out.
    bool used[3]{};
    for (const auto* member : party->Members)
    {
        const auto other = m_entries.find(member->GetParty().MembershipId);
        if (other != m_entries.end())
            used[other->second.Slot] = true;
    }
    for (uint32_t slot = 0; slot < 3; ++slot)
        if (!used[slot])
            return &m_entries.emplace(membership, Entry{{}, player->GetId(), slot}).first->second;
    return nullptr;
}

void MapService::OnSetWaypointRequest(const PacketEvent<RequestSetWaypoint>& event) noexcept
{
    const auto& msg = event.Packet;
    auto* entry = Resolve(event.pPlayer, msg.Membership);
    if (entry && event.pPlayer->HasMapMod(msg.WorldSpaceFormID.ModId) &&
        entry->Published.Place(msg.Sequence, {msg.WorldSpaceFormID, msg.Position, false}))
        RefreshParty(event.pPlayer);
}

void MapService::OnRemoveWaypointRequest(const PacketEvent<RequestRemoveWaypoint>& event) noexcept
{
    const auto& msg = event.Packet;
    auto* entry = Resolve(event.pPlayer, msg.Membership);
    if (entry && entry->Published.Configure(msg.Sequence, msg.Mode))
        RefreshParty(event.pPlayer);
}

void MapService::RefreshParty(Player* player) noexcept
{
    if (const auto* party = m_world.GetPartyService().GetPlayerParty(player))
        for (auto* recipient : party->Members)
            Publish(recipient, true);
}

void MapService::Publish(Player* recipient, bool reliable) noexcept
{
    const auto* party = m_world.GetPartyService().GetPlayerParty(recipient);
    const auto membership = recipient->GetParty().MembershipId;
    auto it = m_entries.find(membership);
    if (!party || party->Members.size() > 3 || it == m_entries.end() ||
        it->second.PlayerId != recipient->GetId() || !it->second.Published.Mode)
        return;

    const auto now = GameServer::Get()->GetTick();
    auto& subscriber = it->second;
    subscriber.NextRefresh = now + 1000;
    NotifySetWaypoint frame;
    frame.Membership = membership;
    frame.Sequence = ++m_sequence;
    frame.Acknowledged = subscriber.Published.Sequence;
    frame.Tick = now;
    size_t count{};
    for (auto* player : party->Members)
    {
        if (!player || player == recipient || count >= frame.Peers.size() ||
            m_world.GetPartyService().GetPlayerParty(player) != party)
            continue;
        const auto author = player->GetParty().MembershipId;
        const auto found = m_entries.find(author);
        if (found == m_entries.end() || found->second.PlayerId != player->GetId())
            continue;
        const auto& entry = found->second;
        const auto common = subscriber.Published.Mode & entry.Published.Mode;
        PM::Member peer{};
        peer.Player = player->GetId();
        peer.Membership = author;
        peer.Slot = entry.Slot;
        if ((common & PM::Pins) && entry.Published.Pin.Space && recipient->HasMapMod(entry.Published.Pin.Space.ModId))
            peer.Pin = entry.Published.Pin;

        // A pin can be anywhere. Never use it as evidence of the author's
        // location. Only a current post-transition movement sample qualifies.
        if ((common & PM::Locations) && player->GetCharacter())
        {
            const auto actor = *player->GetCharacter();
            if (m_world.valid(actor) && m_world.all_of<MovementComponent, CellIdComponent, OwnerComponent, CharacterComponent>(actor))
            {
                const auto& move = m_world.get<MovementComponent>(actor);
                const auto& owner = m_world.get<OwnerComponent>(actor);
                const auto& character = m_world.get<CharacterComponent>(actor);
                const auto& cell = m_world.get<CellIdComponent>(actor);
                const auto& current = player->GetCellComponent();
                PM::Point point;
                point.Interior = !cell.WorldSpaceId;
                point.Space = point.Interior ? cell.Cell : cell.WorldSpaceId;
                point.Position = move.Position;
                if (owner.IsCurrentOwner(player, move.SampleEpoch) && character.IsPlayer() && !character.IsDead() &&
                    cell.Cell && cell.Cell == current.Cell && cell.WorldSpaceId == current.WorldSpaceId &&
                    // In the same room of another home. It would look as if they stood right here.
                    (cell.Cell != recipient->GetCellComponent().Cell || cell.IsSameRoom(recipient->GetCellComponent())) &&
                    move.ReceivedAt > player->GetCellChangedAt() && Gardner::FreshDestination(now, move.ReceivedAt) &&
                    point.Valid() && player->HasMapMod(point.Space.ModId) && recipient->HasMapMod(point.Space.ModId))
                {
                    peer.Live = point;
                    peer.Sample = move.ReceivedAt;
                }
            }
        }
        if (peer.Pin.Space || peer.Live.Space)
            frame.Peers[count++] = peer;
    }
    recipient->Send(frame, reliable ? TiltedPhoques::kReliable : TiltedPhoques::kUnreliable);
}

void MapService::OnUpdate(const UpdateEvent&) noexcept
{
    if (m_entries.empty())
        return;
    const auto now = GameServer::Get()->GetTick();
    for (auto it = m_entries.begin(); it != m_entries.end();)
    {
        auto* player = m_world.GetPlayerManager().GetById(it->second.PlayerId);
        const auto* party = m_world.GetPartyService().GetPlayerParty(player);
        if (!party || party->Members.size() > 3 || player->GetParty().MembershipId != it->first)
        {
            it = m_entries.erase(it);
            continue;
        }
        if (it->second.Published.Mode && now >= it->second.NextRefresh)
            Publish(player, false);
        ++it;
    }
}
