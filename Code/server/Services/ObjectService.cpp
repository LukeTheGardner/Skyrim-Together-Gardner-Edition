#include <Services/ObjectService.h>
#include <Services/InventoryService.h>
#include <Gardner/InventoryPolicy.h>

#include <GameServer.h>
#include <World.h>
#include <Components.h>

#include <Events/PlayerLeaveCellEvent.h>

#include <Messages/ActivateRequest.h>
#include <Messages/NotifyActivate.h>
#include <Messages/LockChangeRequest.h>
#include <Messages/NotifyLockChange.h>
#include <Messages/AssignObjectsRequest.h>
#include <Messages/AssignObjectsResponse.h>
#include <Messages/RequestTableware.h>
#include <Messages/NotifyTableware.h>
#include <Gardner/Dishes.h>
#include <Setting.h>

namespace
{
Console::Setting bSyncTableware{"Gardner:bSyncTableware", "Share settled positions of common goblets and plates in Dragonsreach.", true};
}

ObjectService::ObjectService(World& aWorld, entt::dispatcher& aDispatcher)
    : m_world(aWorld)
{
    m_tablewareConnection = aDispatcher.sink<PacketEvent<RequestTableware>>().connect<&ObjectService::OnTableware>(this);
    m_leaveCellConnection = aDispatcher.sink<PlayerLeaveCellEvent>().connect<&ObjectService::OnPlayerLeaveCellEvent>(this);
    m_assignObjectConnection = aDispatcher.sink<PacketEvent<AssignObjectsRequest>>().connect<&ObjectService::OnAssignObjectsRequest>(this);
    m_activateConnection = aDispatcher.sink<PacketEvent<ActivateRequest>>().connect<&ObjectService::OnActivate>(this);
    m_lockChangeConnection = aDispatcher.sink<PacketEvent<LockChangeRequest>>().connect<&ObjectService::OnLockChange>(this);
}

// TODO(cosideci): the cell handling of objects need to be revamped.
// We already store the location and worldspace of the mod through CellIdComponent.
// Clients need a message saying the entity was destroyed.
void ObjectService::OnPlayerLeaveCellEvent(const PlayerLeaveCellEvent& acEvent) noexcept
{
    bool empty = true;
    for (const Player* pPlayer : m_world.GetPlayerManager())
        empty &= pPlayer->GetCellComponent().Cell != acEvent.OldCell;
    if (empty && acEvent.OldCell == GameId(0, Gardner::Hall))
        m_dishes.clear();

    Retire([&](Gardner::Realm, GameId aCell) { return aCell == acEvent.OldCell; });
}

void ObjectService::LeaveRealm(const Gardner::Realm aRealm) noexcept
{
    Retire([&](Gardner::Realm aHome, GameId) { return aHome == aRealm; });
}

template <class T> void ObjectService::Retire(T&& aSelect) noexcept
{
    const auto watched = [&](const Gardner::Realm aHome, const GameId aCell)
    {
        for (const Player* pPlayer : m_world.GetPlayerManager())
            if (pPlayer->GetRealm() == aHome && pPlayer->GetCellComponent().Cell == aCell)
                return true;
        return false;
    };

    auto objectView = m_world.view<ObjectComponent, CellIdComponent, RealmComponent>();
    Vector<entt::entity> toDestroy;

    for (auto entity : objectView)
    {
        const auto& cellIdComponent = objectView.get<CellIdComponent>(entity);
        const auto home = objectView.get<RealmComponent>(entity).Home;

        if (!aSelect(home, cellIdComponent.Cell) || watched(home, cellIdComponent.Cell))
            continue;

        const auto& object = objectView.get<ObjectComponent>(entity);
        // Also a chest that nobody has touched yet. Both games already agreed on its contents.
        if (object.TreasureBase && InventoryService::ShareCommonLoot() &&
            m_world.all_of<FormIdComponent, InventoryComponent>(entity))
        {
            m_world.GetRealmService().Remember(home).Chests.Record(m_world.get<FormIdComponent>(entity).Id, cellIdComponent.Cell,
                              cellIdComponent.WorldSpaceId, object.TreasureBase, m_world.get<InventoryComponent>(entity).Content);
        }
        toDestroy.push_back(entity);
    }

    for (auto& entity : toDestroy)
    {
        m_world.destroy(entity);
    }
}

