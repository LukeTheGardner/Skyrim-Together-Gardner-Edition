#include "TradeService.h"

#include <Components.h>
#include <Events/PlayerLeaveEvent.h>
#include <Events/UpdateEvent.h>
#include <GameServer.h>
#include <Gardner/Furniture.h>
#include <Gardner/PartyDrop.h>
#include <Messages/NotifyPartyTrade.h>
#include <Messages/RequestPartyTrade.h>
#include <Setting.h>
#include <World.h>

using namespace std::chrono_literals;

namespace
{
Console::Setting bTradeOffers{"Gardner:bTradeOffers", "Allow nearby party members to agree one-item offers. No inventory transfers.", true};

void Reply(Player* apPlayer, const Gardner::Trade& acTrade, uint64_t aSequence) noexcept
{
    NotifyPartyTrade message;
    message.Terms = acTrade.Terms;
    message.Ready = acTrade.Ready;
    message.Phase = acTrade.Phase;
    message.Sequence = aSequence;
    apPlayer->Send(message);
}
}

TradeService::TradeService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_request = aDispatcher.sink<PacketEvent<RequestPartyTrade>>().connect<&TradeService::OnRequest>(this);
    m_update = aDispatcher.sink<UpdateEvent>().connect<&TradeService::OnUpdate>(this);
    m_leave = aDispatcher.sink<PlayerLeaveEvent>().connect<&TradeService::OnLeave>(this);
}

bool TradeService::Available(const Negotiation& acState) noexcept
{
    const auto& terms = acState.Trade.Terms;
    const auto now = Clock::now();
    if (!bTradeOffers || !GameServer::Get()->TradeWindowOpen() || !acState.Cell || now - acState.Start >= 120s ||
        now - acState.Changed >= (acState.Trade.Phase == TradePhase::Invited ? 30s : 60s))
        return false;

    Player* players[2]{};
    const MovementComponent* movement[2]{};
    for (size_t i = 0; i < 2; ++i)
    {
        auto* p = m_world.GetPlayerManager().GetById(terms.Players[i]);
        if (!p || !p->GetParty().JoinedPartyId || p->GetParty().MembershipId != terms.Members[i] ||
            p->GetCellComponent().Place() != acState.Cell || !p->GetCharacter())
            return false;
        const auto actor = *p->GetCharacter();
        if (!m_world.valid(actor) || !m_world.all_of<CharacterComponent, MovementComponent, OwnerComponent, CellIdComponent>(actor) ||
            m_world.get<OwnerComponent>(actor).GetOwner() != p)
            return false;
        const auto& character = m_world.get<CharacterComponent>(actor);
        const auto& motion = m_world.get<MovementComponent>(actor);
        const auto& cell = m_world.get<CellIdComponent>(actor);
        if (!m_world.get<OwnerComponent>(actor).IsCurrentOwner(p, motion.SampleEpoch) ||
            // Whoever crosses the edge of a cell outdoors is still where they were.
            (cell.IsInInteriorCell() && motion.ReceivedAt <= p->GetCellChangedAt()) || cell.Place() != acState.Cell ||
            cell.WorldSpaceId != p->GetCellComponent().WorldSpaceId ||
            !character.IsPlayer() || character.IsDead() || character.IsWeaponDrawn() ||
            Gardner::ReadPose(motion.Variables) == Gardner::Pose::Mounted)
            return false;
        players[i] = p;
        movement[i] = &motion;
    }
    const auto delta = movement[0]->Position - movement[1]->Position;
    const auto* party = m_world.GetPartyService().GetPlayerParty(players[0]);
    return party && party->Members.size() == 2 &&
           players[0]->GetParty().JoinedPartyId == players[1]->GetParty().JoinedPartyId &&
           players[0]->GetCellComponent().WorldSpaceId == players[1]->GetCellComponent().WorldSpaceId &&
           players[0]->GetCellComponent().House == players[1]->GetCellComponent().House &&
           Gardner::InTalkingRange(GameServer::Get()->GetTick(), movement[0]->ReceivedAt, movement[1]->ReceivedAt, glm::dot(delta, delta)) &&
           Gardner::WithinReach(movement[0]->Position, movement[1]->Position, 192.f);
}

bool TradeService::Busy(uint32_t aPlayer) const noexcept
{
    for (const auto& pair : m_active)
    {
        const auto& players = pair.second.Trade.Terms.Players;
        if (players[0] == aPlayer || players[1] == aPlayer)
            return true;
    }
    return false;
}

void TradeService::Broadcast(const Gardner::Trade& acTrade, Player* apSender, uint64_t aSequence) noexcept
{
    for (size_t i = 0; i < 2; ++i)
    {
        auto* p = m_world.GetPlayerManager().GetById(acTrade.Terms.Players[i]);
        if (p && p->GetParty().MembershipId == acTrade.Terms.Members[i])
            Reply(p, acTrade, p == apSender ? aSequence : 0);
    }
}

