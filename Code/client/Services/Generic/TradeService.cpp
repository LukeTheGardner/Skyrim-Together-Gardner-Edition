#include <Services/TradeService.h>

#include <BSGraphics/BSGraphicsRenderer.h>
#include <Components/TESContainer.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <ExtraData/ExtraContainerChanges.h>
#include <Forms/TESObjectCELL.h>
#include <Gardner/PartyDrop.h>
#include <Gardner/PlainBag.h>
#include <Interface/UI.h>
#include <Messages/NotifyPartyTrade.h>
#include <Messages/RequestPartyTrade.h>
#include <PlayerCharacter.h>
#include <Services/PapyrusService.h>
#include <Services/PartyDropService.h>
#include <Services/PlayerService.h>
#include <Services/PlaytestService.h>
#include <World.h>
#include <charconv>
#include <map>

using namespace std::chrono_literals;

namespace
{
std::string Name(uint32_t aBase) noexcept
{
    const auto* form = aBase ? TESForm::GetById(aBase) : nullptr;
    const char* name = form ? form->GetName() : nullptr;
    return name ? name : "";
}

std::string Label(TradeItem aItem) noexcept
{
    const auto base = Gardner::TradeBase(aItem);
    const auto name = Name(base);
    return !base ? "nothing" : "1 " + (name.empty() ? "unnamed item" : name);
}

std::string Ticket(const TradeOffer& acTerms)
{
    return std::to_string(acTerms.Id) + "." + std::to_string(acTerms.Revision);
}

// Preview only. The drop itself is checked again. Everything in the bag, and whether it may be offered.
// Worn, favorite, stolen, improved and quest items stay out, and so does whatever is not on the list.
std::map<uint32_t, bool> BagItems() noexcept
{
    std::map<uint32_t, bool> result;
    const auto* player = PlayerCharacter::Get();
    if (!player)
        return result;
    for (const auto& [base, item] : Gardner::ReadBag(player->GetContainer(), player->GetContainerChanges()))
        if (auto* form = item.Count > 0 ? TESForm::GetById(base) : nullptr)
            result[base] = item.Plain && Gardner::TradeBase(static_cast<TradeItem>(base)) && !form->IsDeleted() &&
                           PartyDropService::Supports(form);
    return result;
}

bool CanOffer(TradeItem aItem) noexcept
{
    const auto items = BagItems();
    const auto it = items.find(static_cast<uint32_t>(aItem));
    return it != items.end() && it->second;
}
}

TradeService::TradeService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    Reset();
    m_update = aDispatcher.sink<UpdateEvent>().connect<&TradeService::OnUpdate>(this);
    m_notify = aDispatcher.sink<NotifyPartyTrade>().connect<&TradeService::OnNotify>(this);
    m_disconnect = aDispatcher.sink<DisconnectedEvent>().connect<&TradeService::OnDisconnect>(this);
}

void TradeService::Reset() noexcept
{
    m_trade = {};
    m_consent = {};
    m_pending = m_latest = m_claim = 0;
    m_agreed = {};
    m_offered = m_placed = false;
    m_stamp = Gardner::g_boundary.Capture();
}

void TradeService::OnDisconnect(const DisconnectedEvent&) noexcept
{
    Reset();
}

void TradeService::Print(const std::string& acMessage) noexcept
{
    m_world.GetOverlayService().SendSystemMessage("Barter | " + acMessage);
}

