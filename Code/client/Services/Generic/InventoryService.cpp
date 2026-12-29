#include <Services/InventoryService.h>
#include <Gardner/InventoryPolicy.h>
#include <Gardner/MovingItems.h>
#include <Gardner/BodyTakes.h>
#include <Events/DisconnectedEvent.h>
#include <Messages/RequestInventorySnapshot.h>
#include <Forms/SpellItem.h>
#include <Forms/TESShout.h>

#include <Messages/RequestObjectInventoryChanges.h>
#include <Messages/NotifyObjectInventoryChanges.h>
#include <Messages/RequestInventoryChanges.h>
#include <Messages/NotifyInventoryChanges.h>
#include <Messages/RequestEquipmentChanges.h>
#include <Messages/NotifyEquipmentChanges.h>
#include <Messages/NotifyInventorySnapshot.h>
#include <Messages/NotifyDeathStateChange.h>
#include <Messages/DrawWeaponRequest.h>
#include <Messages/NotifyDrawWeapon.h>

#include <Events/UpdateEvent.h>
#include <Events/InventoryChangeEvent.h>
#include <Events/EquipmentChangeEvent.h>

#include <World.h>
#include <Systems/OwnershipSystem.h>
#include <Games/Skyrim/Interface/UI.h>
#include <PlayerCharacter.h>
#include <Forms/TESObjectCELL.h>
#include <Actor.h>
#include <AI/AIProcess.h>
#include <Structs/ObjectData.h>
#include <Forms/TESWorldSpace.h>
#include <Games/TES.h>
#include <Games/Overrides.h>
#include <EquipManager.h>
#include <Games/ActorExtension.h>
#include <Forms/TESNPC.h>
#include <ExtraData/ExtraCount.h>
#include <ExtraData/ExtraOutfitItem.h>
#include <Gardner/GeneratedLoot.h>
#include <Gardner/OutfitSlots.h>
#include <Gardner/OwnersThings.h>
#include <Gardner/QuestGear.h>
#include <Services/DiscoveryService.h>
#include <Services/CharacterService.h>
#include <Services/PapyrusService.h>
#include <Services/PartyDropService.h>
#include <Forms/BGSOutfit.h>
#include <DefaultObjectManager.h>

using namespace std::chrono_literals;

namespace
{
// Retain only this binding's snapshot. A network-created nonplayer can
// settle later than its first model. Never create clothing during repair.
struct PendingOutfit
{
    uint32_t Form, Server, Epoch, Cell;
    bool Bind;
    Inventory Target;
    std::chrono::steady_clock::time_point Due, Until;
    uint32_t Replica{};
    uint8_t Attempts{};
    bool NewBody{};
    bool Lay{}; // They were dead here when the first list came.
    Inventory Taken{}; // see PendingRoll
};

struct AvatarGear
{
    uint32_t Form{};
    uint32_t Server{};
    uint32_t Shout{};
    Gardner::GearWatch Watch{};
    std::vector<Gardner::GearStep> GivenUp{};
};

struct PendingRoll
{
    uint32_t FormId;
    uint32_t CellId;
    bool ActorInventory;
    Inventory Target;
    std::chrono::steady_clock::time_point Until;
    bool Lay{}; // They were dead here before the list came.
    Inventory Taken{}; // What others have taken out of the body while this player was away. The roll comes first, see CatchUpBody.
};

// The pieces of a partner's display by this game's own forms. One that only their game knows is left out and costs no other.
std::vector<Gardner::GearPiece> ReadDisplay(World& aWorld, const Inventory& acDisplay) noexcept
{
    using Gardner::GearPlace;

    std::vector<Gardner::GearPiece> pieces;
    const auto resolve = [&](const GameId& acId)
    {
        const uint32_t id = aWorld.GetModSystem().GetGameId(acId);
        auto* pForm = id ? TESForm::GetById(id) : nullptr;
        if (acId && !pForm)
            spdlog::info("This game does not know a partner's piece {:X}:{:X}", acId.ModId, acId.BaseId);
        return pForm;
    };
    for (const auto& entry : acDisplay.Entries)
    {
        const auto* pForm = resolve(entry.BaseId);
        if (!pForm)
            continue;
        if (pForm->formType == FormType::Armor)
            pieces.push_back({pForm->formID, GearPlace::Body});
        else if (pForm->formType == FormType::Ammo)
            pieces.push_back({pForm->formID, GearPlace::Quiver});
        else if (pForm->formType != FormType::Weapon)
            continue;
        else if (entry.ExtraWorn && entry.ExtraWornLeft && entry.Count == 1)
            pieces.push_back({pForm->formID, GearPlace::BothHands});
        else
        {
            if (entry.ExtraWorn)
                pieces.push_back({pForm->formID, GearPlace::RightHand});
            if (entry.ExtraWornLeft)
                pieces.push_back({pForm->formID, GearPlace::LeftHand});
        }
    }
    const auto& magic = acDisplay.CurrentMagicEquipment;
    if (const auto* pSpell = resolve(magic.RightHandSpell); Cast<SpellItem>(pSpell))
        pieces.push_back({pSpell->formID, GearPlace::RightHand});
    if (const auto* pSpell = resolve(magic.LeftHandSpell); Cast<SpellItem>(pSpell))
        pieces.push_back({pSpell->formID, GearPlace::LeftHand});
    return pieces;
}
}

void InventoryService::CancelPending(World& aWorld, entt::entity aEntity) noexcept
{
    aWorld.remove<PendingRoll, PendingOutfit, WaitingForTreasure>(aEntity);
    if (aWorld.all_of<ObjectComponent, FormIdComponent>(aEntity))
        aWorld.get<FormIdComponent>(aEntity).CheckedGeneratedLoot = true;
}

void InventoryService::ProcessOutfits() noexcept
{
    auto view = m_world.view<PendingOutfit>();
    if (view.empty() || !m_transport.IsOnline())
        return;
    auto* player = PlayerCharacter::Get();
    auto* ui = UI::Get();
    if (!player || !player->parentCell || !ui || ui->GetMenuOpen(BSFixedString("Loading Menu")) ||
        ui->GetMenuOpen(BSFixedString("Main Menu")))
        return;
    const bool open = ui->GetMenuOpen(BSFixedString("ContainerMenu"));
    const auto now = std::chrono::steady_clock::now();
    size_t budget = 8;
    for (const auto entity : view)
    {
        auto& pending = view.get<PendingOutfit>(entity);
        if (now < pending.Due)
            continue;
        const auto* form = m_world.try_get<FormIdComponent>(entity);
        const auto* remote = m_world.try_get<RemoteComponent>(entity);
        if (!form || !remote || form->Id != pending.Form || remote->Id != pending.Server ||
            remote->OwnershipEpoch != pending.Epoch || player->parentCell->formID != pending.Cell || now > pending.Until)
        {
            m_world.remove<PendingOutfit>(entity);
            continue;
        }
        if (pending.Replica && (!form->DisposableInventory || pending.Replica != form->Id ||
            !m_world.GetCharacterService().HasNpcReplica(pending.Form, pending.Server, pending.Epoch)))
        {
            m_world.remove<PendingOutfit>(entity);
            continue;
        }
        if (open)
            continue;
        // An enemy who sleeps gets its other body after it has got up. That one is dressed and armed even in the middle of a fight.
        if (m_world.GetCharacterService().ChangesBody(pending.Form))
        {
            pending.NewBody = true;
            pending.Due = now + 250ms;
            pending.Until = now + 12s;
            continue;
        }
        if (!budget)
            break;
        --budget;
        auto* actor = Cast<Actor>(TESForm::GetById(pending.Form));
        if (!actor || actor->IsDeleted() || actor->GetExtension()->IsPlayer() || !actor->GetExtension()->IsRemote())
        {
            m_world.remove<PendingOutfit>(entity);
            continue;
        }
        if (actor->IsStillLoading() || !actor->GetNiNode() || actor->IsDisabled() || !actor->parentCell ||
            actor->GetExtension()->Reconciliation != ActorExtension::ReconciliationStage::None ||
            m_world.all_of<WaitingFor3D>(entity) || (!pending.Bind && !pending.NewBody && actor->IsInCombat()))
        {
            pending.Due = now + 250ms;
            continue;
        }
        const bool bind = pending.Bind;
        const uint32_t replica = pending.Replica;
        if (replica && !bind && !actor->IsDead() && pending.Attempts < 2)
        {
            ++pending.Attempts;
            pending.Due = now + 1500ms;
            const auto target = pending.Target;
            RepairOutfit(actor, &target, replica);
            continue;
        }
        Inventory target = std::move(pending.Target);
        // It still says there whether they lay here before.
        if (bind)
            BindInventory(m_world, entity, actor, target, replica != 0, true);
        m_world.remove<PendingOutfit>(entity);
        if (!bind && !actor->IsDead())
        {
            RepairOutfit(actor, &target, replica);
            RepairWeapons(actor, target);
        }
    }
}

void InventoryService::QueueGeneratedLoot(World& aWorld, entt::entity aEntity, const Inventory& acTarget, bool aActor) noexcept
{
    const auto* pForm = aWorld.try_get<FormIdComponent>(aEntity);
    const auto* pPlayer = PlayerCharacter::Get();
    if (!pForm || !pPlayer || !pPlayer->parentCell || pForm->Id == 0x14 || pForm->SharedInventory ||
        !Gardner::ShareableInventory(acTarget, aActor) || acTarget.Entries.size() > 64 ||
        aWorld.view<PendingRoll>().size() >= 128)
        return;
    const auto* pBody = aActor ? Cast<Actor>(TESForm::GetById(pForm->Id)) : nullptr;
    aWorld.emplace_or_replace<PendingRoll>(aEntity, PendingRoll{
        pForm->Id, pPlayer->parentCell->formID, aActor, acTarget, std::chrono::steady_clock::now() + 20s, pBody && pBody->IsDead()});
}

bool InventoryService::AwaitsLoot() const noexcept
{
    const auto forms = m_world.view<FormIdComponent>();
    return !m_world.view<PendingRoll>().empty() ||
           std::any_of(forms.begin(), forms.end(), [&](const auto aEntity) { return forms.get<FormIdComponent>(aEntity).Half.Since.has_value(); });
}

void InventoryService::ProcessGeneratedLoot() noexcept
{
    auto view = m_world.view<PendingRoll>();
    if (!m_transport.IsConnected() || view.empty())
        return;
    auto* pPlayer = PlayerCharacter::Get();
    auto* pUI = UI::Get();
    if (!pUI || !pPlayer || !pPlayer->parentCell || pPlayer->IsStillLoading() ||
        pUI->GetMenuOpen(BSFixedString("Loading Menu")) || pUI->GetMenuOpen(BSFixedString("Main Menu")))
        return;
    const bool open = pUI->GetMenuOpen(BSFixedString("ContainerMenu"));
    const auto now = std::chrono::steady_clock::now();
    size_t remaining = 6;
    for (auto entity : view)
    {
        auto& roll = view.get<PendingRoll>(entity);
        auto* pForm = m_world.try_get<FormIdComponent>(entity);
        // Nothing is changed while somebody looks into a container. However long that takes, the roll is applied after it.
        if (open)
            roll.Until = std::max(roll.Until, now + 5s);
        if (pForm)
            pForm->Half.Look(now, open);
        if (!pForm || pForm->Id != roll.FormId || pForm->SharedInventory || now > roll.Until ||
            pPlayer->parentCell->formID != roll.CellId || m_world.all_of<PlayerComponent>(entity))
        {
            if (pForm && pForm->Half.Since)
                spdlog::warn("Loot on {:X} stays between two rolls", pForm->Id);
            m_world.remove<PendingRoll>(entity);
            continue;
        }

        // CheckLoot still compares the menu for 200 ms after it closes.
        // A roll applied inside that window could look like a second take.
        // A real transfer cancels PendingRoll in its event handler.
        const bool again = pForm->Half.Shut(now);
        if (open || (m_loot && m_loot->Entity == entity) || (again && now < pForm->Half.Next))
            continue;
        auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(roll.FormId));
        if (!pObject)
            continue;
        Inventory taken;
        auto* pActor = pObject ? Cast<Actor>(pObject) : nullptr;
        if (pObject && pObject->GetParentCellEx() == pPlayer->parentCell && roll.ActorInventory == (pActor != nullptr))
        {
            // What goes into a body that is thrown away is lost. The next one would lack it, or have it twice.
            if (pActor && m_world.GetCharacterService().ChangesBody(roll.FormId))
            {
                roll.Until = now + 20s;
                continue;
            }
            if (pObject->IsStillLoading() || (pActor && (pActor->GetExtension()->Reconciliation != ActorExtension::ReconciliationStage::None ||
                m_world.all_of<WaitingFor3D>(entity) || !pActor->GetNiNode())))
                continue;
            const auto raw = pObject->GetInventory();
            const auto current = pActor ? Gardner::CommonStacks(raw) : Gardner::TreasureStacks(raw);
            const auto result = (pActor || !current.Partial) && Gardner::MatchingContents(current, roll.Target, roll.ActorInventory) ?
                                    Gardner::Swap::Done : pObject->AlignGeneratedLoot(roll.Target, pForm->Half.Shut(now, Gardner::HalfSwap::By::Roll));
            pForm->SharedInventory = result == Gardner::Swap::Done;
            pForm->Half.Note(result, now, Gardner::HalfSwap::By::Roll);
            if (pActor && !pForm->SharedInventory)
                pForm->Half.Note(pObject->AlignSpoils(roll.Target, roll.Lay && !again, pForm->Spoils), now, Gardner::HalfSwap::By::Spoils);
            // It got stuck between the two rolls. Nobody opens it until the rest has gone through as well.
            if (pForm->Half.Shut(now))
            {
                roll.Until = std::max(roll.Until, now + Gardner::HalfSwap::kShut);
                continue;
            }
            if (!pActor)
                spdlog::info("Treasure alignment {:X} linked {}", pForm->Id, pForm->SharedInventory);
            else if (!pForm->SharedInventory)
            {
                // That leaves alone what they wear and fight with. Whatever is by now as in the shared one lacks nothing more.
                taken = std::move(roll.Taken);
                const auto held = pObject->GetInventory();
                std::erase_if(taken.Entries, [&](const auto& acItem)
                {
                    auto id = acItem.BaseId;
                    return held.GetEntryCountById(id) == roll.Target.GetEntryCountById(id);
                });
                // While it was stuck, others may have taken more of the same. The shared one has followed that.
                if (pForm->Half.Since)
                    for (auto& item : taken.Entries)
                    {
                        auto id = item.BaseId;
                        const int32_t here = held.GetEntryCountById(id);
                        item.Count = std::max(item.Count, here - roll.Target.GetEntryCountById(id));
                    }
            }
        }
        // Nobody knows yet how often the game refuses the way back for so long. The log of a playtest can tell.
        if (pForm->Half.Since)
            spdlog::warn("Loot on {:X} stays between two rolls", pForm->Id);
        m_world.remove<PendingRoll>(entity);
        if (!taken.Entries.empty())
            CatchUpBody(m_world, entity, pActor, taken);
        if (!--remaining)
            break;
    }
}

