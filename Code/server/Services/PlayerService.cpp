#include "Events/CharacterInteriorCellChangeEvent.h"
#include "Events/CharacterExteriorCellChangeEvent.h"
#include "Events/PlayerLeaveCellEvent.h"

#include <Services/PlayerService.h>
#include <Services/CharacterService.h>
#include <GameServer.h>
#include <Events/UpdateEvent.h>
#include <Setting.h>
#include <Gardner/Combat.h>
#include <Messages/RequestRescue.h>
#include <Messages/NotifyRescue.h>

#include <Messages/ShiftGridCellRequest.h>
#include <Messages/EnterExteriorCellRequest.h>
#include <Messages/EnterInteriorCellRequest.h>
#include <Messages/CharacterSpawnRequest.h>
#include <Messages/PlayerRespawnRequest.h>
#include <Messages/NotifyRespawn.h>
#include <Messages/PlayerLevelRequest.h>
#include <Messages/NotifyPlayerLevel.h>
#include <Messages/NotifyPlayerCellChanged.h>
#include <Messages/NotifyRemoveCharacter.h>

namespace
{
// The NPCs that a player's game had in sight before a step into another cell as well. Lives on the player's entity.
struct Reminders
{
    CellIdComponent Seen{};
    Vector<entt::entity> Waiting;
    uint64_t NextAt{};
};
}

PlayerService::PlayerService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
    , m_rescueConnection(aDispatcher.sink<PacketEvent<RequestRescue>>().connect<&PlayerService::OnRescue>(this))
    , m_rescueExpiry(aDispatcher.sink<UpdateEvent>().connect<&PlayerService::ExpireRescues>(this))
    , m_reminderConnection(aDispatcher.sink<UpdateEvent>().connect<&PlayerService::SendReminders>(this))
    , m_interiorCellEnterConnection(aDispatcher.sink<PacketEvent<EnterInteriorCellRequest>>().connect<&PlayerService::HandleInteriorCellEnter>(this))
    , m_gridCellShiftConnection(aDispatcher.sink<PacketEvent<ShiftGridCellRequest>>().connect<&PlayerService::HandleGridCellShift>(this))
    , m_exteriorCellEnterConnection(aDispatcher.sink<PacketEvent<EnterExteriorCellRequest>>().connect<&PlayerService::HandleExteriorCellEnter>(this))
    , m_playerRespawnConnection(aDispatcher.sink<PacketEvent<PlayerRespawnRequest>>().connect<&PlayerService::OnPlayerRespawnRequest>(this))
    , m_playerLevelConnection(aDispatcher.sink<PacketEvent<PlayerLevelRequest>>().connect<&PlayerService::OnPlayerLevelRequest>(this))
{
}

void SendPlayerCellChanged(const Player* apPlayer) noexcept
{
    auto& cellComponent = apPlayer->GetCellComponent();

    NotifyPlayerCellChanged notify{};
    notify.PlayerId = apPlayer->GetId();
    notify.WorldSpaceId = cellComponent.WorldSpaceId;
    notify.CellId = cellComponent.Cell;

    GameServer::Get()->SendToPlayers(notify, apPlayer);
}

void PlayerService::HandleGridCellShift(const PacketEvent<ShiftGridCellRequest>& acMessage) const noexcept
{
    auto* pPlayer = acMessage.pPlayer;

    auto& message = acMessage.Packet;

    const auto left = pPlayer->GetCellComponent();

    CellIdComponent cell = CellIdComponent{message.PlayerCell, message.WorldSpaceId, message.CenterCoords};
    pPlayer->SetCellComponent(cell);

    m_world.GetDispatcher().trigger(PlayerLeaveCellEvent(left.Cell));
    m_world.GetCharacterService().LeaveBehind(pPlayer, left);

    const auto body = pPlayer->GetCharacter();
    auto* pReminders = body && m_world.valid(*body) ? &m_world.get_or_emplace<Reminders>(*body) : nullptr;
    const auto before = pReminders ? std::exchange(pReminders->Seen, cell) : CellIdComponent{};
    if (pReminders)
        pReminders->Waiting.clear();

    auto characterView = m_world.view<CellIdComponent, CharacterComponent, OwnerComponent>();
    for (auto character : characterView)
    {
        const auto& ownedComponent = characterView.get<OwnerComponent>(character);
        const auto& characterCellComponent = characterView.get<CellIdComponent>(character);

        if (ownedComponent.GetOwner() == pPlayer)
            continue;

        const auto& characterComponent = characterView.get<CharacterComponent>(character);
        // An actor's parent cell can be temporary and absent from the client's cell list.
        // Use the same worldspace/position range as movement broadcasts, including dragon range.
        const bool isInRange = cell.IsInRange(characterCellComponent, characterComponent.IsDragon());

        if (!isInRange || !m_world.Sees(pPlayer, character))
        {
            continue;
        }

        // Whoever was in sight before this step is known already and comes again only in case that went wrong. Together they
        // can be 70 KB. On a line that carries 128 KB a second, all movement would stand still behind them.
        if (pReminders && !characterComponent.IsPlayer() && before.IsInRange(characterCellComponent, characterComponent.IsDragon()))
            pReminders->Waiting.push_back(character);
        else
            m_world.GetCharacterService().Announce(pPlayer, character);
    }
}

