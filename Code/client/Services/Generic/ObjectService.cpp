#include <Services/ObjectService.h>
#include <Gardner/InventoryPolicy.h>
#include <Gardner/Ways.h>
#include <Gardner/Homes.h>
#include <Gardner/Merchants.h>
#include <Gardner/RetiredTreasure.h>
#include <Services/InventoryService.h>

#include <World.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Events/CellChangeEvent.h>
#include <Events/WorldChangedEvent.h>
#include <Events/ActivateEvent.h>
#include <Events/LockChangeEvent.h>
#include <Messages/ServerTimeSettings.h>
#include <Messages/AssignObjectsRequest.h>
#include <Messages/AssignObjectsResponse.h>
#include <Messages/ActivateRequest.h>
#include <Messages/NotifyActivate.h>
#include <Messages/LockChangeRequest.h>
#include <Messages/NotifyLockChange.h>
#include <Messages/RequestTableware.h>
#include <Messages/NotifyTableware.h>
#include <Gardner/Dishes.h>
#include <Services/PapyrusService.h>
#include <Services/PassageService.h>
#include <Services/DiscoveryService.h>
#include <Games/Skyrim/Interface/UI.h>

#include <PlayerCharacter.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Forms/BGSEncounterZone.h>
#include <Forms/TESFaction.h>
#include <Games/ActorExtension.h>
#include <Games/TES.h>

#include <inttypes.h>
#include <unordered_set>

ObjectService::ObjectService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport)
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_tablewareConnection = aDispatcher.sink<NotifyTableware>().connect<&ObjectService::OnTableware>(this);
    m_watchConnection = aDispatcher.sink<UpdateEvent>().connect<&ObjectService::WatchTableware>(this);
    m_waitingConnection = aDispatcher.sink<UpdateEvent>().connect<&ObjectService::RepeatWaiting>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&ObjectService::OnDisconnected>(this);
    m_cellChangeConnection = aDispatcher.sink<CellChangeEvent>().connect<&ObjectService::OnCellChange>(this);
    m_worldChangedConnection = aDispatcher.sink<WorldChangedEvent>().connect<&ObjectService::OnWorldChanged>(this);
    m_onActivateConnection = aDispatcher.sink<ActivateEvent>().connect<&ObjectService::OnActivate>(this);
    m_activateConnection = aDispatcher.sink<NotifyActivate>().connect<&ObjectService::OnActivateNotify>(this);
    m_lockChangeConnection = aDispatcher.sink<LockChangeEvent>().connect<&ObjectService::OnLockChange>(this);
    m_lockChangeNotifyConnection = aDispatcher.sink<NotifyLockChange>().connect<&ObjectService::OnLockChangeNotify>(this);
    m_assignObjectConnection = aDispatcher.sink<AssignObjectsResponse>().connect<&ObjectService::OnAssignObjectsResponse>(this);

    EventDispatcherManager::Get()->activateEvent.RegisterSink(this);
}

bool IsPlayerHome(const TESObjectCELL* pCell) noexcept
{
    if (pCell && Gardner::HomesteadRoom(pCell->formID))
        return true;

    if (pCell && pCell->loadedCellData && pCell->loadedCellData->encounterZone)
    {
        // Only return true if cell has the NoResetZone encounter zone
        if (pCell->loadedCellData->encounterZone->formID == 0xf90b1)
        {
            switch (pCell->formID)
            {
            case 0xeec55: // one known exception: Sinderion's Field Lab
                return false;
            default: return true;
            }
        }
    }

    return false;
}

// Find each loaded faction's containers for a jailed player's belongings and stolen items.
// Do not sync them: each player's items must stay separate (#700).
// Only compare the container pointers; never read through them.
Set<const TESObjectREFR*> GetPlayerStashContainers() noexcept
{
    Set<const TESObjectREFR*> containers{};

    ModManager* pModManager = ModManager::Get();
    if (!pModManager)
        return containers;

    for (const TESFaction* pFaction : pModManager->factions)
    {
        if (!pFaction)
            continue;

        if (pFaction->crimeData.playerInventoryContainer)
            containers.insert(pFaction->crimeData.playerInventoryContainer);

        if (pFaction->crimeData.stolenGoodsContainer)
            containers.insert(pFaction->crimeData.stolenGoodsContainer);
    }

    return containers;
}

// A lock says nothing about what lies behind it, so aContents is false for that.
bool ShouldSyncObject(const TESObjectREFR* apObject, const Set<const TESObjectREFR*>& acPlayerStashContainers, const bool aContents = true) noexcept
{
    if (!apObject || !apObject->baseForm || apObject->IsTemporary() || apObject->baseForm->formType != FormType::Container)
        return false;

    const uint32_t kind = apObject->baseForm->formID;
    if (acPlayerStashContainers.contains(apObject) || Gardner::MerchantChest(apObject->formID) ||
        (!World::Get().GetServerSettings().SyncPlayerHomes && (Gardner::HomesteadChest(kind) || (aContents && Gardner::KeepsItsThings(kind)))))
        return false;

    // A quest of this game uses it. Its reward and what the quest needs from it are there once for every player.
    if (apObject->extraData.Contains(ExtraDataType::AliasInstanceArray))
        return false;

    // Containers that a quest uses without giving them a role
    switch (apObject->formID)
    {
    case 0x39CF1: // Don't sync the chest in the "Diplomatic Immunity" quest
        return false;
    case 0x3EF03: // ...as well as in the "No One Escapes Cidhna Mine" quest
        return false;
    case 0xA6F8C: // What the first Companion wears is kept here during the ritual, and all of it goes back to them.
        return false;
    case 0x300A53E: // The barrel with building material at Windstad Manor, an ordinary one that a homestead uses like its chest
        return World::Get().GetServerSettings().SyncPlayerHomes;
    case 0x200F7CB: // The gyros that a mage near Fort Dawnguard asks for
        return false;
    default:
        return true;
    }
}