void TradeService::OnRequest(const PacketEvent<RequestPartyTrade>& acEvent) noexcept
{
    auto* sender = acEvent.pPlayer;
    const auto& msg = acEvent.Packet;
    const auto& terms = msg.Terms;
    const auto id = sender->GetId();
    auto& last = m_sequences[id];
    if (!msg.Sequence || msg.Sequence <= last)
        return;
    last = msg.Sequence;
    const auto reject = [&] { Reply(sender, {{}, TradePhase::Unavailable}, msg.Sequence); };
    if (!sender->GetParty().MembershipId)
        return reject();

    if (msg.Action == TradeAction::Invite)
    {
        auto* other = m_world.GetPlayerManager().GetById(terms.Players[1]);
        if (!other || other == sender || terms.Id || terms.Revision || terms.Players[0] != id ||
            terms.Members[0] != sender->GetParty().MembershipId || terms.Members[1] ||
            msg.Item != TradeItem::Empty || terms.Items != TradeOffer{}.Items ||
            Busy(id) || Busy(other->GetId()) || m_active.size() + m_receipts.size() >= 512 || m_nextId == UINT64_MAX)
            return reject();
        Negotiation state{};
        state.Start = state.Changed = Clock::now();
        state.Cell = sender->GetCellComponent().Place();
        state.Trade.Terms = terms;
        state.Trade.Terms.Id = ++m_nextId;
        state.Trade.Terms.Members[1] = other->GetParty().MembershipId;
        state.Trade.Phase = TradePhase::Invited;
        if (!state.Trade.Valid() || !Available(state))
            return reject();
        m_active.emplace(state.Trade.Terms.Id, state);
        return Broadcast(state.Trade, sender, msg.Sequence);
    }

    const size_t side = terms.Players[0] == id ? 0 : 1;
    if (!terms.Id || terms.Players[side] != id || terms.Members[side] != sender->GetParty().MembershipId)
        return reject();
    auto current = m_active.find(terms.Id);
    if (current == m_active.end())
    {
        auto receipt = m_receipts.find(terms.Id);
        if (receipt != m_receipts.end() && receipt->second.Terms == terms &&
            (msg.Action == TradeAction::Status || msg.Action == TradeAction::Confirm))
            return Reply(sender, receipt->second, msg.Sequence);
        return reject();
    }
    auto& state = current->second;
    auto& trade = state.Trade;
    if (!Gardner::SamePair(trade.Terms, terms))
        return reject();
    if (!Available(state))
    {
        trade.Phase = TradePhase::Expired;
        trade.Ready = 0;
    }
    else if (trade.Apply(side, msg.Action, terms, msg.Item))
        state.Changed = Clock::now();
    else
        return Reply(sender, trade, msg.Sequence);

    // Record the immutable receipt before either party is notified. Duplicate
    // confirmations may inspect this receipt but cannot trigger a new handoff.
    if (trade.Phase == TradePhase::Agreed)
    {
        m_receipts.emplace(trade.Terms.Id, trade);
        for (size_t i = 0; i < 2; ++i)
            m_protected[{terms.Players[i], Gardner::TradeBase(terms.Items[i])}] = {terms, Clock::now() + 225s};
    }
    Broadcast(trade, sender, msg.Sequence);
    if (!trade.Active())
        m_active.erase(current);
}

// The 90s claim window plus the marker lifetime and release margin reserve the
// original pair through that lifetime, even across a roster change.
bool TradeService::CanHandOff(Player* apOwner, Player* apReceiver, uint32_t aBase) noexcept
{
    if (!apOwner || !apReceiver)
        return false;
    const auto it = m_protected.find({apOwner->GetId(), aBase});
    if (it == m_protected.end() || Clock::now() >= it->second.Until)
        return true;
    const auto& terms = it->second.Terms;
    const size_t side = terms.Players[0] == apOwner->GetId() ? 0 : 1;
    const auto* party = m_world.GetPartyService().GetPlayerParty(apOwner);
    return party && party->Members.size() == 2 && apReceiver->GetId() == terms.Players[1 - side] &&
           apOwner->GetParty().MembershipId == terms.Members[side] &&
           apReceiver->GetParty().MembershipId == terms.Members[1 - side];
}

void TradeService::OnUpdate(const UpdateEvent&) noexcept
{
    for (auto it = m_active.begin(); it != m_active.end();)
    {
        if (Available(it->second))
        {
            ++it;
            continue;
        }
        auto& trade = it->second.Trade;
        trade.Phase = TradePhase::Expired;
        trade.Ready = 0;
        Broadcast(trade, nullptr, 0);
        it = m_active.erase(it);
    }
}

void TradeService::OnLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    const auto id = acEvent.pPlayer->GetId();
    m_sequences.erase(id);
    // A returning player gets a new ID, so this reservation can never be honoured.
    std::erase_if(m_protected, [id](const auto& aEntry) {
        const auto& players = aEntry.second.Terms.Players;
        return players[0] == id || players[1] == id;
    });
    for (auto it = m_active.begin(); it != m_active.end(); ++it)
    {
        auto& trade = it->second.Trade;
        if (trade.Terms.Players[0] == id || trade.Terms.Players[1] == id)
        {
            trade.Phase = TradePhase::Expired;
            trade.Ready = 0;
            Broadcast(trade, nullptr, 0);
            m_active.erase(it);
            return;
        }
    }
}