void PlayerService::SendReminders(const UpdateEvent&) const noexcept
{
    const auto now = GameServer::Get()->GetTick();
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        const auto body = pPlayer->GetCharacter();
        auto* pReminders = body && m_world.valid(*body) ? m_world.try_get<Reminders>(*body) : nullptr;
        if (!pReminders || now < pReminders->NextAt)
            continue;

        while (!pReminders->Waiting.empty())
        {
            const auto character = pReminders->Waiting.back();
            pReminders->Waiting.pop_back();
            // They may be gone, out of sight or run by this player's game by now.
            if (!m_world.valid(character) || !m_world.all_of<CellIdComponent, CharacterComponent, OwnerComponent>(character) ||
                m_world.Owns(pPlayer, character) || !m_world.Sees(pPlayer, character) ||
                !pPlayer->GetCellComponent().IsInRange(m_world.get<CellIdComponent>(character), m_world.get<CharacterComponent>(character).IsDragon()))
                continue;

            m_world.GetCharacterService().Announce(pPlayer, character);
            pReminders->NextAt = now + 50;
            break;
        }
    }
}

void PlayerService::HandleExteriorCellEnter(const PacketEvent<EnterExteriorCellRequest>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;
    auto* pPlayer = acMessage.pPlayer;

    if (pPlayer->GetCharacter())
    {
        auto entity = *pPlayer->GetCharacter();

        auto cell = CellIdComponent{message.CellId, message.WorldSpaceId, message.CurrentCoords};

        // The land that a game has loaded moves on later than its player does. Its middle came with the last shift and counts
        // until the next one. Otherwise nobody in the last row behind them would move, and the row ahead would come too early.
        if (const auto& land = pPlayer->GetCellComponent(); land.IsInRange(cell, false))
            cell.CenterCoords = land.CenterCoords;

        if (pPlayer->GetCellComponent())
        {
            m_world.GetDispatcher().trigger(CharacterExteriorCellChangeEvent{pPlayer, entity, message.WorldSpaceId, message.CurrentCoords});
        }

        const auto left = pPlayer->GetCellComponent();
        pPlayer->SetCellComponent(cell);
        m_world.GetCharacterService().LeaveBehind(pPlayer, left);

        SendPlayerCellChanged(pPlayer);
    }
}

// In whose home somebody is. Each player lives in their own one, although every game knows the room by the same number.
uint32_t PlayerService::HouseOf(const Player* apPlayer, const EnterInteriorCellRequest& acMessage) const noexcept
{
    if (GameServer::Get()->SharesHomes())
        return 0;
    const auto number = [this](const Player* apOwner)
    { return m_houses.try_emplace(std::string(apOwner->GetUsername().c_str()), static_cast<uint32_t>(m_houses.size() + 1)).first->second; };
    const auto& party = apPlayer->GetParty().JoinedPartyId;
    const auto* pHost = acMessage.Host && acMessage.Host != apPlayer->GetId() ? m_world.GetPlayerManager().GetById(acMessage.Host) : nullptr;
    // From the cellar into the hall it is the same house, wherever the friend is by now.
    if (acMessage.Stays && acMessage.Host && apPlayer->GetCellComponent().House)
        return apPlayer->GetCellComponent().House;
    // The friend may be a guest there as well.
    if (pHost && party && pHost->GetParty().JoinedPartyId == party)
        return pHost->GetCellComponent().Cell == acMessage.CellId ? pHost->GetCellComponent().House : number(pHost);
    return acMessage.Own ? number(apPlayer) : 0;
}