namespace
{
bool CanOfferTreasure(TESObjectREFR* apObject) noexcept
{
    return apObject && apObject->baseForm && apObject->baseForm->formType == FormType::Container &&
           Gardner::LootIds::TreasureChest(apObject->baseForm->formID) &&
           !apObject->IsDisabled() && !apObject->IsDeleted() && !apObject->IsStillLoading() &&
           !apObject->extraData.HasQuestObjectAlias() && !apObject->extraData.Contains(ExtraDataType::AliasInstanceArray) &&
           !(apObject->GetChangeFlags() & (TESObjectREFR::CHANGE_REFR_INVENTORY | TESObjectREFR::CHANGE_REFR_EXTRA_OWNERSHIP));
}
}

void ObjectService::RetryTreasure(TESObjectREFR* apOpening) noexcept
{
    const auto now = std::chrono::steady_clock::now();
    if (!apOpening && now < m_treasureAt)
        return;
    m_treasureAt = now + std::chrono::milliseconds(1000);
    auto view = m_world.view<WaitingForTreasure>();
    if (view.empty() || !m_transport.IsOnline() || !Gardner::g_boundary.Current(m_scanSession))
        return;
    auto* player = PlayerCharacter::Get();
    auto* ui = UI::Get();
    if (!player || !player->parentCell || player->parentCell->formID != m_scanCell || !player->parentCell->IsAttached() ||
        player->IsStillLoading() || !ui || ui->GetMenuOpen(BSFixedString("Loading Menu")) ||
        ui->GetMenuOpen(BSFixedString("Main Menu")) || (!apOpening && ui->GetMenuOpen(BSFixedString("ContainerMenu"))) ||
        IsPlayerHome(player->parentCell) || !DiscoveryService::UsesDefaultModlist())
        return;

    const auto stashes = GetPlayerStashContainers();
    for (auto entity : view)
    {
        auto& pending = view.get<WaitingForTreasure>(entity);
        auto* form = m_world.try_get<FormIdComponent>(entity);
        auto* binding = m_world.try_get<ObjectComponent>(entity);
        if (!form || !binding || binding->Id != pending.Request.ServerId || form->CheckedGeneratedLoot ||
            form->Id != m_world.GetModSystem().GetGameId(pending.Request.Id))
        {
            m_world.remove<WaitingForTreasure>(entity);
            continue;
        }
        if (apOpening && apOpening->formID != form->Id)
            continue;
        auto* chest = Cast<TESObjectREFR>(TESForm::GetById(form->Id));
        if (!chest || chest->GetParentCellEx() != player->parentCell || chest->IsStillLoading())
            continue;
        if (!ShouldSyncObject(chest, stashes) || !CanOfferTreasure(chest) || chest->baseForm->formID != pending.Request.TreasureBase)
        {
            form->CheckedGeneratedLoot = true;
            m_world.remove<WaitingForTreasure>(entity);
            continue;
        }
        if (!apOpening && (pending.Checks >= 60 || glm::distance(glm::vec3(chest->position), glm::vec3(player->position)) > 1536.f))
            continue;
        if (!apOpening)
            ++pending.Checks;
        const auto current = Gardner::TreasureStacks(chest->GetInventory());
        if (!Gardner::RetiredTreasure::Ready(pending.Request.Id, pending.Request.CellId, pending.Request.TreasureBase, current))
            continue;
        AssignObjectsRequest request;
        auto& obj = request.Objects.emplace_back(pending.Request);
        obj.ServerId = 0;
        obj.CurrentInventory = current;
        if (m_transport.Send(request))
        {
            spdlog::info("Treasure ready {:X} stacks {} opening {}", form->Id, current.Entries.size(), apOpening != nullptr);
            m_world.remove<WaitingForTreasure>(entity);
        }
    }
}

// The others may have emptied a chest while this player was elsewhere. Once changed, a chest
// cannot be aligned again. One that still holds exactly what was last in step can catch up.
bool ObjectService::CatchUpTreasure(TESObjectREFR* apChest, const Inventory& acCurrent, const Inventory& acRemote) noexcept
{
    const auto seen = m_seenTreasure.find(apChest->formID);
    auto* ui = UI::Get();
    if (seen == m_seenTreasure.end() || !Gardner::g_boundary.Current(seen->second.Session) || !ui ||
        ui->GetMenuOpen(BSFixedString("ContainerMenu")) || apChest->IsDisabled() || apChest->IsDeleted() || apChest->IsStillLoading() ||
        apChest->extraData.HasQuestObjectAlias() || apChest->extraData.Contains(ExtraDataType::AliasInstanceArray))
        return false;
    const auto missed = Gardner::MissedWithdrawals(acCurrent, seen->second.Ordinary, acRemote);
    if (!missed)
        return false;
    // Only what others have by now is taken out, so each change counts by itself. If the game refuses one, the next visit goes on from
    // what is left. Otherwise the contents would never fit again, and what was refused could be taken a second time.
    bool whole = true;
    for (const auto& change : *missed)
        whole &= apChest->AddOrRemoveItem(change);
    if (!whole)
    {
        if (auto left = Gardner::TreasureStacks(apChest->GetInventory()); !left.LocalOnly && !left.Partial)
            seen->second.Ordinary = std::move(left);
        return false;
    }
    spdlog::info("Treasure {:X} caught up with {} withdrawals", apChest->formID, missed->size());
    return true;
}