// NOTE: this whole system kinda relies on all objects in a cell being static.
// This is fine for containers and doors, but if this system is expanded, think of temporaries.
void ObjectService::OnAssignObjectsRequest(const PacketEvent<AssignObjectsRequest>& acMessage) noexcept
{
    auto view = m_world.view<FormIdComponent, ObjectComponent, InventoryComponent>();
    auto& chests = m_world.GetRealmService().Remember(acMessage.pPlayer->GetRealm()).Chests;

    AssignObjectsResponse response;
    size_t entries{};
    auto queue = [&](ObjectData& aObject)
    {
        const size_t next = aObject.CurrentInventory.Entries.size();
        if (Gardner::FlushObjectBatch(response.Objects.size(), entries, next))
        {
            acMessage.pPlayer->Send(response);
            response.Objects.clear();
            entries = 0;
        }
        entries += next;
        response.Objects.push_back(std::move(aObject));
    };

    // The player who took something returns. A changed chest cannot offer a fresh roll.
    auto resume = [&](const ObjectData& aRequest, ObjectComponent& aObject, Inventory& aContent)
    {
        if (auto known = chests.Resume(aRequest.Id, aRequest.CellId, aRequest.WorldSpaceId))
        {
            aObject.TreasureBase = known->first;
            aObject.LootTaken = true;
            aContent = std::move(known->second);
            spdlog::info("Kept dungeon treasure {:X} for a returning player", aRequest.Id.BaseId);
        }
    };

    // Preserve the binding even when the first observer has not seen
    // a generated roll yet. A withheld placeholder cannot accept a debit.
    auto bindRoll = [&](const ObjectData& aRequest, ObjectComponent& aObject, Inventory& aContent)
    {
        aContent = Gardner::ForInventoryPeer(aRequest.CurrentInventory, false, false);
        if (Gardner::RetiredTreasure::Waiting(aRequest.Id, aRequest.CellId, aRequest.TreasureBase, aContent))
        {
            aObject.TreasureBase = aRequest.TreasureBase;
            aContent = Gardner::WithheldInventory();
            return;
        }
        if (!aRequest.TreasureBase)
            return resume(aRequest, aObject, aContent);
        if (Gardner::RetiredTreasure::Ready(aRequest.Id, aRequest.CellId, aRequest.TreasureBase, aContent))
            aObject.TreasureBase = aRequest.TreasureBase;
        auto earlier = chests.Take(aRequest.Id, aRequest.CellId, aRequest.WorldSpaceId, aObject.TreasureBase, aContent);
        if (earlier)
        {
            aContent = std::move(*earlier);
            aObject.LootTaken = true;
            spdlog::info("Restored dungeon treasure {:X}", aRequest.Id.BaseId);
        }
    };

    for (const ObjectData& object : acMessage.Packet.Objects)
    {
        CellIdComponent location(object.CellId, object.WorldSpaceId, object.CurrentCoords);
        if (const auto& here = acMessage.pPlayer->GetCellComponent(); here.Cell == object.CellId)
            location.House = here.House;
        if (!Gardner::StaticItem(object.Id) || object.Id == GameId(0, 0x14) || !object.CellId ||
            !acMessage.pPlayer->GetCellComponent().IsInRange(location, false))
            continue;

        const auto iter = std::find_if(
            std::begin(view), std::end(view),
            [&](auto entity)
            {
                const auto& formIdComponent = view.get<FormIdComponent>(entity);
                return formIdComponent.Id == object.Id && m_world.Shares(acMessage.pPlayer, entity);
            });

        if (iter != std::end(view))
        {
            ObjectData objectData;
            objectData.ServerId = World::ToInteger(*iter);

            auto& formIdComponent = view.get<FormIdComponent>(*iter);
            objectData.Id = formIdComponent.Id;

            auto& objectComponent = view.get<ObjectComponent>(*iter);
            const auto& stored = m_world.get<CellIdComponent>(*iter);
            if (stored.Cell != location.Cell || stored.WorldSpaceId != location.WorldSpaceId || objectComponent.IsContainer != object.IsContainer ||
                !acMessage.pPlayer->GetCellComponent().IsInRange(stored, false))
                continue;
            objectData.IsContainer = objectComponent.IsContainer;
            objectData.TreasureBase = objectComponent.TreasureBase;
            objectData.CellId = stored.Cell;
            objectData.WorldSpaceId = stored.WorldSpaceId;
            objectData.CurrentCoords = stored.CenterCoords;

            auto& inventoryComponent = view.get<InventoryComponent>(*iter);
            const bool waiting = InventoryService::ShareCommonLoot() && objectComponent.IsContainer && !objectComponent.LootTaken &&
                                 objectComponent.TreasureBase && inventoryComponent.Content.LocalOnly;
            if (waiting && !object.TreasureBase)
                resume(object, objectComponent, inventoryComponent.Content);
            else if (waiting && objectComponent.TreasureBase == object.TreasureBase &&
                     Gardner::RetiredTreasure::Ready(object.Id, stored.Cell, object.TreasureBase, object.CurrentInventory))
            {
                bindRoll(object, objectComponent, inventoryComponent.Content);
                spdlog::info("Accepted first ready treasure roll on {:X}, {} ordinary stacks", object.Id.BaseId,
                             inventoryComponent.Content.Entries.size());
            }
            objectData.CurrentInventory = InventoryService::ShareCommonLoot() ? inventoryComponent.Content : Gardner::WithheldInventory();

            objectData.IsSenderFirst = false;

            queue(objectData);
        }
        else
        {
            const auto cEntity = m_world.create();

            m_world.emplace<FormIdComponent>(cEntity, object.Id);
            m_world.emplace<RealmComponent>(cEntity, acMessage.pPlayer->GetRealm());

            auto& objectComponent = m_world.emplace<ObjectComponent>(cEntity, acMessage.pPlayer);
            objectComponent.IsContainer = object.IsContainer;

            m_world.emplace<CellIdComponent>(cEntity, location);
            auto& inventoryComp = m_world.emplace<InventoryComponent>(cEntity);
            if (object.IsContainer && InventoryService::ShareCommonLoot())
                bindRoll(object, objectComponent, inventoryComp.Content);
            else
                inventoryComp.Content = Gardner::WithheldInventory();

            ObjectData objectData;
            objectData.Id = object.Id;
            objectData.ServerId = World::ToInteger(cEntity);
            objectData.IsSenderFirst = !objectComponent.LootTaken;
            objectData.TreasureBase = objectComponent.TreasureBase;
            objectData.CellId = location.Cell;
            objectData.WorldSpaceId = location.WorldSpaceId;
            objectData.CurrentCoords = location.CenterCoords;
            objectData.IsContainer = object.IsContainer;
            objectData.CurrentInventory = inventoryComp.Content;

            queue(objectData);
        }
    }

    if (!response.Objects.empty())
        acMessage.pPlayer->Send(response);
}