bool TradeService::Nearby(uint32_t aOther, bool aCommand) noexcept
{
    const auto& party = m_world.GetPartyService();
    const auto& members = party.GetPartyMembers();
    auto* ui = UI::Get();
    if (!ui || m_world.ctx().at<PlayerService>().IsRescuing() || !party.IsInParty() || !party.GetMembershipId() ||
        members.size() != 2 || std::find(members.begin(), members.end(), aOther) == members.end())
        return false;
    for (const auto* name : {"Main Menu", "Loading Menu"})
        if (ui->GetMenuOpen(BSFixedString(name)))
            return false;
    if (aCommand)
    {
        auto* window = BSGraphics::GetMainWindow();
        if (!window || !window->IsForeground() || PlaytestService::Writing())
            return false;
        for (const auto* name : {"InventoryMenu", "ContainerMenu", "Dialogue Menu", "Console", "BarterMenu"})
            if (ui->GetMenuOpen(BSFixedString(name)))
                return false;
    }

    auto* local = PlayerCharacter::Get();
    auto* other = m_world.GetCharacterService().ResolveRemotePlayer(aOther);
    if (!local || !other || !local->parentCell || !local->parentCell->IsAttached() ||
        local->GetPlace() != other->GetPlace() || !Gardner::WithinReach(local->position, other->position, 192.f))
        return false;
    auto& vm = m_world.ctx().at<PapyrusService>();
    const auto* sit = vm.Get("Actor", "GetSitState");
    if (!sit || !vm.Get("Actor", "IsInCombat"))
        return false;
    for (auto* actor : {static_cast<Actor*>(local), other})
        if (actor->IsStillLoading() || actor->IsDisabled() || actor->IsDeleted() || actor->IsDead() || actor->IsInCombat() ||
            actor->actorState.IsBleedingOut() || actor->actorState.IsWeaponDrawn() || PapyrusFunction<int32_t, Actor>(sit)(actor) != 0)
            return false;
    return true;
}

void TradeService::Request(TradeAction aAction, TradeItem aItem) noexcept
{
    RequestPartyTrade msg;
    msg.Action = aAction;
    msg.Terms = m_trade.Terms;
    msg.Item = aItem;
    msg.Sequence = ++m_sequence;
    if (!Gardner::g_boundary.Current(m_stamp) || !m_transport.Send(msg))
        return Print("Request not sent. Check your connection.");
    m_pending = msg.Sequence;
    m_sent = Clock::now();
    if (aAction == TradeAction::Confirm)
        m_consent = msg.Terms;
}

void TradeService::Describe() noexcept
{
    const auto& terms = m_trade.Terms;
    const auto other = 1 - m_side;
    const auto who = "Player " + std::to_string(terms.Players[other]);
    const auto id = std::to_string(terms.Id);
    if (m_trade.Phase == TradePhase::Invited)
        return Print(m_side ? who + " invited you. /barter accept " + id + " or /barter cancel" :
            "Waiting for " + who + " to accept #" + id + ". /barter cancel");
    if (!m_trade.Active() && m_trade.Phase != TradePhase::Agreed)
        return Print("Use /barter invite near your friend. Each side offers one common weapon, armor, potion, ingredient or arrow.");
    Print("#" + Ticket(terms) + " | You offer " + Label(terms.Items[m_side]) + (m_trade.Ready & (1u << m_side) ? " (ready)" : "") +
          " | " + who + " offers " + Label(terms.Items[other]) + (m_trade.Ready & (1u << other) ? " (ready)" : ""));
    if (m_trade.Phase == TradePhase::Agreed)
    {
        if (m_claim)
            return Print(m_placed ? "Partner item placed at your feet. Pick it up normally." :
                "Pickup requested once. Placement unconfirmed. Check the ground and ask your partner before another handoff.");
        if (Clock::now() - m_agreed > 90s)
            return Print("Terms agreed. The pickup window closed.");
        return Print("Terms agreed. No items moved. Each drop exactly one, then /barter take " + Ticket(terms) +
                     " near their marker. These are separate handoffs. Pick up the item at your feet.");
    }
    Print(Gardner::BothOffered(terms) ? "Check both offers. /barter confirm " + Ticket(terms) + " or /barter offer clear" :
        "Type /barter offer and the name of one item, or part of it. Edits clear both confirmations. /barter cancel to stop.");
}

// The full name wins over longer names that contain it, also if that item has to stay. Never guess between two items.
bool TradeService::Choose(std::string_view aTyped, TradeItem& aItem) noexcept
{
    using enum Gardner::NameMatch;
    std::vector<uint32_t> found;
    auto best = None;
    for (const auto& [base, plain] : BagItems())
    {
        const auto match = Gardner::MatchName(Name(base), aTyped);
        if (match == None || match < best)
            continue;
        if (match > best)
            found.clear();
        best = match;
        if (plain)
            found.push_back(base);
    }
    if (found.size() == 1)
    {
        aItem = static_cast<TradeItem>(found[0]);
        return true;
    }
    if (found.empty())
        Print(best != None ? "That has to stay with you. Barter takes common items of the base game, no gold, and only if no copy in your bag is worn, favorite, improved, stolen or for a quest." :
            "Nothing in your bag has that original name. Leave out additions like (Fine) or (12) and names you gave yourself.");
    else if (best == Full)
        Print("You carry " + std::to_string(found.size()) + " different items called " + Name(found[0]) +
              ". Mark the one you keep as a favorite and try again. Dropping one would end this trade.");
    else
    {
        std::string names;
        for (size_t i = 0; i < std::min<size_t>(found.size(), 4); ++i)
            names += (i ? ", " : "") + Name(found[i]);
        Print("That fits " + std::to_string(found.size()) + " items. Type more of the name. " + names);
    }
    return false;
}