void ObjectService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    // World::ResetReplication clears actor and object bindings together after the disconnect handlers.
    m_seenTreasure.clear();
    m_dishes.clear();
    m_membership = 0;
    m_scansLeft = 0;
}

void ObjectService::ForgetBindings() noexcept
{
    m_dishes.clear();
    m_membership = 0;
    m_scansLeft = 0;
    // Remember only what the others can really have taken from. A chest with something a player
    // put in is forgotten. The next one to open it gets a roll of their own, which says nothing about this one.
    // One that only went local keeps what was last in step.
    const auto bound = m_world.view<ObjectComponent, FormIdComponent>();
    for (auto entity : bound)
    {
        const auto& form = bound.get<FormIdComponent>(entity);
        const auto* link = m_world.try_get<LinkedTreasure>(entity);
        // Nobody could compare this chest during the visit. What was remembered before still counts, and
        // only for exactly the same contents.
        if (!link)
            continue;
        if (!link->Kept)
            m_seenTreasure.erase(form.Id);
        else if (m_seenTreasure.size() < 256 || m_seenTreasure.contains(form.Id))
            m_seenTreasure[form.Id] = {Gardner::g_boundary.Capture(), link->Ordinary};
    }
    // Server object ids are retired when the last observer leaves a cell.
    // Discard just the network bindings. Never delete a Skyrim reference.
    const auto old = m_world.view<ObjectComponent>();
    Vector<entt::entity> stale(old.begin(), old.end());
    for (auto entity : stale)
        m_world.destroy(entity);
}

// Another party has chests of its own. Look around again as soon as no menu is open. What others have taken from theirs says
// nothing about what is left in the chests that this player has opened somewhere else.
void ObjectService::OnWorldChanged(const WorldChangedEvent&) noexcept
{
    ForgetBindings();
    m_seenTreasure.clear();
    if (!m_transport.IsOnline() || !m_scanCell)
        return;
    m_scanSession = Gardner::g_boundary.Capture();
    m_scansLeft = 3;
    m_scanAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(300);
}

void ObjectService::OnCellChange(const CellChangeEvent& acEvent) noexcept
{
    ForgetBindings();
    if (!m_transport.IsOnline())
        return;
    m_scanCell = m_world.GetModSystem().GetGameId(acEvent.CellId);
    m_scanSession = Gardner::g_boundary.Capture();
    m_scansLeft = 3;
    m_scanAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(700);
    DiscoverObjects(false);
}

void ObjectService::RetryDiscovery() noexcept
{
    const auto now = std::chrono::steady_clock::now();
    if (!m_scansLeft || now < m_scanAt)
        return;
    if (!m_transport.IsOnline() || !Gardner::g_boundary.Current(m_scanSession))
    {
        m_scansLeft = 0;
        return;
    }
    m_scanAt = now + std::chrono::milliseconds(500);
    auto* ui = UI::Get();
    auto* player = PlayerCharacter::Get();
    if (!player || !player->parentCell || player->parentCell->formID != m_scanCell || !player->parentCell->IsAttached() ||
        player->IsStillLoading() || !ui || ui->GetMenuOpen(BSFixedString("Loading Menu")) ||
        ui->GetMenuOpen(BSFixedString("Main Menu")) || ui->GetMenuOpen(BSFixedString("ContainerMenu")))
        return;
    --m_scansLeft;
    m_scanAt = now + std::chrono::seconds(m_scansLeft == 2 ? 2 : 5);
    DiscoverObjects(true);
}

void ObjectService::DiscoverObjects(bool aRetry) noexcept
{
    if (!m_transport.IsOnline() || !Gardner::g_boundary.Current(m_scanSession))
        return;

    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    TESObjectCELL* pCell = pPlayer ? pPlayer->parentCell : nullptr;
    if (!pCell || pCell->formID != m_scanCell)
        return;

    // Player homes should not be synced, so that chest contents,
    // which are often used as storage, are never accidentally wiped.
    if (!World::Get().GetServerSettings().SyncPlayerHomes && IsPlayerHome(pCell))
        return;

    GameId cellId{};
    if (!m_world.GetModSystem().GetServerModId(pCell->formID, cellId))
    {
        spdlog::error("Server cell id not found for cell form id {:X}", pCell->formID);
        return;
    }

    GameId worldSpaceId{};
    if (TESWorldSpace* pWorldSpace = pPlayer->GetWorldSpace())
    {
        if (!m_world.GetModSystem().GetServerModId(pWorldSpace->formID, worldSpaceId))
        {
            spdlog::error("Server world space id not found for world space form id {:X}", pWorldSpace->formID);
            return;
        }
    }

    Vector<FormType> formTypes = {FormType::Container};
    Vector<TESObjectREFR*> objects = pCell->GetRefsByFormTypes(formTypes);

    AssignObjectsRequest request{};
    size_t entries{};

    std::unordered_set<uint32_t> bound;
    if (aRetry)
    {
        const auto view = m_world.view<FormIdComponent, ObjectComponent>();
        for (auto entity : view)
            bound.insert(view.get<FormIdComponent>(entity).Id);
    }
    const Set<const TESObjectREFR*> playerStashContainers = GetPlayerStashContainers();
    const bool standard = DiscoveryService::UsesDefaultModlist() && !IsPlayerHome(pCell);

    for (TESObjectREFR* pObject : objects)
    {
        if (!pObject || bound.contains(pObject->formID) || pObject->GetParentCellEx() != pCell)
            continue;
        if (!ShouldSyncObject(pObject, playerStashContainers))
        {
            spdlog::debug("Excluding sync for {:X}", pObject->formID);
            continue;
        }

        ObjectData objectData{};
        objectData.CellId = cellId;
        objectData.WorldSpaceId = worldSpaceId;
        objectData.CurrentCoords = GridCellCoords::CalculateGridCellCoords(pObject->position.x, pObject->position.y);

        if (!m_world.GetModSystem().GetServerModId(pObject->formID, objectData.Id))
        {
            spdlog::error("Server form id not found for object with form id {:X}", pObject->formID);
            continue;
        }

        objectData.IsContainer = pObject->baseForm->formType == FormType::Container;
        // The first cell notification often precedes inventory creation.
        // A missing change list is not an empty authoritative chest.
        if (objectData.IsContainer && (pObject->IsDisabled() || pObject->IsDeleted() || pObject->IsStillLoading() ||
            !pObject->GetContainerChanges()))
            continue;
        const bool fresh = standard && objectData.IsContainer && CanOfferTreasure(pObject);
        if (fresh)
            objectData.TreasureBase = pObject->baseForm->formID;
        if (objectData.IsContainer)
        {
            const auto raw = pObject->GetInventory();
            objectData.CurrentInventory = Gardner::ChestStacks(raw, Gardner::LootIds::TreasureChest(pObject->baseForm->formID));
        }
        else
            objectData.CurrentInventory = Gardner::WithheldInventory();

        const size_t next = objectData.CurrentInventory.Entries.size();
        if (Gardner::FlushObjectBatch(request.Objects.size(), entries, next))
        {
            m_transport.Send(request);
            request.Objects.clear();
            entries = 0;
        }
        entries += next;
        request.Objects.push_back(std::move(objectData));
    }

    if (!request.Objects.empty())
        m_transport.Send(request);
}