// The body of a copy gets exactly what its owner's one holds. Until then nobody can search it, or both players would find another
// roll in the same body. It can take a moment, because the death can come before the model or the list.
void InventoryService::ProcessBodies() noexcept
{
    auto view = m_world.view<Gardner::OwnersThings>();
    if (view.empty() || !m_transport.IsOnline())
        return;
    auto* pUI = UI::Get();
    if (!pUI || pUI->GetMenuOpen(BSFixedString("Loading Menu")) || pUI->GetMenuOpen(BSFixedString("Main Menu")))
        return;
    const bool open = pUI->GetMenuOpen(BSFixedString("ContainerMenu"));
    const auto now = std::chrono::steady_clock::now();
    for (const auto entity : view)
    {
        auto& things = view.get<Gardner::OwnersThings>(entity);
        auto* pForm = m_world.try_get<FormIdComponent>(entity);
        const auto* pRemote = m_world.try_get<RemoteComponent>(entity);
        if (!pForm || !pRemote || !m_world.GetCharacterService().HasNpcReplica(pForm->Id, pRemote->Id, pRemote->OwnershipEpoch))
        {
            m_world.remove<Gardner::OwnersThings>(entity);
            continue;
        }
        auto* pActor = Cast<Actor>(TESForm::GetById(pForm->Id));
        if (!pActor || pActor->IsDeleted() || !pActor->IsDead() || things.Settled || now < things.Due)
            continue;
        things.Due = now + 250ms;
        if (open || Gardner::g_movingItems.Busy(pForm->Id))
            things.Why = "a container was open";
        else if (m_takes.Awaits(pRemote->Id))
            things.Why = "the server has yet to answer";
        else if (m_world.all_of<WaitingFor3D>(entity) || pActor->IsStillLoading() || pActor->IsDisabled() || !pActor->GetNiNode() ||
                 pActor->GetExtension()->Reconciliation != ActorExtension::ReconciliationStage::None)
            things.Why = "its model was not ready";
        else if (things.Content.LocalOnly)
            things.Why = "the server has no list of its things";
        else if (things.Tries >= Gardner::OwnersThings::MostTries)
            continue;
        else if (++things.Tries; FillBody(m_world, entity, pActor))
            spdlog::info("Body {:X} server {:X} holds the {} stacks of its owner's one, {} pieces, after {} tries", pForm->Id, pRemote->Id,
                         things.Content.Entries.size(), Gardner::Pieces(things.Content), things.Tries);
        else
        {
            things.Why = "the game kept something else in it";
            if (things.Tries == Gardner::OwnersThings::MostTries)
                spdlog::warn("Body {:X} could not get the things of its owner's one", pForm->Id);
        }
    }
}

bool InventoryService::FillBody(World& aWorld, const entt::entity aEntity, Actor* apBody) noexcept
{
    auto& things = aWorld.get<Gardner::OwnersThings>(aEntity);
    if (!things.Own && !apBody->SetInventory(things.Content))
        return false;
    things.Settled = true;
    aWorld.get<FormIdComponent>(aEntity).SharedInventory = true;
    apBody->GetExtension()->SetStocked(true);
    return true;
}

// This game goes on with the body of a copy, and from then on nobody fills it any more. False if it can't get what the server
// knows of. With its own roll in it there would be two for one enemy.
bool InventoryService::TakeOverBody(World& aWorld, const entt::entity aEntity, Actor* apBody) noexcept
{
    auto* pThings = aWorld.try_get<Gardner::OwnersThings>(aEntity);
    if (!pThings || !apBody->IsDead() || !pThings->Soon())
        return true;
    // What somebody could search holds the right things already, and some of them may be on their way into a bag.
    pThings->Own |= pThings->Open;
    return FillBody(aWorld, aEntity, apBody);
}

// This player comes back to a body, and the server says what the others have taken out of it meanwhile. Somebody whom only their own
// save has made keeps everything.
void InventoryService::CatchUpBody(World& aWorld, const entt::entity aEntity, Actor* apBody, const Inventory& acTaken) noexcept
{
    if (!apBody->IsDead() || apBody->IsTemporary())
        return;
    // One that nobody has touched here gets everything that the shared one holds, see ProcessGeneratedLoot. This would be the first touch,
    // so it waits until that is done.
    if (!(apBody->GetChangeFlags() & TESObjectREFR::CHANGE_REFR_INVENTORY))
    {
        auto* pRoll = aWorld.try_get<PendingRoll>(aEntity);
        auto* pOutfit = aWorld.try_get<PendingOutfit>(aEntity);
        if (pRoll || pOutfit)
        {
            (pRoll ? pRoll->Taken : pOutfit->Taken) = acTaken;
            return;
        }
    }
    size_t gone = 0, taken = 0;
    for (auto item : acTaken.Entries)
    {
        taken += item.Count > 0;
        const auto held = Gardner::CommonStacks(apBody->GetInventory());
        const uint32_t base = aWorld.GetModSystem().GetGameId(item.BaseId);
        const bool own = Gardner::g_ownDeposits.Has(apBody->formID, base);
        // This game may have started anew since this player has put it in.
        if (!item.Count && !own)
        {
            Gardner::g_ownDeposits.Move(apBody->formID, base, held.GetEntryCountById(item.BaseId));
            continue;
        }
        item.Count = -item.Count;
        if (!own && TESObjectREFR::CanSyncItem(item, true))
            gone += apBody->AddOrRemoveItem(Gardner::CorpseRemoval(held, item, true));
    }
    if (taken)
        spdlog::info("Body {:X} lost {} of {} stacks that others have taken meanwhile", apBody->formID, gone, taken);
}

// Whether somebody can search the body of a copy
bool InventoryService::MaySearch(Actor* apBody, const bool aPlayer) noexcept
{
    auto& world = World::Get();
    const auto view = world.view<FormIdComponent, Gardner::OwnersThings>();
    const auto it = std::find_if(view.begin(), view.end(), [&](const entt::entity aEntity) { return view.get<FormIdComponent>(aEntity).Id == apBody->formID; });
    const auto* pThings = it == view.end() ? nullptr : &view.get<Gardner::OwnersThings>(*it);
    // The server gives nothing out of the partner's companion to somebody who has one of their own.
    const bool beside = apBody->GetExtension()->IsBeside();
    if (pThings && pThings->Settled && !beside)
        return true;
    const bool soon = pThings && pThings->Soon() && !beside;
    // If the body never gets the list, whoever has held the same as the owner's one while they lived can still be searched. And
    // somebody from the road has nobody of this save behind them. If there is no list, each player finds their own things.
    if (!soon && !beside && (apBody->GetExtension()->IsStocked() || !apBody->GetExtension()->IsStandIn()))
        return true;
    if (!aPlayer)
        return false;
    static std::pair<uint32_t, std::chrono::steady_clock::time_point> s_told{};
    const auto now = std::chrono::steady_clock::now();
    if (s_told.first != apBody->formID || now - s_told.second > 5s)
    {
        s_told = {apBody->formID, now};
        spdlog::info("Body {:X} stays closed because {}, {} stacks, {} tries", apBody->formID, pThings ? pThings->Why : "nothing is known of its things",
                     pThings ? pThings->Content.Entries.size() : 0, pThings ? pThings->Tries : 0);
    }
    Utils::ShowHudMessage(soon ? "This body is not ready yet. Try again in a moment." : "Only your partner can search this body.");
    return false;
}

// Whoever opened a body or a chest that got stuck between two rolls could take something of both.
bool InventoryService::MayOpen(TESObjectREFR* apObject) noexcept
{
    auto* pActor = Cast<Actor>(apObject);
    if (pActor && !pActor->IsDead())
        return true;
    const auto view = World::Get().view<FormIdComponent>();
    const auto it = std::find_if(view.begin(), view.end(), [&](const entt::entity aEntity) { return view.get<FormIdComponent>(aEntity).Id == apObject->formID; });
    if (it == view.end() || !view.get<FormIdComponent>(*it).Half.Shut(std::chrono::steady_clock::now()))
        return true;
    Utils::ShowHudMessage(pActor ? "This body is not ready yet. Try again in a moment." : "This chest is not ready yet. Try again in a moment.");
    return false;
}

InventoryService::InventoryService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_dispatcher(aDispatcher)
    , m_transport(aTransport)
{
    m_disconnectConnection = m_dispatcher.sink<DisconnectedEvent>().connect<&InventoryService::OnDisconnected>(this);
    m_updateConnection = m_dispatcher.sink<UpdateEvent>().connect<&InventoryService::OnUpdate>(this);
    m_inventoryConnection = m_dispatcher.sink<InventoryChangeEvent>().connect<&InventoryService::OnInventoryChangeEvent>(this);
    m_equipmentConnection = m_dispatcher.sink<EquipmentChangeEvent>().connect<&InventoryService::OnEquipmentChangeEvent>(this);
    m_inventoryChangeConnection = m_dispatcher.sink<NotifyInventoryChanges>().connect<&InventoryService::OnNotifyInventoryChanges>(this);
    m_equipmentChangeConnection = m_dispatcher.sink<NotifyEquipmentChanges>().connect<&InventoryService::OnNotifyEquipmentChanges>(this);
    m_inventorySnapshotConnection = m_dispatcher.sink<NotifyInventorySnapshot>().connect<&InventoryService::OnNotifyInventorySnapshot>(this);
    m_deathConnection = m_dispatcher.sink<NotifyDeathStateChange>().connect<&InventoryService::OnNotifyDeath>(this);
}

namespace
{
// The very thing that was dropped, if this player can have it right now. If not, the state says what is known about it.
TESObjectREFR* ResolveDrop(Gardner::RecentDrop& arDrop, const PlayerCharacter* apPlayer, Gardner::RecentDrop::State& arState) noexcept
{
    using enum Gardner::RecentDrop::State;
    arState = Missing;
    if (!arDrop.Handle || !arDrop.Base || !apPlayer || !apPlayer->parentCell)
        return nullptr;
    auto* pRef = TESObjectREFR::GetByHandle(arDrop.Handle);
    // If its place was put away and loaded again, the game has made a new object of it, with the number of the old one.
    if (!pRef && arDrop.Reference)
        pRef = Cast<TESObjectREFR>(TESForm::GetById(arDrop.Reference));
    if (!pRef)
    {
        if (arDrop.Cell != apPlayer->GetPlace())
            arState = Elsewhere;
        return nullptr;
    }
    if (!pRef->IsTemporary() || pRef->IsDeleted() || !pRef->baseForm || pRef->baseForm->formID != arDrop.Base ||
        (arDrop.Reference && pRef->formID != arDrop.Reference) || pRef->baseForm->formType == FormType::Container || Cast<Actor>(pRef) ||
        pRef->extraData.HasQuestObjectAlias() || pRef->extraData.Contains(ExtraDataType::AliasInstanceArray))
        return nullptr;
    if (arDrop.Cell != apPlayer->GetPlace())
    {
        arState = Elsewhere;
        return nullptr;
    }
    if (pRef->IsStillLoading() || pRef->IsDisabled())
    {
        arState = Loading;
        return nullptr;
    }
    if (pRef->GetPlace() != arDrop.Cell)
        return nullptr;
    arState = Here;
    arDrop.Handle = pRef->GetHandle().handle.iBits;
    return pRef;
}
}

