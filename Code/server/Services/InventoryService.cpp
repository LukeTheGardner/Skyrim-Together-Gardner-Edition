#include "InventoryService.h"

#include <Components.h>
#include <Gardner/InventoryPolicy.h>
#include <World.h>
#include <GameServer.h>

#include <Messages/NotifyObjectInventoryChanges.h>
#include <Messages/RequestInventoryChanges.h>
#include <Messages/NotifyInventoryChanges.h>
#include <Messages/RequestInventorySnapshot.h>
#include <Messages/NotifyInventorySnapshot.h>
#include <Messages/RequestEquipmentChanges.h>
#include <Messages/NotifyEquipmentChanges.h>
#include <Messages/DrawWeaponRequest.h>
#include <Messages/NotifyDrawWeapon.h>

#include <Setting.h>
#include <Events/UpdateEvent.h>
#include <Gardner/PartyDrop.h>
#include <Services/TradeService.h>
#include <Messages/RequestGroundDrop.h>
#include <Messages/NotifyGroundDrop.h>
namespace
{
Console::Setting bPartyDrops{"Gardner:bPartyDrops", "Let nearby party members receive single ordinary ground items.", true};
Console::Setting bShareCommonLoot{"Gardner:bShareCommonLoot", "Share ordinary matched NPC and container stacks. Never share personal bags.", true};

// What a player wears and draws is reported once, and nobody asks for it again. So everybody hears of it, also a game that
// still shows their avatar at the edge of its area, or that waits for them behind a door.
void ShowGear(const ServerMessage& acMessage, const entt::entity aActor, const bool aPlayer, const Player* apSender) noexcept
{
    if (aPlayer)
        GameServer::Get()->SendToPlayers(acMessage, apSender);
    else if (!GameServer::Get()->SendToPlayersInRange(acMessage, aActor, apSender))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}
}

bool InventoryService::ShareCommonLoot() noexcept
{
    return bShareCommonLoot;
}

InventoryService::InventoryService(World& aWorld, entt::dispatcher& aDispatcher)
    : m_world(aWorld)
{
    m_groundConnection = aDispatcher.sink<PacketEvent<RequestGroundDrop>>().connect<&InventoryService::OnGroundDrop>(this);
    m_expiryConnection = aDispatcher.sink<UpdateEvent>().connect<&InventoryService::ExpireGroundDrops>(this);
    m_inventoryChangeConnection = aDispatcher.sink<PacketEvent<RequestInventoryChanges>>().connect<&InventoryService::OnInventoryChanges>(this);
    m_inventorySnapshotConnection = aDispatcher.sink<PacketEvent<RequestInventorySnapshot>>().connect<&InventoryService::OnInventorySnapshot>(this);
    m_equipmentChangeConnection = aDispatcher.sink<PacketEvent<RequestEquipmentChanges>>().connect<&InventoryService::OnEquipmentChanges>(this);
    m_drawWeaponConnection = aDispatcher.sink<PacketEvent<DrawWeaponRequest>>().connect<&InventoryService::OnWeaponDrawnRequest>(this);
}