void ObjectService::OnAssignObjectsResponse(const AssignObjectsResponse& acMessage) noexcept
{
    auto* pPlayer = PlayerCharacter::Get();
    auto* pCell = pPlayer ? pPlayer->parentCell : nullptr;
    if (!pCell || pCell->formID != m_scanCell || !Gardner::g_boundary.Current(m_scanSession) ||
        (!m_world.GetServerSettings().SyncPlayerHomes && IsPlayerHome(pCell)))
        return;
    const auto stashes = GetPlayerStashContainers();
    for (const ObjectData& objectData : acMessage.Objects)
    {
        if (!objectData.CellId || m_world.GetModSystem().GetGameId(objectData.CellId) != pCell->formID)
            continue;
        const uint32_t cObjectId = World::Get().GetModSystem().GetGameId(objectData.Id);
        TESObjectREFR* pObject = Cast<TESObjectREFR>(TESForm::GetById(cObjectId));
        if (!pObject)
        {
            spdlog::error("Object not found for form id {:X}", objectData.Id);
            continue;
        }

        if (!ShouldSyncObject(pObject, stashes) || pObject->GetParentCellEx() != pCell ||
            (pObject->baseForm->formType == FormType::Container) != objectData.IsContainer)
            continue;
        const auto entity = CreateObjectEntity(pObject->formID, objectData.ServerId);
        auto& form = m_world.get<FormIdComponent>(entity);
        if (form.Id != pObject->formID)
            continue;
        const bool treasure = objectData.IsContainer && Gardner::LootIds::TreasureChest(pObject->baseForm->formID);
        if (objectData.IsContainer && !form.CheckedGeneratedLoot)
        {
            const bool fresh = treasure && !IsPlayerHome(pCell) && DiscoveryService::UsesDefaultModlist() && CanOfferTreasure(pObject);
            const auto raw = pObject->GetInventory();
            const auto current = Gardner::ChestStacks(raw, treasure);
            const auto& remote = objectData.CurrentInventory;
            const bool sameBase = fresh && objectData.TreasureBase == pObject->baseForm->formID;
            const bool waiting = sameBase && (remote.LocalOnly || Gardner::RetiredTreasure::Waiting(
                objectData.Id, objectData.CellId, objectData.TreasureBase, current));
            form.SharedInventory = !waiting && !(treasure && (current.Partial || remote.Partial)) &&
                                   Gardner::MatchingContents(current, remote, false);
            if (treasure && !fresh && !waiting && !form.SharedInventory && objectData.TreasureBase == pObject->baseForm->formID)
                form.SharedInventory = CatchUpTreasure(pObject, current, remote);
            if (treasure)
            {
                spdlog::info("Treasure binding {:X} shared {} first {} private {} partial {}", form.Id, form.SharedInventory,
                             objectData.IsSenderFirst, current.LocalOnly || remote.LocalOnly, current.Partial || remote.Partial);
                spdlog::info("Treasure comparison {:X} local {} server {} localPrivate {} serverPrivate {} fresh {} pending {}",
                             form.Id, current.Entries.size(), remote.Entries.size(), current.LocalOnly, remote.LocalOnly, fresh, waiting);
            }
            if (waiting)
            {
                auto& pending = m_world.get_or_emplace<WaitingForTreasure>(entity);
                pending.Request = objectData;
                pending.Request.IsSenderFirst = false;
                pending.Request.CurrentInventory = {};
            }
            else
            {
                m_world.remove<WaitingForTreasure>(entity);
                form.CheckedGeneratedLoot = form.Compared = true;
                if (treasure && !current.LocalOnly && !remote.LocalOnly && !current.Partial && !remote.Partial &&
                    (form.SharedInventory || (sameBase && !objectData.IsSenderFirst &&
                     Gardner::RetiredTreasure::Ready(objectData.Id, objectData.CellId, objectData.TreasureBase, current) &&
                     Gardner::RetiredTreasure::Eligible(objectData.Id, objectData.CellId, objectData.TreasureBase, remote))))
                {
                    m_world.emplace_or_replace<LinkedTreasure>(entity, LinkedTreasure{remote, objectData.TreasureBase != 0});
                    if (!form.SharedInventory)
                        InventoryService::QueueGeneratedLoot(m_world, entity, remote, false);
                }
                // Both games held this loot together when this player left, and somebody has added or taken something since.
                // The chest stays local, but what both still hold is followed.
                else if (const auto seen = m_seenTreasure.find(form.Id); treasure && !remote.LocalOnly &&
                         seen != m_seenTreasure.end() && Gardner::g_boundary.Current(seen->second.Session))
                    m_world.emplace_or_replace<LinkedTreasure>(entity, LinkedTreasure{seen->second.Ordinary, true});
                // An improved weapon a player left in here keeps the chest local. Nobody has put anything into the server's
                // copy yet, so equal lists mean that the loot beside it is the common one. The rest is this player's own.
                else if (treasure && !remote.LocalOnly && !remote.Partial && objectData.TreasureBase == pObject->baseForm->formID &&
                         Gardner::MatchingContents(Gardner::LootBesideDeposit(raw), remote, false))
                {
                    auto& link = m_world.emplace_or_replace<LinkedTreasure>(entity, LinkedTreasure{remote, true});
                    for (const auto& item : raw.Entries)
                        if (auto id = item.BaseId; !remote.GetEntryById(id))
                            link.Own.insert(id);
                }
            }
        }
    }
}