void InventoryService::RememberDrop(uint32_t aHandle, uint32_t aBase) noexcept
{
    // Whoever misses several things gets them back one after the other.
    if (m_drop.Handle)
    {
        while (m_earlier.size() >= 8)
            m_earlier.erase(m_earlier.begin());
        m_earlier.push_back(m_drop);
    }
    m_drop = {};
    if (!m_transport.IsOnline())
        return;
    const auto* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || !aHandle || !aBase)
    {
        spdlog::warn("The game gave no handle for a dropped item of base {:X}", aBase);
        Utils::ShowHudMessage("No movable drop found. Check your bag and the ground.");
        return;
    }
    // A newly created handle may have a frame or two before it resolves.
    m_drop = {Gardner::g_boundary.Capture(), Gardner::RecentDrop::Clock::now(), aHandle, 0, aBase, pPlayer->GetPlace()};
    ResolvePendingDrop();
}

void InventoryService::ResolvePendingDrop() noexcept
{
    using enum Gardner::RecentDrop::State;
    const auto* player = PlayerCharacter::Get();
    const auto* pUI = UI::Get();
    const bool paused = pUI && pUI->numPausesGame;
    const auto session = Gardner::g_boundary.Capture();
    const auto now = Gardner::RecentDrop::Clock::now();
    auto state = Missing;
    if (m_returning.Session != session)
        m_returning = {};
    // The game takes nothing up as long as a menu keeps it still.
    if (paused)
        m_returnedAt = now;
    if (m_returning.Handle && now - m_returnedAt >= 500ms)
    {
        auto thing = std::exchange(m_returning, {});
        auto* pForm = TESForm::GetById(thing.Base);
        const int64_t arrived = (player && pForm ? player->GetItemCountInInventory(pForm) : 0) - m_carried;
        auto* pLeft = ResolveDrop(thing, player, state);
        spdlog::info("Drop {:X} of base {:X} taken back, {} of {} arrived, carried before {}, state on the ground {}", thing.Reference, thing.Base, arrived,
                     m_pieces, m_carried, static_cast<int>(state));
        if (arrived <= 0)
        {
            // It is not in the bag, so another try can follow, also if something else has been dropped meanwhile.
            if (!m_drop.Handle)
                m_drop = thing;
            else
            {
                m_earlier.push_back(thing);
                std::ranges::stable_sort(m_earlier, {}, &Gardner::RecentDrop::Created);
            }
        }
        else if (pLeft)
            // Another one of the same kind has come in just now, or the game has made one. Nobody knows, so there is no second try.
            spdlog::warn("Drop {:X} of base {:X} is on the ground although the bag has more of them", thing.Reference, thing.Base);
        if (pLeft)
        {
            // The game has not taken it up, so it only comes to the player. It is still the same one.
            const float turn = std::isfinite(player->rotation.z) ? player->rotation.z : 0.f;
            NiPoint3 position = player->position;
            position.x += 60.f * std::sin(turn);
            position.y += 60.f * std::cos(turn);
            position.z += 40.f;
            pLeft->MoveTo(player->parentCell, position);
        }
        const char* pName = pForm ? pForm->GetName() : nullptr;
        std::string text = pName && *pName ? pName : "Your drop";
        if (arrived <= 0)
            text = state == Here ? "Look on the ground in front of you. Only the original drop can move." :
                state == Loading ? "The dropped item is still loading. Try again in a moment." :
                state == Elsewhere ? "You dropped it in another place. Go back there and try again." :
                "Your drop has left the ground. Check your bag.";
        else if (pLeft)
            text = "Look in your bag and on the ground in front of you.";
        else if (arrived < m_pieces)
            text += ": " + std::to_string(arrived) + " of " + std::to_string(m_pieces) + " are back in your bag. Look around for the rest.";
        else
            text += (m_pieces > 1 ? " (" + std::to_string(m_pieces) + ")" : std::string{}) + " is back in your bag." +
                (m_drop.Handle ? " It was not your last drop." : "");
        m_world.GetOverlayService().SendSystemMessage(text);
    }

    const auto cell = player && player->parentCell ? player->GetPlace() : 0;
    const auto track = [&](Gardner::RecentDrop& arDrop)
    {
        if (!arDrop.Handle || arDrop.Reference)
            return;
        // Nothing reaches the ground as long as a menu keeps the game still. Whoever goes on looking through the bag has time.
        if (paused && arDrop.Session == session)
            arDrop.Created = now;
        auto* pObject = m_transport.IsOnline() && arDrop.Awaiting(session, now, cell) ? ResolveDrop(arDrop, player, state) : nullptr;
        if (!pObject)
            return;
        arDrop.Reference = pObject->formID;
        const auto away = pObject->position - player->position;
        spdlog::info("Tracked local drop {:X} of base {:X}, model {}, away {:.0f} {:.0f} {:.0f}", arDrop.Reference, arDrop.Base, pObject->GetNiNode() != nullptr,
                     away.x, away.y, away.z);
    };
    // Several things can leave the bag before the first of them has landed.
    for (auto& earlier : m_earlier)
        track(earlier);
    if (!m_drop.Handle || m_drop.Reference)
        return;
    track(m_drop);
    if (m_drop.Reference)
        Utils::ShowHudMessage("Lost it? Use /recoverdrop within two minutes.");
    else if (!m_transport.IsOnline() || !m_drop.Awaiting(session, now, cell))
    {
        spdlog::warn("Dropped item of base {:X} was not found on the ground", m_drop.Base);
        m_drop = {};
        if (m_transport.IsOnline() && cell)
            Utils::ShowHudMessage("No movable drop found. Check your bag and the ground.");
    }
}

void InventoryService::RecoverDrop() noexcept
{
    using enum Gardner::RecentDrop::State;
    auto& overlay = m_world.GetOverlayService();
    auto& gifts = m_world.ctx().at<PartyDropService>();
    auto* pPlayer = PlayerCharacter::Get();
    auto* pUI = UI::Get();
    if (!m_transport.IsOnline() && gifts.Waits())
    {
        // Only the server knows whether the friend has it. Without that answer the same thing could end up with both.
        overlay.SendSystemMessage("Your item waits until the server says how the handoff ended. Connect again first. Don't load a save or close the game before that.");
        return;
    }
    if (!m_transport.IsOnline() || !pPlayer || !pPlayer->parentCell || !pPlayer->parentCell->IsAttached() ||
        pPlayer->IsDead() || pPlayer->IsStillLoading() || !pUI || pUI->GetMenuOpen(BSFixedString("Loading Menu")) ||
        pUI->GetMenuOpen(BSFixedString("ContainerMenu")) || pUI->GetMenuOpen(BSFixedString("Main Menu")))
    {
        overlay.SendSystemMessage("Return to the game and close the container before moving a drop.");
        return;
    }

    ResolvePendingDrop();
    constexpr const char* kLoading = "The dropped item is still loading. Try again in a moment.";
    constexpr const char* kGiven = "Your last drop is on its way to a friend. If they don't get it, it comes back to the ground.";
    if (m_returning.Handle || (m_drop.Handle && !m_drop.Reference))
    {
        overlay.SendSystemMessage(kLoading);
        return;
    }
    const auto stamp = Gardner::g_boundary.Capture();
    const auto now = Gardner::RecentDrop::Clock::now();
    // The last one first. What has been picked up is not lost, but something dropped before it may be. Whatever can't come back
    // from here stays remembered, for whoever goes back can try again.
    std::vector<Gardner::RecentDrop*> drops;
    if (m_drop.Handle)
        drops.push_back(&m_drop);
    for (auto it = m_earlier.rbegin(); it != m_earlier.rend(); ++it)
        drops.push_back(&*it);
    Gardner::RecentDrop* pDrop = nullptr;
    TESObjectREFR* pObject = nullptr;
    const char* pWhy = nullptr;
    for (auto* pEach : drops)
    {
        const char* pNot = nullptr;
        auto state = Missing;
        if (stamp != pEach->Session)
            pNot = "The save was loaded or the connection was lost since your last drop.";
        else if (gifts.Holds(*pEach))
            pNot = kGiven;
        else if (now - pEach->Created > 120s)
            pNot = "Your last drop was more than two minutes ago. Look around where you dropped it.";
        else if (auto* pFound = ResolveDrop(*pEach, pPlayer, state))
        {
            pEach->Reference = pFound->formID;
            glm::vec3 diff = pFound->position - pPlayer->position;
            // What has sunk through the floor can lie far below it.
            diff.z = std::max(diff.z, 0.f);
            if (pEach->Matches(stamp, now, pFound->GetHandle().handle.iBits, pFound->formID, pFound->baseForm->formID, pPlayer->GetPlace(), glm::dot(diff, diff)))
            {
                pDrop = pEach;
                pObject = pFound;
                break;
            }
            pNot = "Your last drop lies too far away. Go closer and try again.";
        }
        else
            pNot = state == Loading ? kLoading : state == Elsewhere ? "You dropped it in another place. Go back there and try again." :
                "Your last drop is not here any more. Somebody has picked it up, or you have gone too far away from it.";
        if (!pWhy || state == Loading)
            pWhy = pNot;
        // Nothing else comes instead of the one that is just loading, or that a friend is just getting.
        if (state == Loading || (pNot == kGiven && pEach == &m_drop))
            break;
    }
    if (!pObject || !Gardner::g_boundary.Current(stamp))
    {
        overlay.SendSystemMessage(pWhy ? pWhy : gifts.Waits() ? kGiven : "You have not dropped anything lately.");
        return;
    }
    // The ground model of some robes and crossbows hangs on a part of its own and may move apart from the thing itself. Then it sinks
    // out of sight, or it lies there and can't be picked up, also after a move. So the very same thing goes back into the bag, with
    // everything that is on it. The game's own scripts take up a placed thing in the same way.
    m_pieces = 1;
    if (pObject->extraData.Contains(ExtraDataType::Count))
        if (const auto* pCount = Cast<ExtraCount>(pObject->extraData.GetByType(ExtraDataType::Count)))
            m_pieces = std::max<int32_t>(pCount->count, 1);
    const auto away = pObject->position - pPlayer->position;
    m_carried = pPlayer->GetItemCountInInventory(pObject->baseForm);
    m_returning = *pDrop;
    m_returnedAt = now;
    if (pDrop == &m_drop)
        m_drop = {};
    else
        m_earlier.erase(m_earlier.begin() + (pDrop - m_earlier.data()));
    spdlog::info("Taking back drop {:X} of base {:X}, pieces {}, model {}, away {:.0f} {:.0f} {:.0f}", m_returning.Reference, m_returning.Base, m_pieces,
                 pObject->GetNiNode() != nullptr, away.x, away.y, away.z);
    gifts.Keep(m_returning.Handle);
    using ObjectReference = TESObjectREFR;
    PAPYRUS_FUNCTION(void, ObjectReference, AddItem, TESForm*, int32_t, bool);
    s_pAddItem(pPlayer, pObject, m_pieces, false);
}

void InventoryService::OnUpdate(const UpdateEvent& acUpdateEvent) noexcept
{
    m_takes.Breathe();
    ResolvePendingDrop();
    CheckLoot();
    ProcessOutfits();
    ProcessGeneratedLoot();
    ProcessBodies();
    RunWeaponStateUpdates();
}

void InventoryService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_drop = m_returning = {};
    m_earlier.clear();
    m_loot.reset();
    m_takes.Clear();
    m_world.clear<PendingRoll>();
    m_world.clear<Gardner::OwnersThings>();
    m_world.clear<AvatarGear>();
    m_lastGear.reset();
    m_world.clear<PendingOutfit>();
    m_seen = m_sent = 0;
}

namespace
{
bool FriendIsHere() noexcept
{
    auto& world = World::Get();
    if (!world.GetPartyService().IsInParty())
        return false;
    const auto view = world.view<FormIdComponent, PlayerComponent>();
    return std::any_of(view.begin(), view.end(), [&](const entt::entity aEntity)
    {
        auto* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(aEntity).Id));
        return pActor && pActor->GetExtension()->IsRemotePlayer() && !pActor->GetExtension()->IsOutsider();
    });
}