void PlayerService::HandleInteriorCellEnter(const PacketEvent<EnterInteriorCellRequest>& acMessage) const noexcept
{
    auto* pPlayer = acMessage.pPlayer;

    auto& message = acMessage.Packet;

    const auto left = pPlayer->GetCellComponent();

    auto cell = CellIdComponent{message.CellId, {}, {}};
    cell.House = HouseOf(pPlayer, message);
    pPlayer->SetCellComponent(cell);

    m_world.GetDispatcher().trigger(PlayerLeaveCellEvent(left.Cell));
    m_world.GetCharacterService().LeaveBehind(pPlayer, left);

    if (pPlayer->GetCharacter())
    {
        auto entity = *pPlayer->GetCharacter();
        m_world.remove<Reminders>(entity);

        if (auto pCellIdComponent = m_world.try_get<CellIdComponent>(entity); pCellIdComponent)
        {
            m_world.GetDispatcher().trigger(CharacterInteriorCellChangeEvent{pPlayer, entity, message.CellId});
        }
    }

    auto characterView = m_world.view<CellIdComponent, CharacterComponent, OwnerComponent>();
    for (auto character : characterView)
    {
        const auto& ownedComponent = characterView.get<OwnerComponent>(character);

        if (ownedComponent.GetOwner() == pPlayer)
            continue;

        const auto& place = characterView.get<CellIdComponent>(character);
        if (!cell.IsInRange(place, false) || !m_world.Sees(pPlayer, character))
        {
            // Somebody who goes from their own home over to a friend's never leaves the room. Their game would keep everybody whom it
            // has seen there. All others have been told already. Another player may have been announced there a moment ago, and their
            // own pose, which moves the place of their character on, is still on its way.
            const auto* pGuest = characterView.get<CharacterComponent>(character).IsPlayer() ? ownedComponent.GetOwner() : nullptr;
            const bool met = left.IsInRange(place, false) || (pGuest && left.IsInRange(pGuest->GetCellComponent(), false));
            if (left.Cell == cell.Cell && met && !m_world.all_of<FormIdComponent>(character))
            {
                NotifyRemoveCharacter departure;
                departure.ServerId = World::ToInteger(character);
                pPlayer->Send(departure);
            }
            continue;
        }

        m_world.GetCharacterService().Announce(pPlayer, character);
    }

    SendPlayerCellChanged(pPlayer);
}

void PlayerService::OnPlayerRespawnRequest(const PacketEvent<PlayerRespawnRequest>& acMessage) const noexcept
{
    // The player pays locally if enabled. The server can only refresh its visual replica.
    auto* pServer = GameServer::Get();
    const auto character = acMessage.pPlayer->GetCharacter();
    if (!pServer->AllowsRespawn() || !character || !m_world.valid(*character) ||
        !m_world.all_of<OwnerComponent, CharacterComponent, CellIdComponent>(*character))
        return;

    auto& actor = m_world.get<CharacterComponent>(*character);
    if (!actor.IsPlayer() || m_world.get<OwnerComponent>(*character).GetOwner() != acMessage.pPlayer ||
        !actor.Respawns.Accept(acMessage.Packet.Sequence))
        return;

    if (auto* pAnimation = m_world.try_get<AnimationComponent>(*character))
        pAnimation->ActionsReplayCache.Clear();
    NotifyRespawn notify{};
    notify.ActorId = World::ToInteger(*character);
    notify.Recovered = true;
    pServer->SendToPlayersInRange(notify, *character, acMessage.GetSender());
}

void PlayerService::OnPlayerLevelRequest(const PacketEvent<PlayerLevelRequest>& acMessage) const noexcept
{
    acMessage.pPlayer->SetLevel(acMessage.Packet.NewLevel);

    NotifyPlayerLevel notify{};
    notify.PlayerId = acMessage.pPlayer->GetId();
    notify.NewLevel = acMessage.Packet.NewLevel;

    GameServer::Get()->SendToPlayers(notify, acMessage.pPlayer);
}