void InventoryService::OnInventoryChanges(const PacketEvent<RequestInventoryChanges>& acMessage) noexcept
{
    const auto& message = acMessage.Packet;
    const auto entity = static_cast<entt::entity>(message.ServerId);
    auto* pSender = acMessage.pPlayer;
    if (!ShareCommonLoot() || !pSender->GetCharacter() || !pSender->AcceptInventorySequence(message.Sequence) ||
        !m_world.valid(entity) || !m_world.all_of<InventoryComponent, CellIdComponent>(entity) || !m_world.Shares(pSender, entity))
        return;

    const auto* pCharacter = m_world.try_get<CharacterComponent>(entity);
    const auto* pOwner = m_world.try_get<OwnerComponent>(entity);
    auto* pObject = m_world.try_get<ObjectComponent>(entity);
    if (!pSender->GetCellComponent().IsInRange(m_world.get<CellIdComponent>(entity), pCharacter && pCharacter->IsDragon()))
        return;

    if (message.Private)
    {
        if (pCharacter && !pCharacter->IsPlayer())
            m_world.get<InventoryComponent>(entity).Takes.Keep(message.Item.BaseId, pSender->GetUsername());
        return;
    }
    // The body may have changed hands while this was on its way. What somebody has taken out of it is gone all the same, or the next
    // one would find it once more. What the living one dropped or lost before this death is not meant.
    const bool late = pCharacter && pCharacter->IsDead() && message.Item.Count < 0 && !message.Drop && pOwner &&
                      message.OwnershipEpoch < pOwner->OwnershipEpoch && message.OwnershipEpoch >= pCharacter->DiedEpoch;
    if (pCharacter)
    {
        if (pCharacter->IsPlayer() || !pOwner || !pOwner->GetOwner() || !message.OwnershipEpoch ||
            (pOwner->OwnershipEpoch != message.OwnershipEpoch && !late))
            return;
    }
    else if (!pObject || !pObject->IsContainer || pOwner || message.OwnershipEpoch)
        return;

    const bool remoteInteraction = pOwner && pOwner->GetOwner() != pSender;
    auto& inventory = m_world.get<InventoryComponent>(entity).Content;
    NotifyInventoryChanges notify;
    notify.ServerId = message.ServerId;
    notify.OwnershipEpoch = pOwner ? pOwner->OwnershipEpoch : 0;
    notify.Sequence = ++m_nextSequence;
    const auto change = Gardner::CorpseRemoval(inventory, message.Item, pCharacter && pCharacter->IsDead());
    if (!Gardner::CanChangeStack(inventory, change, message.ExpectedCount, pCharacter != nullptr) ||
        !inventory.AddOrRemoveEntry(change))
    {
        // The sender's game has already done this. It hears what was turned down and settles it by itself, because only that game
        // knows what is in the bag. From now on a deposit is held by the sender's own copy alone.
        notify.Conflict = true;
        notify.Item = message.Item;
        notify.ExpectedCount = message.ExpectedCount;
        notify.Deposit = message.Deposit && message.Item.Count > 0;
        // What the game itself has added, for example with a death, is nobody's own.
        if (pCharacter && notify.Deposit)
            m_world.get<InventoryComponent>(entity).Takes.Keep(message.Item.BaseId, pSender->GetUsername());
        pSender->Send(notify);
        return;
    }

    if (pCharacter && !pCharacter->IsDead())
        m_world.get<InventoryComponent>(entity).Death.Observe(change, message.ExpectedCount, message.OwnershipEpoch,
                                                            GameServer::Get()->GetTick(), !remoteInteraction);
    if (pCharacter && pCharacter->IsDead())
        m_world.get<InventoryComponent>(entity).Takes.Note(change, message.ExpectedCount, pSender->GetUsername());
    if (pObject && pObject->TreasureBase)
    {
        if (change.Count > 0)
            pObject->TreasureBase = 0; // Never retain a chest after a deposit.
        else
            pObject->LootTaken = true;
    }

    if (pCharacter && !message.UpdateClients && !remoteInteraction)
        return;

    notify.ExpectedCount = message.ExpectedCount;
    notify.Item = change;
    // A replicated change can adjust ordinary NPC contents but can never materialize another dropped object.
    notify.Drop = false;
    if (!GameServer::Get()->SendToPlayersInRange(notify, entity, acMessage.GetSender()))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void InventoryService::OnInventorySnapshot(const PacketEvent<RequestInventorySnapshot>& acMessage) noexcept
{
    auto& message = acMessage.Packet;

    auto view = m_world.view<InventoryComponent, OwnerComponent>();

    const auto it = view.find(static_cast<entt::entity>(message.ServerId));

    if (it == view.end())
        return;

    const auto& ownerComponent = view.get<OwnerComponent>(*it);
    if (!ownerComponent.IsCurrentOwner(acMessage.pPlayer, message.OwnershipEpoch))
    {
        const uint32_t ownerId = ownerComponent.GetOwner() ? ownerComponent.GetOwner()->GetId() : 0;
        spdlog::debug(
            "Rejected inventory snapshot from player {:X} for actor {:X}; current owner is {:X} and requested epoch {} does not match {}",
            acMessage.pPlayer->GetId(), message.ServerId, ownerId, message.OwnershipEpoch, ownerComponent.OwnershipEpoch);
        return;
    }

    const auto* pCharacter = m_world.try_get<CharacterComponent>(*it);
    const auto* pCell = m_world.try_get<CellIdComponent>(*it);
    // Right behind a door a player's body still counts as outside, until its first movement arrives.
    if (!pCharacter || !pCell || !acMessage.pPlayer->GetCharacter() || !acMessage.pPlayer->AcceptInventorySequence(message.Sequence) ||
        (!pCharacter->IsPlayer() && !acMessage.pPlayer->GetCellComponent().IsInRange(*pCell, pCharacter->IsDragon())))
        return;

    auto& inventory = view.get<InventoryComponent>(*it).Content;
    if (!pCharacter->IsPlayer() && (!ShareCommonLoot() || inventory.LocalOnly || pCharacter->DiedInSession))
        return;
    const Inventory current = Gardner::ForInventoryPeer(message.CurrentInventory, pCharacter->IsPlayer());
    if (current == inventory)
        return;
    inventory = current;
    view.get<InventoryComponent>(*it).Takes.Restart();

    NotifyInventorySnapshot notify;
    notify.ServerId = message.ServerId;
    notify.OwnershipEpoch = message.OwnershipEpoch;
    notify.Sequence = ++m_nextSequence;
    notify.CurrentInventory = inventory;

    ShowGear(notify, *it, pCharacter->IsPlayer(), acMessage.GetSender());
}

void InventoryService::OnEquipmentChanges(const PacketEvent<RequestEquipmentChanges>& acMessage) noexcept
{
    const auto& message = acMessage.Packet;
    const auto entity = static_cast<entt::entity>(message.ServerId);
    if (!ShareCommonLoot() || !acMessage.pPlayer->GetCharacter() || !acMessage.pPlayer->AcceptInventorySequence(message.Sequence) ||
        !m_world.valid(entity) || !m_world.all_of<InventoryComponent, OwnerComponent, CharacterComponent, CellIdComponent>(entity) ||
        !m_world.get<OwnerComponent>(entity).IsCurrentOwner(acMessage.pPlayer, message.OwnershipEpoch))
        return;
    const auto& character = m_world.get<CharacterComponent>(entity);
    if (character.IsPlayer() || !acMessage.pPlayer->GetCellComponent().IsInRange(m_world.get<CellIdComponent>(entity), character.IsDragon()) ||
        !Gardner::StaticItem(message.ItemId) || (message.EquipSlotId && !Gardner::StaticItem(message.EquipSlotId)) ||
        (message.IsSpell && message.IsShout) || !Gardner::ShareableInventory(message.CurrentInventory))
        return;

    auto& inventory = m_world.get<InventoryComponent>(entity).Content;
    if (!Gardner::ShareableInventory(inventory))
        return;
    const auto holds = [&inventory](const GameId& acId, uint32_t aCount)
    {
        return aCount > 0 && std::any_of(inventory.Entries.begin(), inventory.Entries.end(), [&](const auto& acItem) {
            return acItem.BaseId == acId && static_cast<uint32_t>(acItem.Count) >= aCount;
        });
    };
    if (!message.IsSpell && !message.IsShout && !holds(message.ItemId, message.Count))
        return;
    for (const auto& item : message.CurrentInventory.Entries)
        if (!item.IsWorn() || !holds(item.BaseId, item.Count))
            return;

    inventory.UpdateEquipment(message.CurrentInventory);
    NotifyEquipmentChanges notify;
    notify.Sequence = ++m_nextSequence;
    notify.ServerId = message.ServerId;
    notify.OwnershipEpoch = message.OwnershipEpoch;
    notify.ItemId = message.ItemId;
    notify.EquipSlotId = message.EquipSlotId;
    notify.Count = message.Count;
    notify.Unequip = message.Unequip;
    notify.IsSpell = message.IsSpell;
    notify.IsShout = message.IsShout;

    const entt::entity cOrigin = static_cast<entt::entity>(message.ServerId);
    if (!GameServer::Get()->SendToPlayersInRange(notify, cOrigin, acMessage.GetSender()))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void InventoryService::OnWeaponDrawnRequest(const PacketEvent<DrawWeaponRequest>& acMessage) noexcept
{
    auto& message = acMessage.Packet;

    auto characterView = m_world.view<CharacterComponent, OwnerComponent>();
    const auto it = characterView.find(static_cast<entt::entity>(message.Id));

    if (it == std::end(characterView) || !characterView.get<OwnerComponent>(*it).IsCurrentOwner(acMessage.pPlayer, message.OwnershipEpoch))
        return;
    auto& actor = characterView.get<CharacterComponent>(*it);
    if (actor.IsDead() || actor.IsWeaponDrawn() == message.IsWeaponDrawn)
        return;

    // Whoever puts away the weapon from a fight in another game is not about to arrest anybody.
    auto& owner = characterView.get<OwnerComponent>(*it);
    owner.JustDrew = message.IsWeaponDrawn;
    if (!message.IsWeaponDrawn && !std::exchange(owner.OldFight, false) && Gardner::GuardMember(actor.FactionsContent))
        owner.GuardSheathedAt = GameServer::Get()->GetTick();
    actor.SetWeaponDrawn(message.IsWeaponDrawn);
    NotifyDrawWeapon notify{};
    notify.Id = message.Id;
    notify.OwnershipEpoch = message.OwnershipEpoch;
    notify.IsWeaponDrawn = message.IsWeaponDrawn;
    ShowGear(notify, *it, actor.IsPlayer(), acMessage.GetSender());
}

namespace
{
void SendDrop(Player* apPlayer, const GroundDrop& acDrop, GroundAction aAction)
{
    if (!apPlayer)
        return;
    NotifyGroundDrop msg;
    msg.Drop = acDrop;
    msg.Drop.Action = aAction;
    apPlayer->Send(msg);
}

bool NearDrop(World& aWorld, Player* apPlayer, const GroundDrop& acDrop, float aDistance) noexcept
{
    if (!apPlayer || !apPlayer->GetParty().MembershipId || !apPlayer->GetParty().JoinedPartyId ||
        apPlayer->GetCellComponent().Place() != acDrop.Cell || !apPlayer->GetCharacter())
        return false;
    // What lies on the floor of one home is not in the other one.
    if (const auto* pOwner = aWorld.GetPlayerManager().GetById(acDrop.Owner); !pOwner || pOwner->GetCellComponent().House != apPlayer->GetCellComponent().House)
        return false;
    const auto entity = *apPlayer->GetCharacter();
    return aWorld.valid(entity) && aWorld.all_of<CharacterComponent, MovementComponent>(entity) &&
           !aWorld.get<CharacterComponent>(entity).IsDead() &&
           Gardner::WithinReach(acDrop.Position, aWorld.get<MovementComponent>(entity).Position, aDistance);
}
}

// The one place that decides whether a thing has changed hands. Neither the giver nor the receiver acts on anything else.
void InventoryService::CloseDrop(const Exchange& acTrade, bool aSuccess) noexcept
{
    const auto& drop = acTrade.Drop;
    if (acTrade.ReceiverMembership)
    {
        if (m_ended.size() >= 256)
            m_ended.erase(m_ended.begin());
        m_ended.push_back(acTrade);
        m_ended.back().Drop.Action = aSuccess ? GroundAction::Finish : GroundAction::Cancel;
    }
    auto* giver = m_world.GetPlayerManager().GetById(drop.Owner);
    if (giver)
    {
        SendDrop(giver, drop, aSuccess ? GroundAction::Finish : GroundAction::Cancel);
        for (auto* other : m_world.GetPlayerManager())
            if (other != giver && other->GetParty().MembershipId &&
                other->GetParty().JoinedPartyId == giver->GetParty().JoinedPartyId)
                SendDrop(other, drop, GroundAction::Withdraw);
    }
    if (acTrade.ReceiverMembership)
        SendDrop(m_world.GetPlayerManager().GetById(acTrade.Receiver), drop, aSuccess ? GroundAction::Finish : GroundAction::Cancel);
}

void InventoryService::ExpireGroundDrops(const UpdateEvent&) noexcept
{
    using namespace std::chrono_literals;
    const auto now = Clock::now();
    for (auto it = m_drops.begin(); it != m_drops.end();)
    {
        const auto& trade = it->second;
        const bool released = trade.Drop.Action == GroundAction::Release;
        const auto elapsed = now - trade.Seen;
        // Before release, a disconnected party member cannot complete the
        // handshake. Let the owner reclaim the original immediately.
        // After it only the receiver's word counts, and it has not come from one who has left. The receiver places nothing
        // before this server has confirmed that word, so the owner can have the original back.
        const auto* giver = m_world.GetPlayerManager().GetById(trade.Drop.Owner);
        const auto* receiver = trade.ReceiverMembership ? m_world.GetPlayerManager().GetById(trade.Receiver) : nullptr;
        const bool left = released ? !receiver :
                                     !giver || giver->GetParty().MembershipId != trade.Membership ||
                                     (trade.ReceiverMembership && (!receiver || receiver->GetParty().MembershipId != trade.ReceiverMembership));
        if (!left && elapsed < (released ? 30s : 8s))
        {
            ++it;
            continue;
        }
        if (released)
            spdlog::warn("Party drop {} has no receipt and goes back, receiver left {}", trade.Drop.Token, left);
        CloseDrop(trade, false);
        it = m_drops.erase(it);
    }
}

void InventoryService::OnGroundDrop(const PacketEvent<RequestGroundDrop>& acMessage) noexcept
{
    using enum GroundAction;
    const auto& request = acMessage.Packet.Drop;
    auto* sender = acMessage.pPlayer;
    if (!request.Token || !request.Cell || !Gardner::Transferable(request.Base))
        return;
    auto* owner = m_world.GetPlayerManager().GetById(request.Owner);
    const auto now = Clock::now();
    auto it = m_drops.find(request.Owner);
    if (request.Action == Offer)
    {
        if (!bPartyDrops || !ShareCommonLoot() || sender != owner || !NearDrop(m_world, owner, request, 1280.f))
            return;
        if (it != m_drops.end())
        {
            if (it->second.Drop.Action != Offer)
                return;
            if (it->second.Drop.Token == request.Token)
            {
                if (!Gardner::SameDrop(it->second.Drop, request) || it->second.Membership != owner->GetParty().MembershipId ||
                    now - it->second.Seen < std::chrono::milliseconds(200))
                    return;
            }
            else
            {
                if (!owner->AcceptInventorySequence(request.Token))
                    return;
                CloseDrop(it->second, false);
            }
        }
        else if (!owner->AcceptInventorySequence(request.Token))
            return;

        m_drops[request.Owner] = {request, now, owner->GetParty().MembershipId};
        for (auto* other : m_world.GetPlayerManager())
            if (other != owner && other->GetParty().JoinedPartyId == owner->GetParty().JoinedPartyId &&
                m_world.ctx().at<TradeService>().CanHandOff(owner, other, request.Base.BaseId) &&
                NearDrop(m_world, other, request, 1280.f))
                SendDrop(other, request, Offer);
        return;
    }
    if (it == m_drops.end() || !Gardner::SameDrop(request, it->second.Drop))
    {
        if (request.Action != Ready && request.Action != Received)
            return;
        // Somebody lost the connection in the middle of a handoff and asks how it has ended. They have another number since then.
        // Whoever still has the old one has been told. After a new start of this server nobody knows, and that is said as well.
        const auto ended = std::find_if(m_ended.begin(), m_ended.end(), [&](const auto& acEnded) { return Gardner::SameDrop(acEnded.Drop, request); });
        if (ended == m_ended.end())
            SendDrop(sender, request, None);
        else if (sender->GetId() != request.Owner && sender->GetId() != ended->Receiver)
            SendDrop(sender, request, ended->Drop.Action);
        return;
    }
    auto& trade = it->second;
    auto& drop = trade.Drop;
    if (request.Action == Claim && drop.Action == Offer && bPartyDrops && ShareCommonLoot() &&
        owner && sender != owner && owner->GetParty().MembershipId == trade.Membership &&
        m_world.ctx().at<TradeService>().CanHandOff(owner, sender, drop.Base.BaseId) &&
        sender->GetParty().JoinedPartyId == owner->GetParty().JoinedPartyId &&
        NearDrop(m_world, sender, drop, 224.f) && NearDrop(m_world, owner, drop, 1280.f))
    {
        trade.Receiver = sender->GetId();
        trade.ReceiverMembership = sender->GetParty().MembershipId;
        trade.Seen = now;
        drop.Action = Hold;
        SendDrop(owner, drop, Hold);
        return;
    }
    auto* other = trade.ReceiverMembership ? m_world.GetPlayerManager().GetById(trade.Receiver) : nullptr;
    if (drop.Action == Release)
    {
        // A release is irrevocable unless the elected receiver explicitly wants nothing placed, or leaves.
        if (sender != other || (request.Action != Received && request.Action != Cancel))
            return;
        const bool success = request.Action == Received;
        CloseDrop(trade, success);
        spdlog::info("Party drop {} {}", drop.Token, success ? "received" : "returned");
    }
    else if (sender == owner && request.Action == Ready && drop.Action == Hold)
    {
        if (other && bPartyDrops && ShareCommonLoot() && other->GetParty().MembershipId == trade.ReceiverMembership &&
            m_world.ctx().at<TradeService>().CanHandOff(owner, other, drop.Base.BaseId) &&
            owner->GetParty().MembershipId == trade.Membership && owner->GetParty().JoinedPartyId == other->GetParty().JoinedPartyId &&
            NearDrop(m_world, owner, drop, 1280.f) && NearDrop(m_world, other, drop, 224.f))
        {
            trade.Seen = now;
            drop.Action = Release;
            SendDrop(other, drop, Release);
            return;
        }
        CloseDrop(trade, false);
    }
    else if ((sender == owner && (request.Action == Withdraw || request.Action == Cancel)) ||
             (sender == other && request.Action == Cancel))
        CloseDrop(trade, false);
    else
        return;
    m_drops.erase(it);
}