// What an enemy fights with can differ between two games.
bool IsArms(const GameId& acId) noexcept
{
    const auto* pForm = TESForm::GetById(World::Get().GetModSystem().GetGameId(acId));
    return !pForm || pForm->formType == FormType::Weapon || pForm->formType == FormType::Armor || pForm->formType == FormType::Ammo;
}

std::optional<std::chrono::steady_clock::time_point> s_ownDeposit;

// Somebody puts something in where a friend beside them won't find it. That is worth one line, also for a whole bag. Without a
// friend here it could only be this player's own storage.
void TellOwnDeposit(const TESObjectREFR* apChest) noexcept
{
    auto* pUI = UI::Get();
    if (!apChest || !apChest->baseForm || apChest->baseForm->formType != FormType::Container || !FriendIsHere() ||
        (pUI && pUI->GetMenuOpen(BSFixedString("BarterMenu"))))
        return;
    const auto now = std::chrono::steady_clock::now();
    if (!s_ownDeposit || now - *s_ownDeposit > 60s)
        Utils::ShowHudMessage("Only you can see what you put in here. Drop it to give it to a friend.");
    s_ownDeposit = now;
}

// A friend who empties a whole bag is worth one line.
void TellFriendsDeposit() noexcept
{
    static std::optional<std::chrono::steady_clock::time_point> s_last;
    const auto now = std::chrono::steady_clock::now();
    if (!s_last || now - *s_last > 60s)
        Utils::ShowHudMessage("A friend has put something into a chest near you.");
    s_last = now;
}

// Two players who empty the same chest at once are worth one line.
void TellFasterFriend() noexcept
{
    static std::optional<std::chrono::steady_clock::time_point> s_last;
    const auto now = std::chrono::steady_clock::now();
    if (!s_last || now - *s_last > 5s)
        Utils::ShowHudMessage("A friend was a moment faster. What you both took is no longer in your bag.");
    s_last = now;
}
}

void InventoryService::OnInventoryChangeEvent(const InventoryChangeEvent& acEvent) noexcept
{
    const int64_t moving = Gardner::g_movingItems.Report(acEvent.Move, acEvent.FormId, acEvent.Item.BaseId);
    if (acEvent.FormId == 0x14)
        return;
    const uint32_t base = acEvent.Base ? acEvent.Base : m_world.GetModSystem().GetGameId(acEvent.Item.BaseId);
    // This player puts something into a body or takes it out again, and no partner's game hears of it.
    const auto keepOwn = [&]
    {
        auto* pBody = acEvent.IsPlayerTransfer ? Cast<Actor>(TESForm::GetById(acEvent.FormId)) : nullptr;
        if (pBody && !pBody->IsTemporary() && !pBody->GetExtension()->IsPlayer())
            Gardner::g_ownDeposits.Move(acEvent.FormId, base, acEvent.Item.Count);
    };
    if (!m_transport.IsConnected())
        return keepOwn();

    auto view = m_world.view<FormIdComponent>();

    const auto iter = std::find_if(std::begin(view), std::end(view), [view, formId = acEvent.FormId](auto entity) { return view.get<FormIdComponent>(entity).Id == formId; });

    const bool deposit = acEvent.IsPlayerTransfer && acEvent.Item.Count > 0;
    auto* pReference = Cast<TESObjectREFR>(TESForm::GetById(acEvent.FormId));
    if (iter == std::end(view))
    {
        // A chest at home, for example
        if (deposit && acEvent.ByHand)
            TellOwnDeposit(pReference);
        return keepOwn();
    }

    auto& binding = view.get<FormIdComponent>(*iter);
    // An arrow that sticks in a body or a weapon that falls from its hand is part of it, also of one that is stuck between two rolls.
    const auto partOf = [&](Inventory& arTarget)
    {
        auto item = acEvent.Item;
        const auto there = arTarget.GetEntryById(item.BaseId);
        if (!there && item.Count < 0)
            return true;
        item.ExtraWorn = there && there->ExtraWorn;
        item.ExtraWornLeft = there && there->ExtraWornLeft;
        return arTarget.AddOrRemoveEntry(item);
    };
    if (auto* pRoll = m_world.try_get<PendingRoll>(*iter);
        pRoll && !acEvent.IsPlayerTransfer && binding.Half.Shut(std::chrono::steady_clock::now()) && partOf(pRoll->Target))
        m_world.remove<PendingOutfit>(*iter);
    else
        CancelPending(m_world, *iter);
    if (auto* pThings = m_world.try_get<Gardner::OwnersThings>(*iter); pThings && acEvent.IsPlayerTransfer)
        pThings->Move(acEvent.Item);
    if (auto* pReview = acEvent.IsPlayerTransfer ? m_world.try_get<DeathReview>(*iter) : nullptr; pReview && pReview->Additions.Partial)
        std::erase_if(pReview->Additions.Entries, [&](const auto& acItem) { return acItem.BaseId == acEvent.Item.BaseId; });
    else if (pReview)
        m_world.remove<DeathReview>(*iter);
    if (!pReference || pReference == PlayerCharacter::Get())
        return;
    auto* pActor = Cast<Actor>(pReference);
    if (pActor && pActor->GetExtension()->IsPlayer())
        return;

    // A corpse may contain different unrelated rolls. A negative transfer
    // still requires a matching server count and an unambiguous local item.
    const bool take = acEvent.IsPlayerTransfer && acEvent.Item.Count < 0 && !acEvent.Drop;
    const bool common = pActor ? pActor->IsDead() : (pReference->baseForm && Gardner::LootIds::TreasureChest(pReference->baseForm->formID));
    binding.Touched |= pActor && acEvent.IsPlayerTransfer && (common || acEvent.Item.Count > 0);
    if (!pActor && common && !acEvent.Item.BaseId.ModId && Gardner::LootIds::Personal(acEvent.Item.BaseId.BaseId))
        return;
    // Nobody else hears of this deposit. Neither what was remembered of the chest nor what a partner takes may remove it.
    const auto keep = [&]
    {
        if (pActor)
        {
            keepOwn();
            // The server remembers it as well, because this game forgets it with its end.
            if (const auto known = OwnershipSystem::GetOutgoingOwnership(m_world, *iter, true); known && deposit)
            {
                RequestInventoryChanges note;
                note.Sequence = NextSequence();
                note.ServerId = known->ServerId;
                note.OwnershipEpoch = known->OwnershipEpoch;
                note.Item.BaseId = acEvent.Item.BaseId;
                note.Item.Count = acEvent.Item.Count;
                note.Private = true;
                m_transport.Send(note);
            }
            return;
        }
        if (!common || acEvent.Item.Count <= 0)
            return;
        auto& link = m_world.get_or_emplace<LinkedTreasure>(*iter);
        // Something special is never counted as loot. Taken out again, it leaves the chest as it was.
        if (Gardner::ShareableItem(acEvent.Item, true) && TESObjectREFR::CanSyncItem(acEvent.Item, false))
            link.Kept = false;
        link.Own.insert(acEvent.Item.BaseId);
    };
    const auto goLocal = [&]
    {
        binding.SharedInventory = false;
        if (deposit && acEvent.ByHand)
            TellOwnDeposit(pReference);
        keep();
    };
    // A quest of this game has begun to use this container, see ShouldSyncObject.
    if (!pActor && pReference->extraData.Contains(ExtraDataType::AliasInstanceArray))
        return goLocal();
    // Nobody else hears of this, whether a player, an NPC or a script moves it. The partner's quest looks for their own one.
    const bool gear = Gardner::QuestGear(m_world.GetModSystem().GetGameId(acEvent.Item.BaseId));
    if (gear && !deposit)
        return;
    // A merchant whom a mod brought sells from this chest. Every player trades for themselves, so nobody needs to hear of the goods
    // or the gold.
    if (auto* pUI = UI::Get(); !pActor && pUI && pUI->GetMenuOpen(BSFixedString("BarterMenu")))
    {
        if (std::exchange(binding.SharedInventory, false))
            spdlog::info("Container {:X} belongs to a merchant, leaving contents local", acEvent.FormId);
        return keep();
    }
    // Only what both games held together is the partner's business. A deposit alone creates a memory with nothing in it, and
    // a chest whose contents were compared and differ has none. Everything in there is this player's own.
    const auto* pLink = m_world.try_get<LinkedTreasure>(*iter);
    auto moved = acEvent.Item.BaseId;
    const bool own = pActor ? !binding.SharedInventory && Gardner::g_ownDeposits.Has(acEvent.FormId, base) :
                     pLink  ? pLink->Own.contains(moved) || !pLink->Ordinary.GetEntryById(moved) : binding.Compared;
    // Taken back out of a body, it is not one of those that the partner's one holds, and nobody misses it when the menu closes.
    if (pActor && own && take && m_loot && m_loot->Entity == *iter)
        m_loot->Observed.insert(moved);
    // The purse and the potions of an enemy stay the same in both games, for example when more coins come with the death.
    const bool spoils = pActor && binding.Spoils && !own && Gardner::OrdinaryRollDelta(acEvent.Item) && !IsArms(moved);
    if (!binding.SharedInventory && !spoils && !(common && take && !own))
        return goLocal();

    uint32_t serverId = 0;
    uint32_t ownershipEpoch = 0;
    if (pActor)
    {
        // The player's own changes to someone else's actor (looting, pickpocketing) are relayed to its owner
        const auto ownership = OwnershipSystem::GetOutgoingOwnership(m_world, *iter, acEvent.IsPlayerTransfer);
        if (!ownership)
        {
            spdlog::debug("Discarded an inventory change for actor {:X} that isn't owned locally (item {:X}, count {})", acEvent.FormId, acEvent.Item.BaseId.BaseId, acEvent.Item.Count);
            return keepOwn();
        }

        serverId = ownership->ServerId;
        ownershipEpoch = ownership->OwnershipEpoch;
    }
    else
    {
        const std::optional<uint32_t> serverIdRes = Utils::GetServerId(*iter);
        if (!serverIdRes)
        {
            spdlog::warn(
                "Discarded inventory change for form {:X} because it has no server entity (item {:X}, count {})", acEvent.FormId, acEvent.Item.BaseId.BaseId, acEvent.Item.Count);
            return;
        }
        serverId = *serverIdRes;
    }

    if (gear || !Gardner::ShareableItem(acEvent.Item, true) || !TESObjectREFR::CanSyncItem(acEvent.Item, pActor != nullptr))
        return goLocal();

    // Hooks run before the native call. By the time the runner fires, the operation may
    // already have happened, and more of the same stack with it. Only propose it against a possible preceding count.
    const auto current = pReference->GetInventory();
    if (!Gardner::UnambiguousStack(current, acEvent.Item.BaseId, pActor != nullptr))
        return goLocal();
    auto id = acEvent.Item.BaseId;
    const int64_t before = static_cast<int64_t>(current.GetEntryCountById(id)) - acEvent.Item.Count - moving;
    if (before < 0 || before > Gardner::kStackLimit)
        return goLocal();

    RequestInventoryChanges request;
    request.Sequence = NextSequence();
    request.ExpectedCount = static_cast<uint32_t>(before);
    request.ServerId = serverId;
    request.OwnershipEpoch = ownershipEpoch;
    request.Item = acEvent.Item;
    request.Drop = acEvent.Drop;
    request.UpdateClients = acEvent.UpdateClients;
    request.Deposit = deposit;

    if (m_transport.Send(request))
    {
        if (m_loot && m_loot->Entity == *iter)
            m_loot->Observed.insert(request.Item.BaseId);
        // A partner may have reached for the same thing in this moment, see ReturnTake. What a quest or the law moved is not meant.
        if (take && acEvent.ByHand)
            if (const auto held = PlayerCharacter::Get()->CountPlain(m_world.GetModSystem().GetGameId(id)); held && *held >= -request.Item.Count)
                m_takes.Sent(serverId, id, -request.Item.Count, request.ExpectedCount, *held);
        if (auto* link = m_world.try_get<LinkedTreasure>(*iter); link && !link->Apply(request.Item))
            binding.SharedInventory = false;
    }
    else
    {
        if (!pActor)
            binding.SharedInventory = false;
        keep();
    }

    spdlog::info("Sending item request, item: {:X}, count: {}, target object: {:X}", acEvent.Item.BaseId.BaseId, acEvent.Item.Count, acEvent.FormId);
}