entt::entity ObjectService::CreateObjectEntity(const uint32_t acFormId, const uint32_t acServerId) noexcept
{
    const auto view = m_world.view<FormIdComponent, ObjectComponent>();

    auto it = std::find_if(view.begin(), view.end(), [acServerId, view](entt::entity entity) { return view.get<ObjectComponent>(entity).Id == acServerId; });

    if (it != view.end())
        return *it;

    auto stale = std::find_if(view.begin(), view.end(), [acFormId, view](entt::entity entity)
    {
        return view.get<FormIdComponent>(entity).Id == acFormId;
    });
    if (stale != view.end())
        m_world.destroy(*stale);
    entt::entity entity = m_world.create();
    spdlog::info("Created object entity, server id: {:X}, form id {:X}", acServerId, acFormId);

    m_world.emplace<FormIdComponent>(entity, acFormId);
    m_world.emplace<ObjectComponent>(entity, acServerId);

    return entity;
}

// A gate has no open state of its own. Its script turns a flag as soon as the gate has arrived on the other side. The game sorts the
// variables of a script by name, see Tools/mover_ids.py in the lab. If this one has something else in their places, nobody shares it.
uint8_t ObjectService::LookAtGate(const TESObjectREFR* apGate, uint8_t aScript, const char** apWhyNot) noexcept
{
    const auto unknown = [apWhyNot](const char* acpWhy)
    {
        if (apWhyNot)
            *apWhyNot = acpWhy;
        return TESObjectREFR::kNone;
    };
    const auto& script = Gardner::GateScripts[aScript - 1];
    constexpr uint32_t kReference = 61; // the form type of a placed object
    auto* pVM = GameVM::Get();
    auto* pMachine = pVM ? pVM->virtualMachine : nullptr;
    auto* pHandles = pMachine ? pMachine->GetObjectHandlePolicy() : nullptr;
    if (!pHandles)
        return unknown("there is no script machine");

    const auto handle = pHandles->GetHandleForObject(kReference, apGate);
    const BSFixedString name(script.Name);
    auto& known = Gardner::g_knownScripts[aScript - 1];
    bool set = false, whole = true;
    for (int32_t place = known ? script.Flag : 0; script.Kinds[place]; ++place)
    {
        BSScript::Variable value;
        value.type = BSScript::Variable::kEmpty;
        value.data.pObj = nullptr;
        if (!pMachine->GetVariableValue(handle, name, place, value))
            return unknown("the game knows no such script or variable on it");
        // What nobody has set yet can be empty, but a flag always says one or the other.
        const char kind = value.type > BSScript::Variable::kBoolean ? 'o' : " osifb"[value.type];
        if (value.type != BSScript::Variable::kEmpty && kind != script.Kinds[place])
            return unknown("its script has other variables in their places");
        whole &= value.type != BSScript::Variable::kEmpty;
        if (place != script.Flag)
            continue;
        if (value.type != BSScript::Variable::kBoolean)
            return unknown("its script has not set its flag yet");
        set = value.data.b;
        if (known)
            break;
    }
    if (whole)
        known = true;
    return set == script.Good ? TESObjectREFR::kOpen : TESObjectREFR::kClosed;
}

bool ObjectService::StandsStill() noexcept
{
    const auto* pUI = UI::Get();
    return !pUI || pUI->numPausesGame;
}

Gardner::Touched ObjectService::Look(TESObjectREFR* apObject) noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(bool, ObjectReference, IsActivationBlocked);

    const auto held = [](TESObjectREFR* apReference, bool aGate = false)
    {
        // Most gates only listen to their lever, and the game may call that blocked. Their scripts hear the lever all the same.
        return apReference->extraData.HasQuestObjectAlias() || apReference->extraData.Contains(ExtraDataType::AliasInstanceArray) ||
               (!aGate && s_pIsActivationBlocked(apReference));
    };

    Gardner::Touched object{};
    object.Reference = apObject->formID;
    object.Door = apObject->baseForm->formType == FormType::Door && !apObject->extraData.Contains(ExtraDataType::Teleport);
    object.Held = held(apObject);
    const Lock* pLock = apObject->GetLock();
    object.Locked = pLock && pLock->IsLocked();

    static_assert(TESObjectREFR::kOpen == Gardner::OpenWay && TESObjectREFR::kClosed == Gardner::ClosedDoor);
    if (object.Door)
        object.OpenState = apObject->GetOpenState();
    if (const auto* pMover = Gardner::FindMover(object.Reference))
    {
        // A mod can give a lever another script or another door.
        object.Held |= !DiscoveryService::UsesDefaultModlist();
        if (pMover->Part)
        {
            auto* const pPart = Cast<TESObjectREFR>(TESForm::GetById(pMover->Part));
            object.Held |= !pPart || held(pPart, pMover->Gate != 0);
            if (pPart)
                object.OpenState = pMover->Gate ? LookAtGate(pPart, pMover->Gate) : pPart->GetOpenState();
        }
    }

    return object;
}