namespace
{
// Whether somebody is where another player has just used something. The same room in another home is somewhere else.
bool IsThere(const Player* apPlayer, const Player* apUser, const GameId& acCell) noexcept
{
    const auto &here = apPlayer->GetCellComponent(), &there = apUser->GetCellComponent();
    return here.Cell == acCell && (there.Cell != acCell || here.IsSameRoom(there));
}
}

void ObjectService::OnActivate(const PacketEvent<ActivateRequest>& acMessage) const noexcept
{
    // Only the game that simulates an actor knows what they used. Which objects may move elsewhere is up to the games.
    if (!m_world.Owns(acMessage.pPlayer, static_cast<entt::entity>(acMessage.Packet.ActivatorId)))
        return;
    if (Gardner::IsWaySign(acMessage.Packet.PreActivationOpenState))
        return OnWay(acMessage);

    NotifyActivate notifyActivate;
    notifyActivate.Id = acMessage.Packet.Id;
    notifyActivate.ActivatorId = acMessage.Packet.ActivatorId;
    notifyActivate.PreActivationOpenState = acMessage.Packet.PreActivationOpenState;

    for (auto pPlayer : m_world.GetPlayerManager())
    {
        if (pPlayer != acMessage.pPlayer && pPlayer->GetRealm() == acMessage.pPlayer->GetRealm() &&
            IsThere(pPlayer, acMessage.pPlayer, acMessage.Packet.CellId))
        {
            pPlayer->Send(notifyActivate);
        }
    }
}