void InventoryService::OnEquipmentChangeEvent(const EquipmentChangeEvent& acEvent) noexcept
{
    if (!m_transport.IsConnected())
        return;

    auto view = m_world.view<FormIdComponent>();

    const auto iter = std::find_if(std::begin(view), std::end(view), [view, formId = acEvent.ActorId](auto entity) { return view.get<FormIdComponent>(entity).Id == formId; });

    if (iter == std::end(view))
        return;

    const auto ownership = OwnershipSystem::GetOutgoingOwnership(m_world, *iter, false);
    if (!ownership)
    {
        spdlog::debug("Discarded an equipment change for actor {:X} that isn't owned locally (item {:X})", acEvent.ActorId, acEvent.ItemId);
        return;
    }

    Actor* pActor = Cast<Actor>(TESForm::GetById(acEvent.ActorId));
    if (!pActor)
        return;

    if (acEvent.ActorId == 0x14 || pActor == PlayerCharacter::Get())
    {
        SendAvatarGear(pActor, ownership->ServerId, ownership->OwnershipEpoch);
        return;
    }
    if (!view.get<FormIdComponent>(*iter).SharedInventory || pActor->GetExtension()->IsPlayer())
        return;

    auto& modSystem = World::Get().GetModSystem();

    RequestEquipmentChanges request;
    request.Sequence = NextSequence();
    request.ServerId = ownership->ServerId;
    request.OwnershipEpoch = ownership->OwnershipEpoch;

    if (!modSystem.GetServerModId(acEvent.EquipSlotId, request.EquipSlotId))
        return;
    if (!modSystem.GetServerModId(acEvent.ItemId, request.ItemId))
        return;

    request.Count = acEvent.Count;
    request.Unequip = acEvent.Unequip;
    request.IsSpell = acEvent.IsSpell;
    request.IsShout = acEvent.IsShout;
    request.IsAmmo = acEvent.IsAmmo;
    request.CurrentInventory = pActor->GetEquipment();
    if (request.CurrentInventory.LocalOnly)
        return;

    m_transport.Send(request);

    spdlog::info("Sending equipment request, item: {:X}, count: {}, target object: {:X}", acEvent.ItemId, acEvent.Count, acEvent.ActorId);
}

// Two players have taken the same thing in one moment. The server has counted the partner, and this game had already put the thing
// into the bag. It leaves the bag again, so that there is still only one, and the chest here holds what the server's one holds.
bool InventoryService::ReturnTake(const entt::entity aEntity, TESObjectREFR* apSource, const NotifyInventoryChanges& acMessage) noexcept
{
    auto id = acMessage.Item.BaseId;
    const int32_t here = apSource->GetInventory().GetEntryCountById(id);
    const auto back = m_takes.Refused(acMessage.ServerId, id, -acMessage.Item.Count, acMessage.ExpectedCount, here);
    if (!back)
        return false;
    auto* pPlayer = PlayerCharacter::Get();
    const uint32_t base = m_world.GetModSystem().GetGameId(id);
    // If the player has used, sold, dropped or put on one of them since, it may have been this one. It stays then.
    const auto inBag = pPlayer->CountPlain(base);
    if (inBag && *inBag >= back->InBag && pPlayer->LosePlain(base, back->Count))
    {
        spdlog::info("A partner took {:X} from {:X} first, {} went out of the bag again, chest changes by {}", base, apSource->formID, back->Count, back->Change);
        TellFasterFriend();
    }
    else
    {
        spdlog::warn("A partner took {:X} from {:X} first, but it can't be told apart in the bag any longer, chest changes by {}", base, apSource->formID, back->Change);
        m_takes.Keep(acMessage.ServerId, id);
    }

    Inventory::Entry rest{};
    rest.BaseId = id;
    rest.Count = back->Change;
    auto* pThings = m_world.try_get<Gardner::OwnersThings>(aEntity);
    if (pThings)
        pThings->Set(id, int64_t{here} + back->Change - Gardner::g_movingItems.Waiting(apSource->formID, id));
    auto* pActor = Cast<Actor>(apSource);
    if (pActor && pActor->IsDead())
    {
        // The rest of a quiver is still worn. Nothing goes back into it, so all of it lies there as one stack again.
        const auto current = Gardner::CommonStacks(apSource->GetInventory());
        const auto held = current.GetEntryById(id);
        if (held && held->IsWorn() && rest.Count > 0)
        {
            auto quiver = *held;
            quiver.Count = -held->Count;
            if (apSource->AddOrRemoveItem(quiver))
                rest.Count += held->Count;
        }
        else
            rest = Gardner::CorpseRemoval(current, rest, true);
    }
    auto* pLink = m_world.try_get<LinkedTreasure>(aEntity);
    if (rest.Count && (!apSource->AddOrRemoveItem(rest) || (pLink && !pLink->Ordinary.AddOrRemoveEntry(rest))))
    {
        if (pThings)
            pThings->Refill();
        else
            m_world.get<FormIdComponent>(aEntity).SharedInventory = false;
    }
    return true;
}

void InventoryService::OnNotifyInventoryChanges(const NotifyInventoryChanges& acMessage) noexcept
{
    if (!AcceptSequence(acMessage.Sequence) || acMessage.Drop)
        return;

    std::optional<entt::entity> entity;
    const bool actor = acMessage.OwnershipEpoch != 0;
    if (actor)
    {
        entity = OwnershipSystem::AcceptRemoteUpdate(m_world, acMessage.ServerId, acMessage.OwnershipEpoch);
        if (!entity)
            entity = OwnershipSystem::AcceptOwnerUpdate(m_world, acMessage.ServerId, acMessage.OwnershipEpoch);
    }
    else
    {
        entity = Utils::FindEntityByServerId(acMessage.ServerId);
        if (entity && !m_world.all_of<ObjectComponent>(*entity))
            return;
    }
    if (!entity || m_world.all_of<PlayerComponent>(*entity))
        return;

    if (m_loot && m_loot->Entity == *entity)
    {
        auto id = acMessage.Item.BaseId;
        // A partner takes from a stack of which this game has put something into the bag too, and nobody has noticed. The server
        // hears of that first, or both would keep it.
        if (auto* pSource = Cast<TESObjectREFR>(TESForm::GetById(m_loot->Form)); pSource && !acMessage.Conflict && acMessage.Item.Count < 0 &&
            m_loot->Opened && !Gardner::g_movingItems.Waiting(m_loot->Form, id))
            for (const auto& take : Gardner::MissedTakes(m_loot->Before, pSource->GetInventory(), m_loot->Observed, actor))
                if (take.BaseId == id && TESObjectREFR::CanSyncItem(take, actor) &&
                    Gardner::CameIntoBag(m_loot->Bag, PlayerCharacter::Get()->CountPlain(m_world.GetModSystem().GetGameId(id)), take))
                {
                    InventoryChangeEvent event(m_loot->Form, take);
                    event.IsPlayerTransfer = event.ByHand = true;
                    OnInventoryChangeEvent(event);
                    spdlog::info("Checked unreported menu take on {:X} item {:X}", m_loot->Form, id.BaseId);
                }
        if (acMessage.Conflict)
            m_loot.reset();
        else
            m_loot->Observed.insert(id);
    }
    auto* pBinding = m_world.try_get<FormIdComponent>(*entity);
    const bool half = pBinding && pBinding->Half.Shut(std::chrono::steady_clock::now());
    if (acMessage.Conflict || acMessage.Item.Count < 0)
    {
        // What got stuck between two rolls still becomes one of them, without what the partner has taken from it.
        if (auto* pReview = m_world.try_get<DeathReview>(*entity); pReview && half && pBinding->Half.Who == Gardner::HalfSwap::By::Death && !acMessage.Conflict)
            pReview->Additions.AddOrRemoveEntry(acMessage.Item);
        // What came with the death and has not reached this body yet still does, except for this one thing.
        else if (pReview && pReview->Additions.Partial && !acMessage.Conflict)
            std::erase_if(pReview->Additions.Entries, [&](auto& arItem)
            {
                if (arItem.BaseId != acMessage.Item.BaseId)
                    return false;
                arItem.Count = static_cast<int32_t>(acMessage.ExpectedCount) + acMessage.Item.Count;
                return arItem.Count <= 0;
            });
        else
            m_world.remove<DeathReview>(*entity);
    }
    if (auto* pPending = m_world.try_get<WaitingFor3D>(*entity))
    {
        if (!acMessage.Conflict)
            Gardner::FollowServer(pPending->SpawnRequest.InventoryContent, acMessage.Item, acMessage.ExpectedCount);
        return;
    }

    auto* pThings = m_world.try_get<Gardner::OwnersThings>(*entity);
    if (pThings && !acMessage.Conflict)
    {
        // The copy never had what stays between its owner and their quests.
        auto item = acMessage.Item;
        item.ExtraWorn = item.ExtraWornLeft = false;
        if (!TESObjectREFR::CanSyncItem(item, true) || Gardner::QuestGear(m_world.GetModSystem().GetGameId(item.BaseId)))
            return;
        pThings->Follow(item, acMessage.ExpectedCount);
    }

    // This chest has yet to be compared, because its own roll or the server's answer to it is still missing.
    // That answer comes later and already contains this change.
    if (!actor && pBinding && !pBinding->CheckedGeneratedLoot)
        return;
    // The shared contents wait until this player closes a menu, or until the game lets go of the last roll. What the partner takes
    // meanwhile comes off them. Between two rolls they follow everything that the server counts. A thing that is gone there can already
    // lie here then, and nobody knows whether the rest ever goes through. So it goes right away.
    auto* pRoll = m_world.try_get<PendingRoll>(*entity);
    const auto follows = [&]
    {
        if (half)
            return Gardner::FollowServer(pRoll->Target, acMessage.Item, acMessage.ExpectedCount);
        return !actor && acMessage.Item.Count < 0 && Gardner::CanChangeStack(pRoll->Target, acMessage.Item, acMessage.ExpectedCount, false) &&
               pRoll->Target.AddOrRemoveEntry(acMessage.Item);
    };
    const bool waits = pRoll && !acMessage.Conflict && follows();
    const auto here = [&]
    {
        auto id = acMessage.Item.BaseId;
        auto* pPlace = Cast<TESObjectREFR>(TESForm::GetById(pBinding->Id));
        const auto held = pPlace ? pPlace->GetInventory() : Gardner::WithheldInventory();
        return Gardner::UnambiguousStack(held, id, actor) && held.GetEntryCountById(id) == static_cast<int64_t>(acMessage.ExpectedCount);
    };
    if (waits && !(half && acMessage.Item.Count < 0 && here()))
    {
        if (auto* pLink = m_world.try_get<LinkedTreasure>(*entity))
            pLink->Apply(acMessage.Item);
        return;
    }

    // Never use a stale initial roll after a newer delta, even while 3D is loading.
    if (!waits)
        CancelPending(m_world, *entity);
    else
        m_world.remove<PendingOutfit>(*entity);
    if (!pBinding || pBinding->Id == 0x14)
        return;

    auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(pBinding->Id));
    if (!pObject || pObject == PlayerCharacter::Get() || actor != (Cast<Actor>(pObject) != nullptr))
        return;
    auto* pActor = Cast<Actor>(pObject);
    const bool corpse = pActor && !pActor->GetExtension()->IsPlayer() && pActor->IsDead();
    if (!pActor)
    {
        // This game's quest uses the container by now, so everything in there stays.
        if (pObject->extraData.Contains(ExtraDataType::AliasInstanceArray))
        {
            pBinding->SharedInventory = false;
            return;
        }
        auto* player = PlayerCharacter::Get();
        if (!player || !player->parentCell || pObject->GetParentCellEx() != player->parentCell ||
            pObject->IsDeleted() || pObject->IsDisabled() || pObject->IsStillLoading())
            return;
    }
    // What somebody steals from the living stays with the thief, like the crime.
    if (acMessage.Item.Count < 0 && (corpse || !pActor))
    {
        auto taken = acMessage.Item.BaseId;
        if (acMessage.Conflict)
        {
            if (ReturnTake(*entity, pObject, acMessage))
                return;
        }
        // This player has put the same into the body, and only their own one can be left in there.
        else if (corpse && !pBinding->SharedInventory && Gardner::g_ownDeposits.Has(pBinding->Id, m_world.GetModSystem().GetGameId(taken)))
            return;
        // This player has reached for it too, and the server is about to say so. Until then the chest is no worse than before.
        else if (m_takes.Meets(acMessage.ServerId, taken, -acMessage.Item.Count, acMessage.ExpectedCount,
                               pObject->GetInventory().GetEntryCountById(taken), Gardner::g_movingItems.Waiting(pBinding->Id, taken)))
            return;
    }
    const bool treasure = !pActor && pObject->baseForm && Gardner::LootIds::TreasureChest(pObject->baseForm->formID);
    // A chest that got out of step still follows what the partner takes, except where this player put in the same.
    auto* pLink = treasure ? m_world.try_get<LinkedTreasure>(*entity) : nullptr;
    // The server turned down this player's deposit, so only this chest holds it. The partner's change that got in its way
    // came first and has already made the chest local. Nobody has to do anything about that, but whoever has just put
    // something in needs to know that it stays here.
    if (acMessage.Conflict && acMessage.Item.Count > 0)
    {
        if (pLink)
            pLink->Own.insert(acMessage.Item.BaseId);
        else if (pActor && acMessage.Deposit && !pActor->IsTemporary())
            Gardner::g_ownDeposits.Move(pBinding->Id, m_world.GetModSystem().GetGameId(acMessage.Item.BaseId), acMessage.Item.Count);
        TellOwnDeposit(pObject);
    }
    // A deposit alone also creates this memory, with nothing in it. So follow only what both games held together.
    const bool held = pLink && !pLink->Own.contains(acMessage.Item.BaseId) &&
                      Gardner::CanChangeStack(pLink->Ordinary, acMessage.Item, acMessage.ExpectedCount, false);
    const bool spoils = pActor && pBinding->Spoils && Gardner::OrdinaryRollDelta(acMessage.Item) && !IsArms(acMessage.Item.BaseId);
    if (!pBinding->SharedInventory && !spoils && !((corpse || held) && acMessage.Item.Count < 0))
        return;
    const auto raw = pObject->GetInventory();
    const auto current = Gardner::CommonStacks(raw, actor);
    const auto item = Gardner::CorpseRemoval(current, acMessage.Item, corpse);
    auto stackId = item.BaseId;
    // An arrow that sticks in somebody goes into their bag in each game by itself. Then this one has it already, and perhaps the next one
    // too, or one that has missed over there.
    const auto* pArrow = pActor && !acMessage.Conflict && item.Count > 0 ? TESForm::GetById(m_world.GetModSystem().GetGameId(stackId)) : nullptr;
    if (pArrow && pArrow->formType == FormType::Ammo && Gardner::UnambiguousStack(raw, stackId, actor) &&
        raw.GetEntryCountById(stackId) >= static_cast<int64_t>(acMessage.ExpectedCount) + item.Count)
        return;
    if (acMessage.Conflict || !Gardner::UnambiguousStack(raw, stackId, actor) ||
        !Gardner::CanChangeStack(current, item, acMessage.ExpectedCount, actor) || !pObject->AddOrRemoveItem(item) ||
        static_cast<int64_t>(pObject->GetInventory().GetEntryCountById(stackId)) != static_cast<int64_t>(acMessage.ExpectedCount) + item.Count)
    {
        // The body of a copy is simply filled again.
        if (pThings && corpse && !acMessage.Conflict)
        {
            pThings->Refill();
            return;
        }
        // The roll that waits has followed the server already. So does what is remembered of the chest.
        if (waits && pLink)
            pLink->Apply(acMessage.Item);
        pBinding->SharedInventory = false;
        spdlog::warn("Inventory divergence on {:X}, leaving contents local", pBinding->Id);
    }
    else
    {
        if (pLink && !pLink->Apply(item))
            pBinding->SharedInventory = false;
        if ((corpse || treasure) && item.Count < 0)
            spdlog::info("Shared loot removed on {:X} corpse {} worn {}", pBinding->Id, corpse, item.IsWorn());
        else if (!actor && acMessage.Item.Count > 0)
            TellFriendsDeposit();
    }
}