void ObjectService::OnActivate(const ActivateEvent& acEvent) noexcept
{
    if (!m_transport.IsConnected())
        return;

    // It can be gone by now, like an item that was picked up.
    TESObjectREFR* pObject = Cast<TESObjectREFR>(TESForm::GetById(acEvent.Object.Reference));
    if (!pObject || !pObject->baseForm)
        return;
    if (Lock* pLock = pObject->GetLock())
    {
        if (pLock->IsLocked())
            return;
    }

    const bool ownPlayer = acEvent.ActivatorId == 0x14;
    if (auto* actor = Cast<Actor>(pObject); actor && actor->IsDead())
    {
        if (ownPlayer)
            m_world.ctx().at<InventoryService>().BeginLoot(actor);
        return; // A second activation can run a corpse's scripts again.
    }
    if (pObject->baseForm->formType == FormType::Container)
    {
        // Contents already travel via sequenced deltas. Replaying an activation
        // on a different save can run the opener's scripts a second time.
        if (ownPlayer)
        {
            m_world.ctx().at<InventoryService>().BeginLoot(pObject);
            const bool treasure = Gardner::LootIds::TreasureChest(pObject->baseForm->formID);
            if (treasure)
                RetryTreasure(pObject);
            auto view = m_world.view<FormIdComponent, ObjectComponent>();
            bool bound = false;
            bool shared = false;
            for (auto entity : view)
            {
                auto& form = view.get<FormIdComponent>(entity);
                if (form.Id != pObject->formID)
                    continue;
                bound = true;
                if (treasure && form.SharedInventory)
                {
                    const auto* link = m_world.try_get<LinkedTreasure>(entity);
                    const auto actual = Gardner::TreasureStacks(pObject->GetInventory());
                    form.SharedInventory = link && !actual.Partial && Gardner::MatchingContents(actual, link->Ordinary, false);
                }
                shared = form.SharedInventory;
                break;
            }
            // A remote part of a large cell may attach after all entry
            // scans. Revisit unbound objects once the menu has closed.
            if (treasure && !bound && !m_scansLeft && m_transport.IsOnline() &&
                Gardner::g_boundary.Current(m_scanSession) && CanOfferTreasure(pObject))
            {
                m_scansLeft = 1;
                m_scanAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
                spdlog::info("Treasure discovery after opening {:X}", pObject->formID);
            }
            spdlog::info("Opened container {:X}, shared {} treasure {}", pObject->formID, shared, treasure);
        }
        return;
    }
    const bool shared = Gardner::MovesTogether(acEvent.Object);
    if (Gardner::FindMover(acEvent.Object.Reference))
        spdlog::info("Pulled {:X} for {}, what it moves stood at {}, held {}, locked {}", acEvent.Object.Reference, shared ? "the party" : "this game only",
                     acEvent.Object.OpenState, acEvent.Object.Held, acEvent.Object.Locked);
    if (!shared)
        return;
    ActivateRequest request;

    if (!m_world.GetModSystem().GetServerModId(pObject->formID, request.Id))
    {
        spdlog::error("Server form id not found for object form id {:X}", pObject->formID);
        return;
    }

    TESObjectCELL* pCell = pObject->GetParentCellEx();
    if (!pCell)
    {
        spdlog::error("Activated object has no parent cell: {:X}", pObject->formID);
        return;
    }

    if (!m_world.GetModSystem().GetServerModId(pCell->formID, request.CellId))
    {
        spdlog::error("Server cell id not found for cell form id {:X}", pCell->formID);
        return;
    }

    auto view = m_world.view<FormIdComponent>();
    const auto pEntity = std::find_if(std::begin(view), std::end(view), [id = acEvent.ActivatorId, view](entt::entity entity) { return view.get<FormIdComponent>(entity).Id == id; });

    if (pEntity == std::end(view))
    {
        // spdlog::error("Activator entity not found for form id {:X}", acEvent.ActivatorId);
        return;
    }

    std::optional<uint32_t> serverIdRes = Utils::GetServerId(*pEntity);
    if (!serverIdRes.has_value())
        return;

    request.ActivatorId = serverIdRes.value();
    request.PreActivationOpenState = acEvent.Object.OpenState;

    m_transport.Send(request);
}