namespace
{
using Gardner::RescueAction;
using Gardner::RescueSignal;
Console::Setting bPartyRescue{"Gardner:bPartyRescue", "Allow a nearby party member to rescue a downed player with a minor healing potion.", true};

// Lives on the target's entity. LastCycle survives closure but cannot outlive that character.
struct RescueWindow
{
    uint64_t LastCycle{}, ChangedAt{};
    GameId Cell{}, Space{};
    uint32_t House{};
    RescueSignal Down{};
    Gardner::RescueDecision Decision{};
    Vector<RescueSignal> Candidates;
};

// Outdoors every 4096-unit square is its own cell. The distance checks limit the pair there.
bool SamePlace(const CellIdComponent& cell, const RescueWindow& window) noexcept
{
    return cell.WorldSpaceId == window.Space && (window.Space || (cell.Cell == window.Cell && cell.House == window.House));
}

void TellRescue(Player* recipient, const RescueSignal& data, RescueAction action) noexcept
{
    if (!recipient)
        return;
    NotifyRescue packet;
    packet.Data = data;
    packet.Data.Action = action;
    recipient->Send(packet);
}

void CloseRescue(World& world, RescueWindow& window) noexcept
{
    const auto& decision = window.Decision;
    const bool saved = decision.Phase == RescueAction::Saved;
    auto& players = world.GetPlayerManager();
    TellRescue(players.GetById(window.Down.Target), window.Down, saved ? RescueAction::Saved : RescueAction::Closed);
    for (const auto& candidate : window.Candidates)
    {
        const bool winner = candidate.SameWindow(decision.Winner);
        TellRescue(players.GetById(candidate.Helper), winner ? decision.Winner : candidate,
                   winner && saved ? RescueAction::Saved : RescueAction::Closed);
    }
    window.Down = {};
    window.Candidates.clear();
    window.Decision = {};
}

enum class Vital { Down, Up, Either };

bool RescueMember(World& world, Player* player, uint32_t actor, uint32_t epoch, uint64_t membership,
                  const RescueWindow& window, uint64_t now, Vital state) noexcept
{
    if (!player || !player->GetCharacter() || !membership || !player->GetParty().JoinedPartyId ||
        membership != player->GetParty().MembershipId || !SamePlace(player->GetCellComponent(), window))
        return false;
    const auto entity = *player->GetCharacter();
    if (!window.Cell || World::ToInteger(entity) != actor || !world.valid(entity) ||
        !world.all_of<OwnerComponent, CharacterComponent, MovementComponent, CellIdComponent, ActorValuesComponent>(entity) ||
        !world.get<OwnerComponent>(entity).IsCurrentOwner(player, epoch))
        return false;
    const auto& body = world.get<CharacterComponent>(entity);
    const auto& motion = world.get<MovementComponent>(entity);
    const auto& cell = world.get<CellIdComponent>(entity);
    if (!body.IsPlayer() || body.IsDead() || motion.SampleEpoch != epoch || !motion.ReceivedAt ||
        motion.ReceivedAt > now || now - motion.ReceivedAt > 1500 ||
        (!window.Space && motion.ReceivedAt < player->GetCellChangedAt()) || !SamePlace(cell, window))
        return false;
    const auto& values = world.get<ActorValuesComponent>(entity).CurrentActorValues.ActorValuesList;
    const auto health = values.find(Gardner::kHealth);
    return health != values.end() && std::isfinite(health->second) && (state == Vital::Either ||
           (state == Vital::Down ? health->second <= 0.f : health->second > 0.f));
}

bool RescuePair(World& world, Player* target, Player* helper, const RescueWindow& window,
                const RescueSignal& claim, uint64_t now, bool nearby) noexcept
{
    if (!target || !helper || helper == target || helper->GetId() != claim.Helper ||
        helper->GetParty().JoinedPartyId != target->GetParty().JoinedPartyId ||
        !RescueMember(world, helper, claim.HelperActor, claim.HelperEpoch, claim.HelperMembership, window, now, Vital::Up))
        return false;
    const auto diff = world.get<MovementComponent>(*target->GetCharacter()).Position -
                      world.get<MovementComponent>(*helper->GetCharacter()).Position;
    const float squared = glm::dot(diff, diff);
    return nearby ? Gardner::RescueRange(squared) : std::isfinite(squared) && squared <= 2048.f * 2048.f;
}

bool OpenRescue(World& world, const RescueWindow& window, uint64_t now) noexcept
{
    const auto& down = window.Down;
    auto* target = world.GetPlayerManager().GetById(down.Target);
    if (!(bPartyRescue && GameServer::Get()->AllowsRespawn() && window.Decision.Live(now, down.Deadline) &&
           RescueMember(world, target, down.Actor, down.Epoch, down.Membership, window, now,
                        window.Decision.Phase == RescueAction::Apply ? Vital::Either : Vital::Down) &&
           (window.Space || window.ChangedAt == target->GetCellChangedAt())))
        return false;
    // A helper who leaves or loses the original binding cannot hold a solo player down.
    const auto& winner = window.Decision.Winner;
    if (winner.Helper)
        return !window.Decision.NeedsHelper() ||
               RescuePair(world, target, world.GetPlayerManager().GetById(winner.Helper), window, winner, now, true);
    return std::any_of(window.Candidates.begin(), window.Candidates.end(), [&](const RescueSignal& candidate) {
        return RescuePair(world, target, world.GetPlayerManager().GetById(candidate.Helper), window, candidate, now, false);
    });
}
}