void InventoryService::OnNotifyEquipmentChanges(const NotifyEquipmentChanges& acMessage) noexcept
{
    if (!AcceptSequence(acMessage.Sequence) || !Gardner::StaticItem(acMessage.ItemId) || (acMessage.IsShout && acMessage.IsSpell))
        return;
    const auto entity = OwnershipSystem::AcceptRemoteUpdate(m_world, acMessage.ServerId, acMessage.OwnershipEpoch);
    if (!entity)
    {
        spdlog::debug("Discarded an equipment update for actor {:X} because epoch {} is no longer current", acMessage.ServerId, acMessage.OwnershipEpoch);
        return;
    }

    m_world.remove<PendingOutfit>(*entity);
    // Equipping before the 3D loads would be undone by the spawn request's inventory
    if (auto* pWaitingFor3D = m_world.try_get<WaitingFor3D>(*entity))
    {
        if (!pWaitingFor3D->SpawnRequest.InventoryContent.LocalOnly && pWaitingFor3D->PendingEquipmentChanges.size() < 64)
            pWaitingFor3D->PendingEquipmentChanges.push_back(acMessage);
        return;
    }

    const auto* pFormIdComponent = m_world.try_get<FormIdComponent>(*entity);
    if (!pFormIdComponent || pFormIdComponent->Id == 0x14)
        return;

    // The list of a living copy may leave out a quest thing. That does not keep it from changing what it has in its hands.
    auto* pActor = Cast<Actor>(TESForm::GetById(pFormIdComponent->Id));
    if (pFormIdComponent->SharedInventory || (pFormIdComponent->DisposableInventory && pActor && !pActor->IsDead()))
        ApplyEquipmentChange(pActor, acMessage);
}

void InventoryService::ApplyEquipmentChange(Actor* apActor, const NotifyEquipmentChanges& acMessage) noexcept
{
    if (!apActor || apActor->formID == 0x14 || apActor == PlayerCharacter::Get() ||
        !apActor->GetExtension()->IsRemote() || apActor->GetExtension()->IsPlayer())
        return;
    const auto current = Gardner::CommonStacks(apActor->GetInventory());
    if (!Gardner::ShareableInventory(current))
        return;

    auto& modSystem = World::Get().GetModSystem();

    uint32_t itemId = modSystem.GetGameId(acMessage.ItemId);
    TESForm* pItem = itemId ? TESForm::GetById(itemId) : nullptr;

    if (!pItem)
    {
        spdlog::error("Could not find inventory item {:X}:{:X}", acMessage.ItemId.ModId, acMessage.ItemId.BaseId);
        return;
    }

    uint32_t equipSlotId = modSystem.GetGameId(acMessage.EquipSlotId);
    TESForm* pEquipSlot = equipSlotId ? TESForm::GetById(equipSlotId) : nullptr;
    if (acMessage.EquipSlotId && (!pEquipSlot || !Cast<BGSEquipSlot>(pEquipSlot)))
        return;
    if ((acMessage.IsSpell && !Cast<SpellItem>(pItem)) || (acMessage.IsShout && !Cast<TESShout>(pItem)))
        return;
    if (!acMessage.IsSpell && !acMessage.IsShout)
    {
        auto id = acMessage.ItemId;
        if (!acMessage.Count || acMessage.Count > static_cast<uint32_t>(current.GetEntryCountById(id)) ||
            (pItem->formType != FormType::Armor && pItem->formType != FormType::Weapon && pItem->formType != FormType::Ammo))
            return;
    }

    uint32_t slotId = 0;
    if (pEquipSlot == DefaultObjectManager::Get().rightEquipSlot)
        slotId = 1;

    auto* pEquipManager = EquipManager::Get();

    if (acMessage.IsSpell)
    {
        if (acMessage.Unequip)
            pEquipManager->UnEquipSpell(apActor, pItem, slotId);
        else
            pEquipManager->EquipSpell(apActor, pItem, slotId);

        return;
    }
    else if (acMessage.IsShout)
    {
        if (acMessage.Unequip)
            pEquipManager->UnEquipShout(apActor, pItem);
        else
            pEquipManager->EquipShout(apActor, pItem);

        return;
    }

    // TODO: ExtraData necessary? probably
    if (acMessage.Unequip)
    {
        pEquipManager->UnEquip(apActor, pItem, nullptr, acMessage.Count, pEquipSlot, false, true, false, false, nullptr);
    }
    else
    {
        // Let the game resolve the affected armor slots. Removing and replaying
        // every worn piece could leave a remote actor undressed after one update.
        pEquipManager->Equip(apActor, pItem, nullptr, acMessage.Count, pItem->formType == FormType::Armor ? nullptr : pEquipSlot, false, true, false, false);
    }
}

void InventoryService::OnNotifyInventorySnapshot(const NotifyInventorySnapshot& acMessage) noexcept
{
    if (!AcceptSequence(acMessage.Sequence))
        return;
    const auto entity = OwnershipSystem::AcceptRemoteUpdate(m_world, acMessage.ServerId, acMessage.OwnershipEpoch);
    if (!entity)
    {
        spdlog::debug("Discarded an inventory snapshot for actor {:X} because epoch {} is no longer current", acMessage.ServerId, acMessage.OwnershipEpoch);
        return;
    }

    ApplyRemoteInventory(m_world, *entity, acMessage.CurrentInventory);
}

// Some things only come into being with the death. The body of a copy has to hold them too.
void InventoryService::OnNotifyDeath(const NotifyDeathStateChange& acMessage) noexcept
{
    const auto entity = OwnershipSystem::AcceptRemoteUpdate(m_world, acMessage.Id, acMessage.OwnershipEpoch);
    if (!entity || m_world.all_of<PlayerComponent>(*entity))
        return;
    if (auto* pThings = m_world.try_get<Gardner::OwnersThings>(*entity))
        pThings->Die(acMessage.IsDead ? acMessage.DeathItems : Inventory{});
    // A roll that still waits would take out again what only came with the death.
    if (auto* pRoll = m_world.try_get<PendingRoll>(*entity); pRoll && acMessage.IsDead)
        for (const auto& item : acMessage.DeathItems.Entries)
            if (auto id = item.BaseId; !pRoll->Target.GetEntryById(id))
                pRoll->Target.AddOrRemoveEntry(item);
    if (auto* pWaiting = m_world.try_get<WaitingFor3D>(*entity); pWaiting && acMessage.IsDead)
        for (const auto& item : acMessage.DeathItems.Entries)
            if (auto id = item.BaseId; !pWaiting->SpawnRequest.InventoryContent.GetEntryById(id))
                pWaiting->SpawnRequest.InventoryContent.AddOrRemoveEntry(item);
}

void InventoryService::ApplyRemoteInventory(World& aWorld, const entt::entity aEntity, const Inventory& acInventory) noexcept
{
    // The spawn request's inventory is applied once the 3D loads, anything applied before that would be overwritten
    if (auto* pWaitingFor3D = aWorld.try_get<WaitingFor3D>(aEntity))
    {
        pWaitingFor3D->SpawnRequest.InventoryContent = acInventory;
        pWaitingFor3D->PendingEquipmentChanges.clear();
        return;
    }

    const auto* pFormIdComponent = aWorld.try_get<FormIdComponent>(aEntity);
    Actor* pActor = pFormIdComponent ? Cast<Actor>(TESForm::GetById(pFormIdComponent->Id)) : nullptr;
    if (!pActor || (pActor->IsTemporary() && !pActor->GetNiNode() && !pActor->GetExtension()->IsRemotePlayer()))
        return;

    BindInventory(aWorld, aEntity, pActor, acInventory, pFormIdComponent->DisposableInventory);
}