void ObjectService::OnActivateNotify(const NotifyActivate& acMessage) noexcept
{
    if (Gardner::IsWaySign(acMessage.PreActivationOpenState))
        return; // PassageService
    Actor* pActor = Utils::GetByServerId<Actor>(acMessage.ActivatorId);
    if (!pActor || !pActor->GetExtension()->IsRemote())
    {
        spdlog::error("{}: could not find actor server id {:X}", __FUNCTION__, acMessage.ActivatorId);
        return;
    }

    // Nothing here moves during a pause, so only the last word about each thing counts. Opened and shut again means shut.
    const uint32_t moves = Gardner::MovedBy(World::Get().GetModSystem().GetGameId(acMessage.Id));
    if (!StandsStill() && !m_waiting.contains(moves))
    {
        // Whoever has just come still sees a shut gate and pulls as well, while this player's pull is opening it here.
        auto& passages = m_world.ctx().at<PassageService>();
        if (passages.Opens(moves))
            spdlog::info("A partner pulled for {:X} as well, which is about to open here", moves);
        else if (Repeat(acMessage))
            passages.OnItsWay(moves); // The next friend may still see a shut gate as well.
        return;
    }
    const auto* pPlayer = PlayerCharacter::Get();
    m_waiting[moves] = {acMessage, pPlayer && pPlayer->parentCell ? pPlayer->parentCell->formID : 0, m_world.GetPartyService().GetMembershipId(),
                        Gardner::g_boundary.Capture()};
}

// The game goes on. Everything is looked at anew, and what does not fit any more is dropped. Nothing waits longer than the pause.
void ObjectService::RepeatWaiting(const UpdateEvent&) noexcept
{
    if (m_waiting.empty() || StandsStill())
        return;
    const auto* pPlayer = PlayerCharacter::Get();
    const uint32_t cell = pPlayer && pPlayer->parentCell ? pPlayer->parentCell->formID : 0;
    const auto membership = m_world.GetPartyService().GetMembershipId();
    auto& passages = m_world.ctx().at<PassageService>();
    for (const auto& [moves, used] : std::exchange(m_waiting, {}))
    {
        const bool same = cell && cell == used.Cell && membership == used.Membership && Gardner::g_boundary.Current(used.Session);
        if (same && !passages.Moves(moves) && Repeat(used.Message))
            passages.OnItsWay(moves);
    }
}

// Whether this game has used it as well
bool ObjectService::Repeat(const NotifyActivate& acMessage) noexcept
{
    const uint32_t cObjectId = World::Get().GetModSystem().GetGameId(acMessage.Id);
    TESObjectREFR* pObject = Cast<TESObjectREFR>(TESForm::GetById(cObjectId));
    if (!pObject || !pObject->baseForm)
    {
        spdlog::error("Failed to retrieve object to activate.");
        return false;
    }

    if (pObject->IsDisabled() || pObject->IsDeleted() || pObject->IsStillLoading() || !pObject->GetNiNode())
        return false;
    // The same object can have a role in a quest here and none in the sender's game.
    const auto object = Look(pObject);
    const bool moves = Gardner::MovesTogether(object);
    if (!object.Door)
        spdlog::info("A partner pulled {:X}, it stood at {} there and at {} here, held {}, moves {}", cObjectId, acMessage.PreActivationOpenState,
                     object.OpenState, object.Held, moves);
    if (!moves)
        return false;

    if (object.OpenState != acMessage.PreActivationOpenState)
    {
        // The doors are unsynced at this point. If we'll Activate the one on our side
        // it'll just continue to be unsynced (open remotely, closed locally and vice versa)
        return false;
    }

    // A lever only moves through its own scripts, and nothing they do depends on who pulls it. So it also works after a pause in
    // which the partner has gone on. A door stays as it is then, anybody can open it by hand.
    TESObjectREFR* pUser = Utils::GetByServerId<Actor>(acMessage.ActivatorId);
    if (!pUser && !object.Door)
        pUser = pObject;
    if (!pUser)
        return false;

    // These are the parameters of the papyrus Activate fn. The last one keeps a door from telling any script who opened it.
    pObject->Activate(pUser, 0, nullptr, 1, object.Door);
    return true;
}

namespace
{
// Both games ask this about their own copy of the lock.
bool OpensForParty(TESObjectREFR* apObject) noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(TESForm*, ObjectReference, GetKey);

    const Lock* pLock = apObject->GetLock();
    return pLock && Gardner::OpensTogether(ObjectService::Look(apObject), ShouldSyncObject(apObject, GetPlayerStashContainers(), false),
                                           pLock->lockLevel, s_pGetKey(apObject) != nullptr);
}
}

void ObjectService::OnLockChange(const LockChangeEvent& acEvent) noexcept
{
    if (!m_transport.IsConnected())
        return;

    auto* const pObject = Cast<TESObjectREFR>(TESForm::GetById(acEvent.FormId));
    if (!pObject || !pObject->baseForm || !OpensForParty(pObject))
        return;

    LockChangeRequest request;

    if (!m_world.GetModSystem().GetServerModId(acEvent.FormId, request.Id))
    {
        spdlog::error("Server form id for lock object not found, form id: {:X}", acEvent.FormId);
        return;
    }

    TESObjectCELL* pCell = pObject->GetParentCellEx();
    if (!pCell)
    {
        spdlog::error("Unlocked object has no parent cell: {:X}", pObject->formID);
        return;
    }

    if (!m_world.GetModSystem().GetServerModId(pCell->formID, request.CellId))
    {
        spdlog::error("Server cell id for cell not found, cell form id: {:X}", pCell->formID);
        return;
    }

    m_transport.Send(request);
}

void ObjectService::OnLockChangeNotify(const NotifyLockChange& acMessage) noexcept
{
    const auto cObjectId = World::Get().GetModSystem().GetGameId(acMessage.Id);
    if (cObjectId == 0)
    {
        spdlog::error("Failed to retrieve object id to unlock.");
        return;
    }

    auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(cObjectId));
    if (!pObject || !pObject->baseForm)
    {
        spdlog::error("Failed to retrieve object to unlock.");
        return;
    }

    auto* pLock = pObject->GetLock();
    if (!pLock || !pLock->IsLocked() || pObject->IsDisabled() || pObject->IsDeleted() || pObject->IsStillLoading() || !OpensForParty(pObject))
        return;

    pLock->SetLock(false);
    pObject->LockChange();
}