// A gate, a bridge or a puzzle that this player's game has seen open. Friends who are there hear of it, and those who come later.
void ObjectService::OnWay(const PacketEvent<ActivateRequest>& acMessage) const noexcept
{
    const auto& request = acMessage.Packet;
    Player* const pSender = acMessage.pPlayer;
    const auto reaches = [&](const Player* apPlayer)
    {
        // Outdoors a gate can stand in the next cell.
        const auto &here = apPlayer->GetCellComponent(), &there = pSender->GetCellComponent();
        return IsThere(apPlayer, pSender, request.CellId) || (!here.IsInInteriorCell() && here.WorldSpaceId == there.WorldSpaceId);
    };
    if (!Gardner::ValidWaySign(request.PreActivationOpenState) || !Gardner::StaticItem(request.Id) || !reaches(pSender))
        return;

    const auto realm = pSender->GetRealm();
    const double hours = m_world.GetCalendarService().GetHoursPassed(realm);
    auto& ways = m_world.GetRealmService().Remember(realm).Ways;
    NotifyActivate notify;
    notify.ActivatorId = request.ActivatorId;
    if (request.PreActivationOpenState == Gardner::WayAsk)
    {
        ways.Each(request.CellId.LogFormat(), hours,
                  [&](uint64_t aThing, uint8_t aSign)
                  {
                      notify.Id = GameId(static_cast<uint32_t>(aThing >> 32), static_cast<uint32_t>(aThing));
                      notify.PreActivationOpenState = aSign;
                      pSender->Send(notify);
                  });
        // That was all. Without this nobody could tell whether nothing is open or the question got lost.
        notify.Id = request.Id;
        notify.PreActivationOpenState = Gardner::WayAsk;
        pSender->Send(notify);
        return;
    }

    ways.Record(request.Id.LogFormat(), request.CellId.LogFormat(), request.PreActivationOpenState, hours);
    notify.Id = request.Id;
    notify.PreActivationOpenState = request.PreActivationOpenState;
    // Two friends can turn the same pillar at the same time. The sender gets their own news back, so everybody knows which one
    // was the last.
    const bool picture = request.PreActivationOpenState >= Gardner::Turned;
    for (Player* pPlayer : m_world.GetPlayerManager())
        if ((picture || pPlayer != pSender) && pPlayer->GetRealm() == realm && reaches(pPlayer))
            pPlayer->Send(notify);
}

void ObjectService::OnLockChange(const PacketEvent<LockChangeRequest>& acMessage) const noexcept
{
    // Nothing is kept for later. Whoever comes afterwards finds the lock as their own save has it.
    NotifyLockChange notifyLockChange;
    notifyLockChange.Id = acMessage.Packet.Id;

    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        if (pPlayer == acMessage.pPlayer || pPlayer->GetRealm() != acMessage.pPlayer->GetRealm())
            continue;

        if (IsThere(pPlayer, acMessage.pPlayer, acMessage.Packet.CellId))
            pPlayer->Send(notifyLockChange);
    }
}


void ObjectService::OnTableware(const PacketEvent<RequestTableware>& acMessage) noexcept
{
    const auto& state = acMessage.Packet.PositionData;
    auto* sender = acMessage.pPlayer;
    const auto& party = sender->GetParty();
    const auto hall = GameId(0, Gardner::Hall);
    if (!bSyncTableware || !party.JoinedPartyId || party.MembershipId != state.Membership ||
        !Gardner::KnownDish(state) || sender->GetCellComponent().Cell != hall ||
        !sender->GetCellComponent().IsInInteriorCell() || !sender->GetCharacter() ||
        !m_world.valid(*sender->GetCharacter()) || !m_world.all_of<MovementComponent>(*sender->GetCharacter()))
        return;
    const auto& origin = m_world.get<MovementComponent>(*sender->GetCharacter()).Position;
    if (!Gardner::CloseDish(origin, state.After, 1800.f) ||
        (state.Moved ? !Gardner::DishMoved(state.Before, state.After) : state.Before != state.After))
        return;

    const auto key = std::make_pair(*party.JoinedPartyId, state.Reference.BaseId);
    auto it = m_dishes.find(key);
    if (it == m_dishes.end())
    {
        if (!state.Moved && m_dishes.size() < 1024)
            m_dishes.emplace(key, state.After);
        return;
    }
    auto& previous = it->second;
    if (!Gardner::DishMoved(previous, state.After))
        return;
    NotifyTableware notify;
    notify.PositionData = state;
    auto& change = notify.PositionData;
    change.Moved = true;
    // A new observer may have seen the same goblet already on the floor.
    // Only agree on an older fall if the two positions are close and differ in height.
    if (!state.Moved && std::abs(previous.z - state.After.z) < 18.f)
        return;
    if ((state.Moved && !Gardner::CloseDish(previous, state.Before, 12.f)) ||
        (!state.Moved && state.After.z > previous.z))
    {
        change.Before = state.After;
        change.After = previous;
        sender->Send(notify);
        return;
    }
    change.Before = previous;
    previous = state.After;
    for (auto* member : m_world.GetPlayerManager())
    {
        if (member == sender || member->GetParty().JoinedPartyId != party.JoinedPartyId ||
            member->GetCellComponent().Cell != hall || !member->GetParty().MembershipId)
            continue;
        change.Membership = member->GetParty().MembershipId;
        member->Send(notify);
    }
}