void InventoryService::RepairOutfit(Actor* apActor, const Inventory* apOwner, uint32_t aReplica) noexcept
{
    if (!apActor || apActor == PlayerCharacter::Get() || apActor->formID == 0x14 ||
        (apActor->IsTemporary() && (aReplica < 0xFF000000 || aReplica != apActor->formID)) ||
        apActor->IsDeleted() || apActor->IsDisabled() || apActor->IsStillLoading() || !apActor->GetNiNode() ||
        apActor->GetExtension()->IsPlayer() || !apActor->GetExtension()->IsRemote() || apActor->IsDead())
        return;

    const auto held = apActor->GetArmor();
    if (held.LocalOnly || held.Entries.empty() || held.Entries.size() > Gardner::kInventoryLimit)
        return;
    const auto* pBase = Cast<TESNPC>(apActor->baseForm);
    auto* pManager = EquipManager::Get();
    if (!pBase || !pManager)
        return;

    // An empty body slot can coexist with a perfectly good helmet and
    // boots. Fill gaps only from this NPC's own marked native outfit.
    const auto* pick = apActor->GetLeveledPick();
    auto* outfit = pick && pick->defaultOutfit ? pick->defaultOutfit : pBase->defaultOutfit;
    if (!outfit && pBase->IsTemporary())
        if (const auto* pReal = pBase->GetTemplateBase())
            outfit = pReal->defaultOutfit;
    const bool standard = outfit && DiscoveryService::UsesDefaultModlist();
    uint32_t occupied = 0;
    for (const auto& entry : held.Entries)
        if (entry.IsWorn())
            occupied |= standard ? Gardner::ArmorSlots(World::Get().GetModSystem().GetGameId(entry.BaseId)) : ~uint32_t{0};

    Vector<TESForm*> pieces;
    size_t own = 0;
    const auto tryPiece = [&](const Inventory::Entry& acEntry, bool aDefault)
    {
        if (pieces.size() >= 32 || !Gardner::CanWearHeldPiece(held, acEntry))
            return;
        const auto id = World::Get().GetModSystem().GetGameId(acEntry.BaseId);
        auto* pItem = id ? TESForm::GetById(id) : nullptr;
        if (!pItem || pItem->formID != id || pItem->formType != FormType::Armor ||
            std::find(pieces.begin(), pieces.end(), pItem) != pieces.end())
            return;
        const uint32_t mask = standard ? Gardner::ArmorSlots(id) : ~uint32_t{0};
        // The hands are no gap in the clothes. A shield would take a bow or a greatsword out of them. A piece from a mod can cover
        // anything, so it only goes to somebody who wears nothing.
        constexpr uint32_t cShield = 0x200;
        if (aDefault && ((occupied & mask) || mask == cShield))
            return;
        pieces.push_back(pItem);
        own += aDefault;
        occupied |= mask;
    };

    const auto* pReport = apOwner && Gardner::ShareableInventory(*apOwner) ? apOwner : nullptr;
    // An owner who shows them half dressed means it. If nothing is worn there, that game has not dressed them yet.
    bool dressed = false;
    if (pReport)
    {
        for (const auto& item : pReport->Entries)
            if (item.IsWorn())
            {
                const auto* pWorn = TESForm::GetById(World::Get().GetModSystem().GetGameId(item.BaseId));
                dressed |= pWorn && pWorn->formType == FormType::Armor;
                tryPiece(item, false);
            }
    }
    const auto* pChanges = outfit ? apActor->GetContainerChanges() : nullptr;
    if (pChanges && pChanges->entries)
    {
        for (auto* pEntry : *pChanges->entries)
        {
            if (!pEntry || !pEntry->form || pEntry->form->formType != FormType::Armor || !pEntry->dataList)
                continue;
            for (auto* pExtra : *pEntry->dataList)
            {
                auto* pOutfit = pExtra ? static_cast<ExtraOutfitItem*>(pExtra->GetByType(ExtraDataType::OutfitItem)) : nullptr;
                if (!pOutfit || pOutfit->OutfitId != outfit->formID)
                    continue;
                Inventory::Entry piece{};
                piece.Count = 1;
                piece.ExtraWorn = true;
                if (World::Get().GetModSystem().GetServerModId(pEntry->form->formID, piece.BaseId) &&
                    !(dressed && std::ranges::any_of(pReport->Entries, [&](const auto& item) { return item.BaseId == piece.BaseId && !item.IsWorn(); })))
                    tryPiece(piece, true);
            }
        }
    }

    if (pieces.empty())
        return;
    ScopedInventoryOverride inventory;
    for (auto* pArmor : pieces)
        pManager->Equip(apActor, pArmor, nullptr, 1, nullptr, false, true, false, true);
    spdlog::info("Requested {} existing outfit pieces for remote NPC {:X}, {} of them from the actor's own outfit", pieces.size(), apActor->formID, own);
}

// The server may have written this list before it heard what this player has just taken out of the body.
Inventory InventoryService::WithoutTakes(const uint32_t aServerId, Inventory aList) noexcept
{
    const auto entries = aList.Entries;
    for (const auto& entry : entries)
    {
        auto change = entry;
        change.Count = m_takes.Left(aServerId, change.BaseId, entry.Count) - entry.Count;
        if (change.Count < 0)
            aList.AddOrRemoveEntry(change);
    }
    return aList;
}

void InventoryService::BindInventory(World& aWorld, entt::entity aEntity, Actor* apActor, const Inventory& acServers, bool aDisposable, bool aSettled) noexcept
{
    auto* pForm = aWorld.try_get<FormIdComponent>(aEntity);
    if (!pForm || !apActor || apActor->formID != pForm->Id || pForm->Id == 0x14 || apActor == PlayerCharacter::Get())
        return;
    const auto* pRoll = aWorld.try_get<PendingRoll>(aEntity);
    const auto* pWaited = aWorld.try_get<PendingOutfit>(aEntity);
    // Whoever has fallen since the first list came did not lie here before.
    const bool lay = pRoll ? pRoll->Lay : pWaited ? pWaited->Lay : apActor->IsDead();
    const Inventory taken = pRoll ? pRoll->Taken : pWaited ? pWaited->Taken : Inventory{};
    aWorld.remove<PendingOutfit>(aEntity);
    const bool stocked = apActor->GetExtension()->IsStocked();
    apActor->GetExtension()->SetStocked(false);
    const auto* remote = aWorld.try_get<RemoteComponent>(aEntity);
    const Inventory list = remote && apActor->IsDead() && !aSettled ? aWorld.ctx().at<InventoryService>().WithoutTakes(remote->Id, acServers) : acServers;
    const auto* player = PlayerCharacter::Get();
    const bool replica = aDisposable && remote && apActor->IsTemporary() &&
                         aWorld.GetCharacterService().HasNpcReplica(pForm->Id, remote->Id, remote->OwnershipEpoch);
    pForm->DisposableInventory = aDisposable && apActor->IsTemporary();
    // Keys, books, what a quest asks for and what somebody has improved never pass between two games. All else is the same for
    // everybody, also a torch that the owner's one holds in its hand.
    const auto shared = [&]
    {
        auto plain = Gardner::ShareableInventory(list) ? list : Gardner::WithheldInventory();
        plain.Partial = false;
        for (auto& item : plain.Entries)
            if (!TESObjectREFR::CanSyncItem(item, true))
                item.ExtraWorn = item.ExtraWornLeft = false;
        std::erase_if(plain.Entries, [&](const auto& acEntry)
        {
            const bool everybodys = TESObjectREFR::CanSyncItem(acEntry, true) && !Gardner::QuestGear(aWorld.GetModSystem().GetGameId(acEntry.BaseId));
            return !everybodys;
        });
        return plain;
    };
    auto* pThings = aWorld.try_get<Gardner::OwnersThings>(aEntity);
    if (!replica)
        aWorld.remove<Gardner::OwnersThings>(aEntity);
    else if (!pThings || !aSettled) // A list that has waited for the model is older than what came since.
    {
        const auto before = pThings ? *pThings : Gardner::OwnersThings{.Settled = stocked, .Own = pForm->Touched};
        pThings = &aWorld.emplace_or_replace<Gardner::OwnersThings>(aEntity, Gardner::OwnersThings{shared()});
        pThings->Own = before.Own;
        // What the living one held is no reason to leave the body without what came with the death, unless this player has just
        // reached into a pocket.
        pThings->Open = before.Open || (apActor->IsDead() && (before.Settled || (stocked && Gardner::g_movingItems.Busy(pForm->Id))));
    }
    if (!aSettled && player && player->parentCell && remote && (replica || (!aDisposable && !apActor->IsTemporary())) &&
        !apActor->GetExtension()->IsPlayer() && apActor->GetExtension()->IsRemote() && aWorld.view<PendingOutfit>().size() < 192)
    {
        const bool defer = apActor->IsStillLoading() || !apActor->GetNiNode() ||
                           apActor->GetExtension()->Reconciliation != ActorExtension::ReconciliationStage::None;
        if (defer || !apActor->IsDead())
        {
            const auto now = std::chrono::steady_clock::now();
            // A delayed visual check never transfers or creates an item.
            auto target = defer ? list : Gardner::DisplayEquipment(list);
            auto& waits = aWorld.emplace<PendingOutfit>(aEntity, PendingOutfit{pForm->Id, remote->Id, remote->OwnershipEpoch,
                player->parentCell->formID, defer, std::move(target), now + (defer ? 125ms : 1200ms), now + 12s,
                replica ? pForm->Id : 0u});
            waits.Lay = lay;
            waits.Taken = taken;
        }
        if (defer)
        {
            pForm->SharedInventory = false;
            // Whatever waits to be matched is matched when this one is bound.
            if (aWorld.remove<PendingRoll>(aEntity))
                pForm->CheckedGeneratedLoot = false;
            return;
        }
    }
    const bool first = !pForm->CheckedGeneratedLoot, waited = pRoll;
    pForm->CheckedGeneratedLoot = true;
    aWorld.remove<PendingRoll>(aEntity);
    pForm->SharedInventory = false;
    // See ProcessBodies
    if (replica && apActor->IsDead())
        return;
    if (replica)
    {
        // An early owner snapshot with no body armor must not
        // undress a living replica. Keep its native held outfit in that case.
        const auto hasBody = [](const Inventory& aGear, bool aWorn)
        {
            for (const auto& item : aGear.Entries)
            {
                const uint32_t mask = Gardner::ArmorSlots(World::Get().GetModSystem().GetGameId(item.BaseId));
                if ((!aWorn || item.IsWorn()) && mask != ~uint32_t{0} && (mask & 4u))
                    return true;
            }
            return false;
        };
        if (!Gardner::ShareableInventory(list) ||
            (hasBody(apActor->GetArmor(), false) && !hasBody(list, true)))
        {
            RepairOutfit(apActor, &list, pForm->Id);
            spdlog::info("Kept held outfit for living replica {:X} epoch {}", pForm->Id, remote->OwnershipEpoch);
            return;
        }
    }
    if (aDisposable && !replica && !apActor->GetExtension()->IsRemotePlayer())
        return;
    if (!aDisposable)
    {
        RepairOutfit(apActor, &list);
        RepairWeapons(apActor, list);
    }
    if (apActor->GetExtension()->IsRemotePlayer())
    {
        const auto display = Gardner::DisplayEquipment(list);
        if (!pForm->DisposableInventory || !remote || display.LocalOnly)
            return;
        auto pieces = ReadDisplay(aWorld, display);
        // Without this armor nobody sees the body of a vampire lord, see FixVampireLordModel.
        if (apActor->IsVampireLord())
            pieces.push_back({Actor::VampireLordArmor, Gardner::GearPlace::Body});
        auto* pGear = aWorld.try_get<AvatarGear>(aEntity);
        if (!pGear || pGear->Form != pForm->Id || pGear->Server != remote->Id)
            pGear = &aWorld.emplace_or_replace<AvatarGear>(aEntity, AvatarGear{pForm->Id, remote->Id});
        pGear->Shout = aWorld.GetModSystem().GetGameId(display.CurrentMagicEquipment.Shout);
        pGear->Watch.Want(pieces);
        DressAvatar(aWorld, aEntity);
        return;
    }
    if (!Gardner::ShareableInventory(list))
        return;

    const auto& target = replica ? pThings->Content : list;
    const auto current = Gardner::CommonStacks(apActor->GetActorInventory());
    const bool matched = Gardner::MatchingContents(current, target, true) && !(replica && current.Partial);
    if (pForm->DisposableInventory && (!matched || current.CurrentMagicEquipment != target.CurrentMagicEquipment))
    {
        // The list says nothing about a weapon that is special. The copy fights on with its own ones then. If it names the one in the
        // owner's right hand, only something else is missing, for example a quest thing in the pocket.
        const auto named = [&](const Inventory& acList)
        {
            return std::any_of(acList.Entries.begin(), acList.Entries.end(), [&](const auto& acEntry)
            {
                const uint32_t id = acEntry.ExtraWorn ? aWorld.GetModSystem().GetGameId(acEntry.BaseId) : 0;
                const auto* pItem = id ? TESForm::GetById(id) : nullptr;
                return pItem && pItem->formType == FormType::Weapon;
            });
        };
        // What a quest asks for is named there as well, but the copy never gets it.
        const bool ownArms = !named(target) && (list.Partial || named(list));
        if (!apActor->SetActorInventory(target, ownArms))
            return;
        if (ownArms && replica && !apActor->IsDead())
            spdlog::info("Copy {:X} keeps its own weapons, the list of its owner's one leaves something out", apActor->formID);
    }
    else if (!matched)
    {
        const auto now = std::chrono::steady_clock::now();
        if ((!first && !waited) || aDisposable || !apActor->GetExtension()->IsRemote() || apActor->GetExtension()->IsPlayer() ||
            !apActor->GetLeveledPick() || (!Gardner::ShareableInventory(current) && !pForm->Half.Shut(now)))
            return;
        // Nothing is matched any more once this game runs the actor. If the body stays after all, this is the last chance.
        if (first || apActor->IsDead() || aWorld.GetCharacterService().ChangesBody(pForm->Id))
        {
            QueueGeneratedLoot(aWorld, aEntity, list, true);
            // Whoever has fallen while it waited did not lie here before.
            if (auto* pAgain = aWorld.try_get<PendingRoll>(aEntity))
            {
                pAgain->Lay = lay;
                pAgain->Taken = taken;
            }
            return;
        }
        const auto result = apActor->AlignGeneratedLoot(list, pForm->Half.Shut(now, Gardner::HalfSwap::By::Roll));
        pForm->Half.Note(result, now, Gardner::HalfSwap::By::Roll);
        if (result != Gardner::Swap::Done)
        {
            pForm->Half.Note(apActor->AlignSpoils(list, lay, pForm->Spoils), now, Gardner::HalfSwap::By::Spoils);
            if (pForm->Half.Shut(now))
                QueueGeneratedLoot(aWorld, aEntity, list, true);
            return;
        }
    }
    pForm->SharedInventory = !apActor->GetExtension()->IsPlayer() && !(replica && list.Partial);
    apActor->GetExtension()->SetStocked(pForm->SharedInventory);
}