void TradeService::Command(const std::string& acArgs) noexcept
{
    if (!Gardner::g_boundary.Current(m_stamp))
        Reset();
    auto& party = m_world.GetPartyService();
    if (!m_transport.IsOnline() || !party.IsInParty() || !party.GetMembershipId())
        return Print("Join a party first.");
    if (party.GetPartyMembers().size() != 2)
        return Print("Barter requires a party of exactly two players.");
    if (acArgs.empty() || acArgs == "status")
        return Describe();
    if (acArgs == "cancel" && m_trade.Active())
        return Request(TradeAction::Cancel);
    if (m_pending)
        return Print("Waiting for the server to confirm the current terms.");
    if (!m_trade.Active() && (acArgs == "invite" || acArgs.starts_with("invite ")))
    {
        uint32_t other{};
        const auto local = m_transport.GetLocalPlayerId();
        if (acArgs == "invite")
        {
            for (const auto id : party.GetPartyMembers())
                if (id != local)
                {
                    if (other)
                        return Print("More than one partner. Use /barter invite <player ID>.");
                    other = id;
                }
        }
        else
        {
            const auto* end = acArgs.data() + acArgs.size();
            const auto parsed = std::from_chars(acArgs.data() + 7, end, other);
            if (parsed.ec != std::errc{} || parsed.ptr != end)
                return Print("Use /barter invite <player ID>.");
        }
        if (!other || other == local || !Nearby(other) || m_world.ctx().at<PartyDropService>().IsBusy())
            return Print("Stand together, sheathe weapons, leave combat and finish any active handoff.");
        m_trade = {};
        m_trade.Terms.Players = {local, other};
        m_trade.Terms.Members[0] = party.GetMembershipId();
        m_side = 0;
        return Request(TradeAction::Invite);
    }
    const auto& terms = m_trade.Terms;
    const auto other = 1 - m_side;
    if (!terms.Id || terms.Members[m_side] != party.GetMembershipId() || !Nearby(terms.Players[other]))
        return Describe();
    auto& drops = m_world.ctx().at<PartyDropService>();
    if (m_trade.Phase == TradePhase::Agreed && acArgs == "take " + Ticket(terms))
    {
        if (m_claim || m_consent != terms || Clock::now() - m_agreed > 90s)
            return Describe();
        if (!m_offered)
            return Print("Drop your agreed item first, then close your inventory and wait for its marker.");
        m_claim = drops.RequestTradeItem(terms.Players[other], Gardner::TradeBase(terms.Items[other]), m_agreed);
        return Print(m_claim ? "Requested your partner's item. Wait for placement." :
            "Move close to your partner's new matching marker. No pickup requested.");
    }
    if (!m_trade.Active() || drops.IsBusy())
        return Describe();
    if (m_trade.Phase == TradePhase::Invited && m_side && acArgs == "accept " + std::to_string(terms.Id))
        return Request(TradeAction::Accept);
    if (m_trade.Phase != TradePhase::Open)
        return Describe();
    if (acArgs.starts_with("offer "))
    {
        auto item = TradeItem::Empty;
        if (acArgs != "offer clear" && !Choose(std::string_view(acArgs).substr(6), item))
            return;
        if (item == terms.Items[m_side] || (item != TradeItem::Empty && item == terms.Items[other]))
            return Print("Choose a different item from your partner. Use /barter offer clear to withdraw your offer.");
        return Request(TradeAction::Edit, item);
    }
    if (acArgs == "confirm " + Ticket(terms) && Gardner::BothOffered(terms) && !(m_trade.Ready & (1u << m_side)))
    {
        if (!CanOffer(terms.Items[m_side]))
            return Print("Your item changed. Check your inventory before confirming.");
        return Request(TradeAction::Confirm);
    }
    Describe();
}