BSTEventResult ObjectService::OnEvent(const TESActivateEvent* acEvent, const EventDispatcher<TESActivateEvent>* aDispatcher)
{
#if ENVIRONMENT_DEBUG
    auto view = m_world.view<ObjectComponent>();

    const auto itor = std::find_if(std::begin(view), std::end(view), [id = acEvent->object->formID, view](entt::entity entity) { return view.get<ObjectComponent>(entity).Id == id; });

    if (itor == std::end(view))
    {
        AddObjectComponent(acEvent->object);
    }
#endif

    return BSTEventResult::kOk;
}

namespace
{
PlayerCharacter* InHall() noexcept
{
    auto* player = PlayerCharacter::Get();
    if (!player || player->IsStillLoading() || !player->parentCell || player->parentCell->formID != Gardner::Hall ||
        !player->parentCell->IsAttached() || player->IsDead() || !DiscoveryService::UsesDefaultModlist())
        return nullptr;
    auto* ui = UI::Get();
    if (!ui || ui->GetMenuOpen(BSFixedString("Loading Menu")) || ui->GetMenuOpen(BSFixedString("Main Menu")))
        return nullptr;
    return player;
}

TESObjectREFR* VisibleDish(PlayerCharacter* apPlayer, uint32_t aReference, uint32_t aBase) noexcept
{
    auto* object = Cast<TESObjectREFR>(TESForm::GetById(aReference));
    if (!object || !object->baseForm || object->baseForm->formID != aBase || object->formID != aReference ||
        object->IsDisabled() || object->IsDeleted() || object->IsStillLoading() || object->parentCell != apPlayer->parentCell ||
        !object->GetNiNode() || object->extraData.Contains(ExtraDataType::AliasInstanceArray) ||
        object->extraData.HasQuestObjectAlias() || (object->GetChangeFlags() & TESObjectREFR::CHANGE_REFR_EXTRA_OWNERSHIP) ||
        !Gardner::CloseDish(apPlayer->position, object->position, 1600.f) ||
        Gardner::CloseDish(apPlayer->position, object->position, 220.f))
        return nullptr;
    return object;
}
}

void ObjectService::WatchTableware(const UpdateEvent&) noexcept
{
    RetryDiscovery();
    RetryTreasure();
    const auto now = std::chrono::steady_clock::now();
    if (now < m_watchAt || !m_transport.IsOnline())
        return;
    m_watchAt = now + std::chrono::milliseconds(400);
    const auto& party = m_world.GetPartyService();
    const auto membership = party.GetMembershipId();
    auto* player = membership && party.IsInParty() ? InHall() : nullptr;
    if (!player || m_membership != membership || !Gardner::g_boundary.Current(m_tableSession))
    {
        m_dishes.clear();
        m_membership = membership;
        m_tableSession = Gardner::g_boundary.Capture();
        if (!player)
            return;
    }
    size_t budget = 6;
    for (const auto& dish : Gardner::Dishes)
    {
        auto* ref = VisibleDish(player, dish.Reference, dish.Base);
        if (!ref)
        {
            if (auto it = m_dishes.find(dish.Reference); it != m_dishes.end())
                it->second.Rest = 0;
            continue;
        }
        auto& state = m_dishes[dish.Reference];
        auto point = glm::vec3(ref->position);
        if (!Gardner::CloseDish(state.Last, point, 2.f))
            state.Rest = 0;
        state.Last = point;
        state.Rest = std::min(state.Rest + 1u, 5u);
        if (state.Rest < 4 || (state.Shared && !Gardner::DishMoved(state.Published, point)))
            continue;
        RequestTableware request;
        auto& report = request.PositionData;
        report.Reference = GameId(0, dish.Reference);
        report.Base = GameId(0, dish.Base);
        report.Membership = membership;
        report.Moved = state.Shared;
        report.Before = state.Shared ? state.Published : point;
        report.After = point;
        if (m_transport.Send(request))
        {
            state.Published = point;
            state.Shared = true;
            if (!--budget)
                break;
        }
    }
}

void ObjectService::OnTableware(const NotifyTableware& acMessage) noexcept
{
    const auto& report = acMessage.PositionData;
    if (!m_transport.IsOnline() || !report.Moved || !Gardner::KnownDish(report) ||
        !Gardner::DishMoved(report.Before, report.After) || !Gardner::g_boundary.Current(m_tableSession) ||
        report.Membership != m_world.GetPartyService().GetMembershipId() || report.Membership != m_membership)
        return;
    auto* player = InHall();
    auto it = m_dishes.find(report.Reference.BaseId);
    if (!player || it == m_dishes.end() || !it->second.Shared || it->second.Rest < 4)
        return;
    auto* ref = VisibleDish(player, report.Reference.BaseId, report.Base.BaseId);
    auto& state = it->second;
    if (!ref || !Gardner::CloseDish(ref->position, report.Before, 14.f) ||
        !Gardner::CloseDish(ref->position, state.Last, 2.f) || Gardner::CloseDish(report.After, player->position, 180.f))
        return;
    const auto* function = m_world.ctx().at<PapyrusService>().Get("ObjectReference", "SetPosition");
    if (!function)
        return;
    const auto& dest = report.After;
    state.Rest = 0;
    state.Last = state.Published = glm::vec3(dest);
    PapyrusFunction<void, TESObjectREFR, float, float, float>{function}(ref, dest.x, dest.y, dest.z);
    spdlog::info("Settled hall tableware {:X}", report.Reference.BaseId);
}