void InventoryService::RepairWeapons(Actor* apActor, const Inventory& acTarget) noexcept
{
    if (!apActor || apActor == PlayerCharacter::Get() || !apActor->GetExtension()->IsRemote() || apActor->IsDeleted() ||
        apActor->IsDead() || apActor->IsDisabled() || apActor->IsStillLoading() || !apActor->GetNiNode() ||
        !apActor->currentProcess || !Gardner::ShareableInventory(acTarget))
        return;
    auto* pManager = EquipManager::Get();
    if (!pManager)
        return;
    const auto held = apActor->GetInventory([](TESForm& form) { return form.formType == FormType::Weapon; });
    for (const auto& entry : acTarget.Entries)
    {
        if (!entry.IsWorn() || !Gardner::UnambiguousStack(held, entry.BaseId))
            continue;
        auto key = entry.BaseId;
        if (held.GetEntryCountById(key) != 1)
            continue;
        const uint32_t id = World::Get().GetModSystem().GetGameId(key);
        auto* pWeapon = id ? TESForm::GetById(id) : nullptr;
        const bool left = !entry.ExtraWorn && entry.ExtraWornLeft;
        if (!pWeapon || pWeapon->formType != FormType::Weapon || apActor->GetEquippedWeapon(left ? 0 : 1) == pWeapon)
            continue;
        auto* pSlot = left ? DefaultObjectManager::Get().leftEquipSlot : DefaultObjectManager::Get().rightEquipSlot;
        ScopedInventoryOverride inventory;
        pManager->Equip(apActor, pWeapon, nullptr, 1, pSlot, false, true, false, true);
        spdlog::info("Requested held weapon on {:X} left {}", apActor->formID, left);
    }
}

void InventoryService::SendAvatarGear(Actor* apActor, uint32_t aId, uint32_t aEpoch) noexcept
{
    if (!apActor || apActor != PlayerCharacter::Get() || !apActor->currentProcess || !apActor->parentCell ||
        !apActor->GetNiNode() || apActor->IsStillLoading() || !m_transport.IsOnline())
        return;
    auto gear = apActor->GetEquipment();
    if (gear.LocalOnly || (m_lastGear && m_gearActor == aId && m_gearEpoch == aEpoch &&
        m_lastGear->CurrentMagicEquipment == gear.CurrentMagicEquipment && Gardner::MatchingContents(*m_lastGear, gear, true)))
        return;
    RequestInventorySnapshot display{};
    display.Sequence = NextSequence();
    display.ServerId = aId;
    display.OwnershipEpoch = aEpoch;
    display.CurrentInventory = gear;
    if (m_transport.Send(display))
    {
        m_lastGear = std::move(gear);
        m_gearActor = aId;
        m_gearEpoch = aEpoch;
    }
}

void InventoryService::UpdateAvatarGear() noexcept
{
    if (!m_transport.IsOnline())
        return;
    auto* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || pPlayer->IsStillLoading())
        return;
    if (const auto owner = OwnershipSystem::FindUniqueActor(m_world, pPlayer->formID))
        SendAvatarGear(pPlayer, owner->ServerId, owner->OwnershipEpoch);

    auto view = m_world.view<AvatarGear>();
    Vector<entt::entity> entities(view.begin(), view.end());
    for (auto entity : entities)
    {
        const auto* pGear = m_world.try_get<AvatarGear>(entity);
        const auto* pRemote = m_world.try_get<RemoteComponent>(entity);
        const auto* pForm = m_world.try_get<FormIdComponent>(entity);
        if (!pGear || !pRemote || !pForm || !pForm->DisposableInventory || pGear->Server != pRemote->Id || pGear->Form != pForm->Id)
        {
            m_world.remove<AvatarGear>(entity);
            continue;
        }
        if (!m_world.all_of<WaitingFor3D>(entity))
            DressAvatar(m_world, entity);
    }
}

void InventoryService::DressAvatar(World& aWorld, entt::entity aEntity) noexcept
{
    auto* pGear = aWorld.try_get<AvatarGear>(aEntity);
    auto* pActor = pGear ? Cast<Actor>(TESForm::GetById(pGear->Form)) : nullptr;
    // A body without a process has no hands to look at.
    if (!pActor || !pActor->IsTemporary() || !pActor->GetExtension()->IsRemotePlayer() || pActor->IsDeleted() || pActor->IsDisabled() ||
        pActor->IsStillLoading() || !pActor->GetNiNode() || !pActor->currentProcess || !pActor->currentProcess->middleProcess)
        return;
    auto& watch = pGear->Watch;
    const auto now = std::chrono::steady_clock::now();
    // What a body lost while it is on its knees can wait until it stands.
    if (now < watch.Next || (watch.Settled() && pActor->actorState.IsBleedingOut()))
        return;

    const bool settled = watch.Settled();
    const auto steps = watch.Look(pActor->GetShownGear(), now);
    if (!settled && watch.Settled())
    {
        std::vector<Gardner::GearStep> left;
        for (const auto& task : watch.Tasks)
            if (!task.Done)
                left.push_back(task.Step);
        if (!left.empty() && left != pGear->GivenUp)
        {
            spdlog::warn("Avatar gear did not settle on {:X}", pActor->formID);
            for (const auto& [piece, putOn] : left)
                spdlog::info("Avatar {:X} {} {:X} in place {}", pActor->formID, putOn ? "goes without" : "keeps", piece.Form, static_cast<uint32_t>(piece.Place));
        }
        pGear->GivenUp = std::move(left);
    }
    const uint32_t shout = std::exchange(pGear->Shout, 0);
    auto* pShout = shout ? Cast<TESShout>(TESForm::GetById(shout)) : nullptr;

    // The game's own code runs from here on. The component may be gone after it.
    for (const auto& step : steps)
        step.PutOn ? pActor->PutOn(step.Piece) : pActor->TakeOff(step.Piece);
    if (pShout && pActor->equippedShout != pShout && EquipManager::Get())
        EquipManager::Get()->EquipShout(pActor, pShout);
}

void InventoryService::RunWeaponStateUpdates() noexcept
{
    if (!m_transport.IsConnected())
        return;

    static std::chrono::steady_clock::time_point lastSendTimePoint;
    constexpr auto cDelayBetweenUpdates = 500ms;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSendTimePoint < cDelayBetweenUpdates)
        return;

    lastSendTimePoint = now;
    UpdateAvatarGear();

    auto view = m_world.view<FormIdComponent, LocalComponent>();

    for (auto entity : view)
    {
        const auto& formIdComponent = view.get<FormIdComponent>(entity);
        Actor* const pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
        auto& localComponent = view.get<LocalComponent>(entity);
        if (!pActor)
            continue;

        if (localComponent.IsDead && !pActor->GetExtension()->IsPlayer())
        {
            localComponent.IsWeaponDrawn = false;
            continue;
        }
        bool isWeaponDrawn = pActor->actorState.IsWeaponDrawn();
        if (isWeaponDrawn != localComponent.IsWeaponDrawn)
        {
            DrawWeaponRequest request;
            request.Id = localComponent.Id;
            request.OwnershipEpoch = localComponent.OwnershipEpoch;
            request.IsWeaponDrawn = isWeaponDrawn;
            if (m_transport.Send(request))
                localComponent.IsWeaponDrawn = isWeaponDrawn;
        }
    }
}

void InventoryService::BeginLoot(TESObjectREFR* apSource) noexcept
{
    auto* player = PlayerCharacter::Get();
    if (!m_transport.IsOnline() || !player || !player->parentCell || !apSource || apSource == player ||
        !apSource->baseForm || apSource->IsDeleted() || apSource->IsDisabled() || apSource->IsStillLoading() || apSource->GetParentCellEx() != player->parentCell)
        return;
    auto* actor = Cast<Actor>(apSource);
    if (actor ? (!actor->IsDead() || actor->GetExtension()->IsPlayer()) :
        apSource->baseForm->formType != FormType::Container || !Gardner::LootIds::TreasureChest(apSource->baseForm->formID))
        return;
    // A copy, or somebody with a part in a quest. What somebody takes from them is looked at piece by piece.
    const bool part = apSource->extraData.HasQuestObjectAlias() || apSource->extraData.Contains(ExtraDataType::AliasInstanceArray);
    if (part || apSource->IsTemporary())
    {
        const auto inside = apSource->GetInventory();
        spdlog::info("Opened {:X} with {} stacks, {} pieces, in a quest {}", apSource->formID, inside.Entries.size(), Gardner::Pieces(inside), part);
        return;
    }
    auto forms = m_world.view<FormIdComponent>();
    for (auto entity : forms)
    {
        const auto& binding = forms.get<FormIdComponent>(entity);
        if (binding.Id != apSource->formID || m_world.any_of<PlayerComponent, WaitingFor3D>(entity))
            continue;
        if (m_loot && m_loot->Entity == entity && m_loot->Opened)
            return;
        const auto server = Utils::GetServerId(entity);
        const auto epoch = OwnershipSystem::GetOwnershipEpoch(m_world, entity);
        if (!server || (actor ? !epoch : !m_world.all_of<ObjectComponent>(entity)))
            return;
        auto before = Gardner::CommonStacks(apSource->GetInventory(), actor != nullptr);
        if (before.LocalOnly || before.Entries.empty())
            return;
        LootMenu menu;
        menu.Session = Gardner::g_boundary.Capture();
        menu.Started = Gardner::RecentDrop::Clock::now();
        menu.Entity = entity;
        menu.Form = binding.Id;
        menu.Server = *server;
        menu.Epoch = epoch;
        menu.Cell = player->parentCell->formID;
        spdlog::info("Loot of {:X} server {:X} has {} stacks, {} pieces, partial {}, shared {}", binding.Id, *server, before.Entries.size(),
                     Gardner::Pieces(before), before.Partial, binding.SharedInventory);
        for (const auto& item : before.Entries)
            if (const auto held = player->CountPlain(m_world.GetModSystem().GetGameId(item.BaseId)))
                menu.Bag[item.BaseId] = *held;
        menu.Before = std::move(before);
        m_loot = std::move(menu);
        return;
    }
}

void InventoryService::CheckLoot() noexcept
{
    if (!m_loot)
        return;
    auto& menu = *m_loot;
    const auto now = Gardner::RecentDrop::Clock::now();
    auto* player = PlayerCharacter::Get();
    auto* ui = UI::Get();
    if (!m_transport.IsOnline() || !player || !player->parentCell || player->parentCell->formID != menu.Cell ||
        !Gardner::g_boundary.Current(menu.Session) || !m_world.valid(menu.Entity) || !ui || player->IsStillLoading() ||
        ui->GetMenuOpen(BSFixedString("Loading Menu")) || ui->GetMenuOpen(BSFixedString("Main Menu")) ||
        now - menu.Started > 5min)
    {
        m_loot.reset();
        return;
    }
    if (ui->GetMenuOpen(BSFixedString("ContainerMenu")))
    {
        menu.Opened = true;
        menu.Closed = {};
        return;
    }
    if (!menu.Opened)
    {
        if (now - menu.Started > 2s)
            m_loot.reset();
        return;
    }
    if (menu.Closed == Gardner::RecentDrop::Clock::time_point{})
        menu.Closed = now;
    if (now - menu.Closed < 200ms)
        return;

    auto completed = std::move(*m_loot);
    m_loot.reset();
    const auto* binding = m_world.try_get<FormIdComponent>(completed.Entity);
    if (!binding || binding->Id != completed.Form || Utils::GetServerId(completed.Entity) != completed.Server ||
        OwnershipSystem::GetOwnershipEpoch(m_world, completed.Entity) != completed.Epoch)
        return;
    auto* source = Cast<TESObjectREFR>(TESForm::GetById(completed.Form));
    if (!source || source == player || source->IsDisabled() || source->IsDeleted() || source->IsStillLoading() ||
        source->GetParentCellEx() != player->parentCell || source->extraData.Contains(ExtraDataType::AliasInstanceArray))
        return;
    auto* actor = Cast<Actor>(source);
    if ((actor != nullptr) != (completed.Epoch != 0) || (actor && (!actor->IsDead() || actor->GetExtension()->IsPlayer())))
        return;

    const auto missing = Gardner::MissedTakes(completed.Before, source->GetInventory(), completed.Observed, actor != nullptr);
    for (const auto& take : missing)
    {
        if (!TESObjectREFR::CanSyncItem(take, actor != nullptr))
            continue;
        InventoryChangeEvent event(completed.Form, take);
        event.IsPlayerTransfer = true;
        // If a partner was faster, only what this player has for certain goes back.
        event.ByHand = Gardner::CameIntoBag(completed.Bag, player->CountPlain(m_world.GetModSystem().GetGameId(take.BaseId)), take);
        OnInventoryChangeEvent(event);
        spdlog::info("Checked unreported menu take on {:X} item {:X}", completed.Form, take.BaseId.BaseId);
    }
}