void TradeService::OnNotify(const NotifyPartyTrade& acMessage) noexcept
{
    if (!m_transport.IsOnline() || !Gardner::g_boundary.Current(m_stamp))
        return;
    const bool ack = m_pending && acMessage.Sequence == m_pending;
    if (ack)
        m_pending = 0;
    if (acMessage.Phase == TradePhase::Unavailable)
    {
        if (ack)
        {
            m_trade = {};
            Print("Request declined. Check proximity, party and active offers.");
        }
        return;
    }
    const Gardner::Trade incoming{acMessage.Terms, acMessage.Phase, acMessage.Ready};
    const auto& terms = incoming.Terms;
    const auto local = m_transport.GetLocalPlayerId();
    const size_t side = terms.Players[0] == local ? 0 : 1;
    if (!incoming.Valid() || terms.Players[side] != local || terms.Members[side] != m_world.GetPartyService().GetMembershipId())
        return;
    if (incoming.Phase == TradePhase::Invited && terms.Id > m_latest)
    {
        if (m_trade.Active() || (!side && (!ack || terms.Players != m_trade.Terms.Players)))
            return;
        m_latest = terms.Id;
        m_side = side;
        // Both players can invite each other at once. The server keeps the first and declines
        // the other. That late answer belongs to our own invitation, not to this one.
        m_pending = 0;
        m_claim = 0;
        m_consent = {};
        m_offered = m_placed = false;
        m_trade = incoming;
        if (!Nearby(terms.Players[1 - side], false) || m_world.ctx().at<PartyDropService>().IsBusy())
            return Request(TradeAction::Cancel);
        return Describe();
    }
    if (!m_trade.Active() || !Gardner::SamePair(m_trade.Terms, terms) || terms.Revision < m_trade.Terms.Revision)
        return;
    if (incoming.Phase == TradePhase::Expired || incoming.Phase == TradePhase::Cancelled)
    {
        m_trade = {};
        m_pending = 0;
        return Print("Trade closed. No items moved.");
    }
    if (terms.Revision == m_trade.Terms.Revision && (terms != m_trade.Terms || (incoming.Ready & m_trade.Ready) != m_trade.Ready))
        return;
    if ((incoming.Ready & (1u << side)) && m_consent != terms)
        return;
    if (terms.Revision > m_trade.Terms.Revision && m_trade.Ready)
        Print("Terms changed. Both confirmations cleared.");
    m_trade = incoming;
    if (incoming.Phase == TradePhase::Agreed)
    {
        m_agreed = Clock::now();
        m_pending = 0;
    }
    Describe();
}

void TradeService::OnUpdate(const UpdateEvent&) noexcept
{
    if (!Gardner::g_boundary.Current(m_stamp))
        return Reset();
    const auto now = Clock::now();
    if (now < m_check)
        return;
    m_check = now + 500ms;
    if (m_pending && now - m_sent > 8s)
    {
        m_pending = 0;
        if (m_trade.Active())
            Request(TradeAction::Status);
        return Print("Server response delayed. Check /barter status.");
    }
    if (!m_trade.Terms.Id)
        return;
    const auto& terms = m_trade.Terms;
    if (terms.Members[m_side] != m_world.GetPartyService().GetMembershipId() || !m_transport.IsOnline())
        return Reset();
    if (!m_trade.Active() || m_pending)
        return;
    if (!Nearby(terms.Players[1 - m_side], false) || m_world.ctx().at<PartyDropService>().IsBusy() ||
        (terms.Items[m_side] != TradeItem::Empty && !CanOffer(terms.Items[m_side])))
        Request(TradeAction::Cancel);
}

void TradeService::Offered(uint32_t aBase, Clock::time_point aCreated) noexcept
{
    if (m_trade.Phase == TradePhase::Agreed && aCreated >= m_agreed &&
        aBase == Gardner::TradeBase(m_trade.Terms.Items[m_side]))
        m_offered = true;
}

void TradeService::Placed(uint32_t aOwner, uint64_t aToken) noexcept
{
    if (m_claim && m_claim == aToken && aOwner == m_trade.Terms.Players[1 - m_side])
        m_placed = true;
}