void PlayerService::ExpireRescues(const UpdateEvent&) noexcept
{
    const auto now = GameServer::Get()->GetTick();
    auto windows = m_world.view<RescueWindow>();
    for (auto entity : windows)
    {
        auto& window = windows.get<RescueWindow>(entity);
        if (window.Down.Cycle && !OpenRescue(m_world, window, now))
            CloseRescue(m_world, window);
    }
}

void PlayerService::OnRescue(const PacketEvent<RequestRescue>& acMessage) noexcept
{
    using enum RescueAction;
    const auto& data = acMessage.Packet.Data;
    const auto now = GameServer::Get()->GetTick();
    auto& players = m_world.GetPlayerManager();
    auto* target = players.GetById(data.Target);
    auto* sender = acMessage.pPlayer;
    if (!bPartyRescue || !GameServer::Get()->AllowsRespawn() || !target || !target->GetCharacter() ||
        !data.SameDown(data) || !now || (sender != target && sender->GetId() != data.Helper))
        return;
    const auto entity = *target->GetCharacter();
    if (!m_world.valid(entity) || World::ToInteger(entity) != data.Actor)
        return;
    auto& window = m_world.get_or_emplace<RescueWindow>(entity);
    auto& decision = window.Decision;
    if (data.Action == Down)
    {
        if (sender != target || data.Cycle <= window.LastCycle || window.Down.Cycle || data.Helper ||
            data.HelperActor || data.HelperEpoch || data.HelperMembership || data.Consent || data.Deadline)
            return;
        window.Cell = target->GetCellComponent().Cell;
        window.House = target->GetCellComponent().House;
        window.Space = target->GetCellComponent().WorldSpaceId;
        window.ChangedAt = target->GetCellChangedAt();
        if (!RescueMember(m_world, target, data.Actor, data.Epoch, data.Membership, window, now, Vital::Down))
            return;
        window.LastCycle = data.Cycle;
        window.Down = data;
        window.Down.Deadline = now + Gardner::kRescueWindow;
        decision.LastPulse = now;
        for (auto* helper : players)
        {
            const auto actor = helper->GetCharacter();
            if (helper == target || !actor || !m_world.valid(*actor) || !m_world.all_of<OwnerComponent>(*actor))
                continue;
            auto candidate = window.Down;
            candidate.Helper = helper->GetId();
            candidate.HelperActor = World::ToInteger(*actor);
            candidate.HelperEpoch = m_world.get<OwnerComponent>(*actor).OwnershipEpoch;
            candidate.HelperMembership = helper->GetParty().MembershipId;
            if (RescuePair(m_world, target, helper, window, candidate, now, false))
            {
                window.Candidates.push_back(candidate);
                TellRescue(helper, candidate, Window);
            }
        }
        if (window.Candidates.empty())
            CloseRescue(m_world, window);
        else
            TellRescue(target, window.Down, Window);
        return;
    }
    if (!data.SameDown(window.Down) || data.Deadline != window.Down.Deadline)
        return;
    if (!OpenRescue(m_world, window, now) || (data.Action == Cancel &&
        (sender == target || (data.SameClaim(decision.Winner) && sender->GetId() == data.Helper))))
    {
        CloseRescue(m_world, window);
        return;
    }
    if (data.Action == Heartbeat && sender == target)
    {
        decision.LastPulse = now;
        return;
    }
    auto* helper = players.GetById(data.Helper);
    if (data.Action == Claim)
    {
        if (sender == helper && std::any_of(window.Candidates.begin(), window.Candidates.end(),
                [&](const RescueSignal& candidate) { return candidate.SameWindow(data); }) &&
            RescuePair(m_world, target, helper, window, data, now, true) && decision.Reserve(data, now))
            TellRescue(target, data, Check);
        return;
    }

    if (!data.SameClaim(decision.Winner) || !((sender == target && (data.Action == Armed || data.Action == Standing)) ||
        (sender == helper && data.Action == Spent)))
        return;

    if (decision.NeedsHelper() && !RescuePair(m_world, target, helper, window, data, now, true))
    {
        CloseRescue(m_world, window);
        return;
    }
    if (data.Action == Standing && !RescueMember(m_world, target, data.Actor, data.Epoch, data.Membership, window, now, Vital::Up))
        return; // owner health update can arrive shortly after the first stand report
    if (!decision.Advance(data, now))
        return;
    if (decision.Phase == Saved)
        CloseRescue(m_world, window);
    else
        TellRescue(decision.Phase == Spend ? helper : target, data, decision.Phase);
}
