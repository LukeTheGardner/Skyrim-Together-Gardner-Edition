#include <Games/References.h>
#include <Gardner/Activation.h>
#include <Gardner/InventoryPolicy.h>
#include <Gardner/Combat.h>
#include <Gardner/ActorValuePolicy.h>
#include <Forms/SpellItem.h>
#include <Forms/TESShout.h>
#include <Games/Skyrim/EquipManager.h>
#include <Games/Skyrim/Interface/UI.h>
#include <AI/AIProcess.h>
#include <Misc/MiddleProcess.h>
#include <Misc/GameVM.h>
#include <DefaultObjectManager.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Forms/TESNPC.h>
#include <Forms/TESFaction.h>
#include <Forms/TESQuest.h>
#include <Components/TESActorBaseData.h>
#include <ExtraData/ExtraFactionChanges.h>
#include <ExtraData/ExtraLeveledCreature.h>
#include <Games/Memory.h>
#include <Combat/CombatController.h>

#include <Events/HealthChangeEvent.h>
#include <Events/InventoryChangeEvent.h>
#include <Gardner/GeneratedLoot.h>
#include <Gardner/MovingItems.h>
#include <Gardner/OwnDeaths.h>
#include <Events/MountEvent.h>
#include <Events/DialogueEvent.h>
#include <Games/Misc/MenuTopicManager.h>
#include <Events/HitEvent.h>
#include <Events/RemoveSpellEvent.h>

#include <Games/TES.h>
#include <World.h>
#include <Services/PapyrusService.h>
#include <Services/InventoryService.h>
#include <Services/PartyDropService.h>

#include <Forms/ActorValueInfo.h>
#include <Forms/TESRace.h>

#include <Effects/ValueModifierEffect.h>

#include <Games/Skyrim/Misc/InventoryEntry.h>
#include <Games/Skyrim/ExtraData/ExtraCount.h>
#include <Games/Misc/ActorKnowledge.h>

#include <ExtraData/ExtraDataList.h>
#include <ExtraData/ExtraCharge.h>
#include <ExtraData/ExtraCount.h>
#include <ExtraData/ExtraEnchantment.h>
#include <ExtraData/ExtraHealth.h>
#include <ExtraData/ExtraPoison.h>
#include <ExtraData/ExtraSoul.h>
#include <ExtraData/ExtraTextDisplayData.h>
#include <Forms/EnchantmentItem.h>
#include <Forms/AlchemyItem.h>
#include <Forms/TESObjectCELL.h>

#include <Structs/Skyrim/AnimationGraphDescriptor_BHR_Master.h>

#include <Games/Overrides.h>
#include <Games/Skyrim/BSAnimationGraphManager.h>
#include <Havok/hkbStateMachine.h>
#include <Havok/hkbBehaviorGraph.h>
#include <Havok/bhkCharacterController.h>

#include <ModCompat/BehaviorVar.h>

namespace
{
// AI updates run on job threads, so ownership is resolved when the runner hands the event to the main thread
void QueueActorInventoryChange(InventoryChangeEvent aEvent, TESObjectREFR* apTransferReference = nullptr)
{
    aEvent.IsPlayerTransfer = apTransferReference && apTransferReference == PlayerCharacter::Get();
    // Only the plain stack is counted. An improved or named copy beside it is not part of what the server knows.
    if (Gardner::ShareableItem(aEvent.Item, true))
        aEvent.Move = Gardner::g_movingItems.Begin(aEvent.FormId, aEvent.Item.BaseId, aEvent.Item.Count);
    World::Get().GetRunner().Trigger(std::move(aEvent));
}
}

#ifdef SAVE_STUFF

#include <Games/Skyrim/SaveLoad.h>
#include "Actor.h"

void Actor::Save_Reversed(const uint32_t aChangeFlags, Buffer::Writer& aWriter)
{
    BGSSaveFormBuffer buffer;

    Save(&buffer);

    AIProcess* pProcess = currentProcess;
    const int32_t handlerId = pProcess != nullptr ? pProcess->handlerId : -1;

    aWriter.WriteBytes((uint8_t*)&handlerId, 4); // TODO: is this needed ?
    aWriter.WriteBytes((uint8_t*)&flags1, 4);

    //     if (!handlerId
    //         && (uint8_t)AIProcess::GetBoolInSubStructure(pProcess))
    //     {
    //         Actor::SaveSkinFar(this);
    //     }

    TESObjectREFR::Save_Reversed(aChangeFlags, aWriter);

    if (pProcess)
        ; // Skyrim saves the process manager state, but we don't give a shit so skip !

    aWriter.WriteBytes((uint8_t*)&unk194, 4);
    aWriter.WriteBytes((uint8_t*)&headTrackingUpdateDelay, 4);
    aWriter.WriteBytes((uint8_t*)&unk9C, 4);
    // We skip 0x180 as it's not something we care about, some timer related data

    aWriter.WriteBytes((uint8_t*)&unk98, 4);
    // skip A8 - related to timers
    // skip AC - related to timers as well
    aWriter.WriteBytes((uint8_t*)&unkB0, 4);
    // skip E4 - never seen this used
    // skip E8 - same as E4
    aWriter.WriteBytes((uint8_t*)&unk84, 4);
    aWriter.WriteBytes((uint8_t*)&unkA4, 4);
    // skip baseForm->weight
    // skip 12C

    // Save actor state sub_6F0FB0
}

#endif

TP_THIS_FUNCTION(TRemoveSpell, bool, Actor, MagicItem*);
TP_THIS_FUNCTION(TCharacterConstructor, Actor*, Actor);
TP_THIS_FUNCTION(TCharacterConstructor2, Actor*, Actor, uint8_t aUnk);
TP_THIS_FUNCTION(TCharacterDestructor, Actor*, Actor);
TP_THIS_FUNCTION(TAddInventoryItem, void, Actor, TESBoundObject* apItem, ExtraDataList* apExtraData, int32_t aCount, TESObjectREFR* apOldOwner);
TP_THIS_FUNCTION(TPickUpObject, void*, Actor, TESObjectREFR* apObject, int32_t aCount, bool aUnk1, float aUnk2);
TP_THIS_FUNCTION(TDropObject, void*, Actor, void* apResult, TESBoundObject* apObject, ExtraDataList* apExtraData, int32_t aCount, NiPoint3* apLocation, NiPoint3* apRotation);
TP_THIS_FUNCTION(TSetPosition, char, Actor, NiPoint3& acPosition);
TP_THIS_FUNCTION(TActorProcess, char, Actor, float aValue);

using TGetLocation = TESForm*(TESForm*);
static TGetLocation* FUNC_GetActorLocation;

TCharacterConstructor* RealCharacterConstructor;
TCharacterConstructor2* RealCharacterConstructor2;
TCharacterDestructor* RealCharacterDestructor;

static TRemoveSpell* RealRemoveSpell = nullptr;
static TAddInventoryItem* RealAddInventoryItem = nullptr;
static TPickUpObject* RealPickUpObject = nullptr;
static TDropObject* RealDropObject = nullptr;
static TSetPosition* RealSetPosition = nullptr;
static TActorProcess* RealActorProcess = nullptr;

float Actor::GetSpeed() noexcept
{
    static BSFixedString speedSampledStr("SpeedSampled");
    float speed = 0.f;
    animationGraphHolder.GetVariableFloat(&speedSampledStr, &speed);

    return speed;
}

void Actor::SetSpeed(float aSpeed) noexcept
{
    static BSFixedString speedSampledStr("SpeedSampled");
    animationGraphHolder.SetVariableFloat(&speedSampledStr, aSpeed);
}

TESNPC* Actor::GetLeveledPick() const noexcept
{
    const auto* pExtra = static_cast<ExtraLeveledCreature*>(extraData.GetByType(ExtraDataType::LeveledCreature));
    TESActorBase* pTemplate = pExtra ? pExtra->templateBase : nullptr;
    if (!pTemplate || pTemplate->formType != FormType::Npc || pTemplate->IsTemporary())
        return nullptr;

    return static_cast<TESNPC*>(pTemplate);
}

uint16_t Actor::GetLevel() const noexcept
{
    TP_THIS_FUNCTION(TGetLevel, uint16_t, const Actor);
    POINTER_SKYRIMSE(TGetLevel, s_getLevel, 37334);
    return TiltedPhoques::ThisCall(s_getLevel, this);
}

void Actor::ForcePosition(const NiPoint3& acPosition) noexcept
{
    ScopedReferencesOverride recursionGuard;

    bool updateController = true;
    if (GetExtension()->IsRemote() && currentProcess)
    {
        if (auto* pController = currentProcess->GetCharController())
        {
            // A newly created controller may be positioned before ActorProcess.
            // Both SetPositionImpl and the following velocity reset need a step
            updateController = pController->UpdateStepTiming();
        }
    }

    // With no usable step yet, update the reference/3D now; interpolation will
    // catch the controller up once physics timing becomes available
    SetPosition(acPosition, updateController);
}

void Actor::QueueUpdate() noexcept
{
    auto* pSetting = INISettingCollection::Get()->GetSetting("bUseFaceGenPreprocessedHeads:General");
    const auto originalValue = pSetting->data;
    pSetting->data = 0;

    TP_THIS_FUNCTION(TQueueUpdate, void, Actor, bool);
    POINTER_SKYRIMSE(TQueueUpdate, QueueUpdate, 40255);

    TiltedPhoques::ThisCall(QueueUpdate, this, true);

    pSetting->data = originalValue;
}

GamePtr<Actor> Actor::Create(TESNPC* apBaseForm, const glm::vec3* apArrival) noexcept
{
    auto pActor = New();
    // Prevent saving
    pActor->SetSkipSaveFlag(true);
    pActor->GetExtension()->SetRemote(true);

    const auto pPlayer = static_cast<Actor*>(GetById(0x14));
    auto pCell = pPlayer->parentCell;
    const auto pWorldSpace = pPlayer->GetWorldSpace();

    pActor->SetLevelMod(4);
    pActor->MarkChanged(0x40000000);
    pActor->SetParentCell(pCell);
    pActor->SetObjectReference(apBaseForm);

    // For remote players the caller has checked the live cell/grid and
    // supplied a current pose. Avoid moving a new actor across a loading door.
    NiPoint3 position = apArrival ? NiPoint3(*apArrival) : pPlayer->position;
    auto rotation = pPlayer->rotation;

    if (pCell && !(pCell->cellFlags & 1))
        pCell = nullptr;

    ModManager::Get()->Spawn(position, rotation, pCell, pWorldSpace, pActor);

    pActor->ForcePosition(position);

    pActor->GetMagicCaster(MagicSystem::CastingSource::LEFT_HAND);
    pActor->GetMagicCaster(MagicSystem::CastingSource::RIGHT_HAND);
    pActor->GetMagicCaster(MagicSystem::CastingSource::OTHER);

    pActor->flags &= 0xFFDFFFFF;

    return pActor;
}

GamePtr<Actor> Actor::Spawn(uint32_t aBaseFormId) noexcept
{
    TESNPC* pNpc = Cast<TESNPC>(TESForm::GetById(aBaseFormId));
    return Actor::Create(pNpc);
}

void Actor::SetLevelMod(uint32_t aLevel) noexcept
{
    TP_THIS_FUNCTION(TActorSetLevelMod, void, ExtraDataList, uint32_t);
    POINTER_SKYRIMSE(TActorSetLevelMod, realSetLevelMod, 11806);

    const auto pExtraDataList = &extraData;

    TiltedPhoques::ThisCall(realSetLevelMod, pExtraDataList, aLevel);
}

ActorExtension* Actor::GetExtension() noexcept
{
    if (AsExActor())
    {
        return static_cast<ActorExtension*>(AsExActor());
    }

    if (AsExPlayerCharacter())
    {
        return static_cast<ActorExtension*>(AsExPlayerCharacter());
    }

    return nullptr;
}

ExActor* Actor::AsExActor() noexcept
{
    if (formType == Type && this != PlayerCharacter::Get())
        return static_cast<ExActor*>(this);

    return nullptr;
}

ExPlayerCharacter* Actor::AsExPlayerCharacter() noexcept
{
    if (this == PlayerCharacter::Get())
        return static_cast<ExPlayerCharacter*>(this);

    return nullptr;
}

extern thread_local bool g_forceAnimation;

void Actor::SetWeaponDrawnEx(bool aDraw) noexcept
{
    spdlog::debug("Setting weapon drawn: {:X}:{}, current state: {}", formID, aDraw, actorState.IsWeaponDrawn());

    if (actorState.IsWeaponDrawn() == aDraw)
    {
        actorState.SetWeaponDrawn(!aDraw);

        spdlog::debug("Setting weapon drawn after update: {:X}:{}, current state: {}", formID, aDraw, actorState.IsWeaponDrawn());
    }

    g_forceAnimation = true;
    SetWeaponDrawn(aDraw);
    g_forceAnimation = false;
}

static thread_local bool s_execInitPackage = false;

void Actor::SetPackage(TESPackage* apPackage) noexcept
{
    s_execInitPackage = true;
    PutCreatedPackage(apPackage);
    s_execInitPackage = false;
}

void Actor::SetPlayerRespawnMode(bool aSet) noexcept
{
    SetEssentialEx(aSet);
    // Makes the player go in an unrecoverable bleedout state
    SetNoBleedoutRecovery(aSet);

    if (formID != 0x14)
    {
        // The record of an avatar comes from the other player's save, with every guild and quest they have joined there.
        RemoveFromAllFactions();
        // A stranger is nobody's friend or enemy in this world.
        if (GetExtension()->IsOutsider())
            return;
        // Every player is in these from the start. The last two make those whom a player has calmed spare all players.
        constexpr uint32_t kPlayerFaction = 0xDB1, kMagicAllegiance = 0x9E0C9, kMagicCharm = 0x8F3E8;
        for (const uint32_t id : {kPlayerFaction, kMagicAllegiance, kMagicCharm})
        {
            if (const auto* pFaction = Cast<TESFaction>(TESForm::GetById(id)))
                SetFactionRank(pFaction, id == kPlayerFaction ? 1 : 0);
        }
    }
}

void Actor::SetEssentialEx(bool aSet) noexcept
{
    SetEssential(aSet);
    TESNPC* pBase = Cast<TESNPC>(baseForm);
    if (pBase)
        pBase->actorData.SetEssential(aSet);
}

void Actor::SetNoBleedoutRecovery(bool aSet) noexcept
{
    TP_THIS_FUNCTION(TSetNoBleedoutRecovery, void, Actor, bool);
    POINTER_SKYRIMSE(TSetNoBleedoutRecovery, s_setNoBleedoutRecovery, 38533);
    TiltedPhoques::ThisCall(s_setNoBleedoutRecovery, this, aSet);
}

bool Actor::GetNoBleedoutRecovery() const noexcept
{
    PAPYRUS_FUNCTION(bool, Actor, GetNoBleedoutRecovery);
    return s_pGetNoBleedoutRecovery(this);
}

void Actor::DispelAllSpells(bool aNow) noexcept
{
    magicTarget.DispelAllSpells(aNow);
}

bool Actor::IsInCombat() const noexcept
{
    PAPYRUS_FUNCTION(bool, Actor, IsInCombat);
    return s_pIsInCombat(this);
}

Actor* Actor::GetCombatTarget() const noexcept
{
    PAPYRUS_FUNCTION(Actor*, Actor, GetCombatTarget);
    return s_pGetCombatTarget(this);
}

// TODO: this is a really hacky solution.
// The internal targeting system should be disabled instead.
void Actor::StartCombatEx(Actor* apTarget) noexcept
{
    if (GetCombatTarget() != apTarget)
    {
        StopCombat();
        StartCombat(apTarget);
    }
}

void Actor::SetCombatTargetEx(Actor* apTarget) noexcept
{
    if (pCombatController)
        pCombatController->SetTarget(apTarget);
}

void Actor::StartCombat(Actor* apTarget) noexcept
{
    PAPYRUS_FUNCTION(void, Actor, StartCombat, Actor*);
    s_pStartCombat(this, apTarget);
}

void Actor::StopCombat() noexcept
{
    PAPYRUS_FUNCTION(void, Actor, StopCombat);
    s_pStopCombat(this);
}

bool Actor::RemoveSpell(MagicItem* apSpell) noexcept
{
    if (!apSpell)
    {
        spdlog::error(__FUNCTION__ ": apSpell is null");
        return false;
    }
    // spdlog::info(__FUNCTION__ ": removing: {} from actor: {}", apSpell->formID, formID);
    return TiltedPhoques::ThisCall(RealRemoveSpell, this, apSpell);
}

bool Actor::HasPerk(uint32_t aPerkFormId) const noexcept
{
    return GetPerkRank(aPerkFormId) != 0;
}

uint8_t Actor::GetPerkRank(uint32_t aPerkFormId) const noexcept
{
    BGSPerk* pPerk = Cast<BGSPerk>(TESForm::GetById(aPerkFormId));
    if (!pPerk)
        return 0;

    TP_THIS_FUNCTION(TGetPerkRank, uint8_t, const Actor, BGSPerk*);
    POINTER_SKYRIMSE(TGetPerkRank, getPerkRank, 37698);

    return TiltedPhoques::ThisCall(getPerkRank, this, pPerk);
}

bool TP_MAKE_THISCALL(HookRemoveSpell, Actor, MagicItem* apSpell)
{
    bool result = TiltedPhoques::ThisCall(RealRemoveSpell, apThis, apSpell);
    if (apThis->GetExtension()->IsLocalPlayer() && result)
    {
        //spdlog::info(__FUNCTION__ ": spell: {}, ID: {} from local player", apSpell->GetName() , apSpell->formID);
       RemoveSpellEvent removalEvent;

        removalEvent.TargetId = apThis->formID;
        removalEvent.SpellId = apSpell->formID;
        World::Get().GetRunner().Trigger(removalEvent);
    }

    return result;
}

Actor* TP_MAKE_THISCALL(HookCharacterConstructor, Actor)
{
    TP_EMPTY_HOOK_PLACEHOLDER;

    TiltedPhoques::ThisCall(RealCharacterConstructor, apThis);

    return apThis;
}

Actor* TP_MAKE_THISCALL(HookCharacterConstructor2, Actor, uint8_t aUnk)
{
    TP_EMPTY_HOOK_PLACEHOLDER;

    TiltedPhoques::ThisCall(RealCharacterConstructor2, apThis, aUnk);

    return apThis;
}

Actor* TP_MAKE_THISCALL(HookCharacterDestructor, Actor)
{
    TP_EMPTY_HOOK_PLACEHOLDER;

    auto pExtension = apThis->GetExtension();

    if (pExtension)
    {
        pExtension->~ActorExtension();
    }

    TiltedPhoques::ThisCall(RealCharacterDestructor, apThis);

    return apThis;
}

GamePtr<Actor> Actor::New() noexcept
{
    auto* const pActor = Memory::Allocate<Actor>();

    TiltedPhoques::ThisCall(RealCharacterConstructor, pActor);

    return {pActor};
}

void Actor::InterruptCast(bool abRefund) noexcept
{
    TP_THIS_FUNCTION(TInterruptCast, void, Actor, bool abRefund);

    POINTER_SKYRIMSE(TInterruptCast, s_interruptCast, 38757);

    TiltedPhoques::ThisCall(s_interruptCast, this, abRefund);
}

TESForm* Actor::GetEquippedWeapon(uint32_t aSlotId) const noexcept
{
    if (currentProcess && currentProcess->middleProcess)
    {
        auto pMiddleProcess = currentProcess->middleProcess;

        if (aSlotId == 0 && pMiddleProcess->leftEquippedObject)
            return pMiddleProcess->leftEquippedObject->pObject;

        else if (aSlotId == 1 && pMiddleProcess->rightEquippedObject)
            return pMiddleProcess->rightEquippedObject->pObject;
    }

    return nullptr;
}

TESForm* Actor::GetEquippedAmmo() const noexcept
{
    if (currentProcess && currentProcess->middleProcess && currentProcess->middleProcess->ammoEquippedObject)
    {
        // TODO: rtti cast to check if is ammo object? or actually, just call AIProcess::GetCurrentAmmo()
        return currentProcess->middleProcess->ammoEquippedObject->pObject;
    }

    return nullptr;
}

// Get owner of a summon or raised corpse
Actor* Actor::GetCommandingActor() const noexcept
{
    if (currentProcess && currentProcess->middleProcess && currentProcess->middleProcess->commandingActor)
    {
        auto handle = currentProcess->middleProcess->commandingActor.handle;
        auto* pOwner = Cast<Actor>(TESObjectREFR::GetByHandle(handle.iBits));
        return pOwner;
    }

    return nullptr;
}

// Get owner of a summon or raised corpse
void Actor::SetCommandingActor(BSPointerHandle<TESObjectREFR> aCommandingActor) noexcept
{
    if (currentProcess && currentProcess->middleProcess)
    {
        currentProcess->middleProcess->commandingActor = aCommandingActor;
        flags2 |= ActorFlags::IS_COMMANDED_ACTOR;
    }
}

bool Actor::IsPlayerSummon() const noexcept
{
    Actor* pCommandingActor = GetCommandingActor();
    return pCommandingActor && (pCommandingActor->formID == 0x14 || pCommandingActor->GetExtension()->IsPlayer());
}

TESForm* Actor::GetCurrentLocation()
{
    // we use the safe function which also
    // checks the form type
    return FUNC_GetActorLocation(this);
}

// A dragon in this faction has no soul to give. No script of the game puts one there after its creation.
constexpr uint32_t kNoDragonAbsorb = 0x7A0DF;

Factions Actor::GetFactions() const noexcept
{
    Factions result;

    auto& modSystem = World::Get().GetModSystem();

    auto* pNpc = Cast<TESNPC>(baseForm);
    if (pNpc)
    {
        auto& factions = pNpc->actorData.factions;

        for (auto i = 0u; i < factions.length; ++i)
        {
            Faction faction;

            if (!factions[i].faction || !modSystem.GetServerModId(factions[i].faction->formID, faction.Id))
                continue;
            faction.Rank = factions[i].rank;

            result.NpcFactions.push_back(faction);
        }
    }

    auto* pChanges = Cast<ExtraFactionChanges>(extraData.GetByType(ExtraDataType::Faction));
    if (pChanges)
    {
        for (auto i = 0u; i < pChanges->entries.length; ++i)
        {
            Faction faction;

            if (!pChanges->entries[i].faction || !modSystem.GetServerModId(pChanges->entries[i].faction->formID, faction.Id))
                continue;
            // Every player's game settles that for itself, see WithholdEarlySoul and StoryService::Disown.
            constexpr uint32_t kUnquestionedBody = 0x38C72;
            if (pChanges->entries[i].faction->formID == kNoDragonAbsorb || pChanges->entries[i].faction->formID == kUnquestionedBody)
                continue;
            faction.Rank = pChanges->entries[i].rank;

            result.ExtraFactions.push_back(faction);
        }
    }

    return result;
}

ActorValues Actor::GetEssentialActorValues() const noexcept
{
    ActorValues actorValues;

    int essentialValues[] = {ActorValueInfo::kHealth, ActorValueInfo::kStamina, ActorValueInfo::kMagicka};
    for (auto i : essentialValues)
    {
        float value = actorValueOwner.GetValue(i);
        actorValues.ActorValuesList.insert({i, value});
        float maxValue = actorValueOwner.GetPermanentValue(i);
        actorValues.ActorMaxValuesList.insert({i, maxValue});
    }

    return actorValues;
}

float Actor::GetActorValue(uint32_t aId) const noexcept
{
    return actorValueOwner.GetValue(aId);
}

float Actor::GetActorPermanentValue(uint32_t aId) const noexcept
{
    return actorValueOwner.GetPermanentValue(aId);
}

void Actor::SetActorValue(uint32_t aId, float aValue) noexcept
{
    actorValueOwner.SetValue(aId, aValue);
}

void Actor::ForceActorValue(ActorValueOwner::ForceMode aMode, uint32_t aId, float aValue) noexcept
{
    float initialValue = aMode == ActorValueOwner::ForceMode::PERMANENT 
                         ? GetActorPermanentValue(aId)
                         : GetActorValue(aId);

    if (aValue == initialValue)
        return;

    actorValueOwner.ForceCurrent(aMode, aId, aValue - initialValue);
}

float Actor::FromOwner(uint32_t aId, float aValue) const noexcept
{
    if (!Gardner::Vital(aId))
        return aValue;
    const float ownersMost = const_cast<Actor*>(this)->GetExtension()->OwnersMost[aId - Gardner::kHealth];
    return Gardner::OwnShare(aValue, GetActorPermanentValue(aId), ownersMost);
}

// The save keeps every maximum that is written into one of its NPCs. A companion would stay as weak or as strong as in the
// game of the partner who ran them. Only a body that this session made takes the number over.
void Actor::SetOwnersMost(uint32_t aId, float aValue) noexcept
{
    if (GetExtension()->IsReplica())
        ForceActorValue(ActorValueOwner::ForceMode::PERMANENT, aId, aValue);
    else if (Gardner::Vital(aId))
        GetExtension()->OwnersMost[aId - Gardner::kHealth] = aValue;
}

Inventory Actor::GetActorInventory() const noexcept
{
    Inventory inventory = GetInventory();

    inventory.CurrentMagicEquipment = GetMagicEquipment();
    if ((magicItems[0] && !inventory.CurrentMagicEquipment.LeftHandSpell) ||
        (magicItems[1] && !inventory.CurrentMagicEquipment.RightHandSpell) ||
        (equippedShout && !inventory.CurrentMagicEquipment.Shout))
        // An unmapped spell does not make the actor's ordinary armor or
        // loot ambiguous. Forbid a full roll replacement on this snapshot.
        inventory.Partial = true;
    return inventory;
}

MagicEquipment Actor::GetMagicEquipment() const noexcept
{
    MagicEquipment equipment;

    auto& modSystem = World::Get().GetModSystem();

    uint32_t mainId = magicItems[0] ? magicItems[0]->formID : 0;
    modSystem.GetServerModId(mainId, equipment.LeftHandSpell);

    uint32_t secondaryId = magicItems[1] ? magicItems[1]->formID : 0;
    modSystem.GetServerModId(secondaryId, equipment.RightHandSpell);

    uint32_t shoutId = equippedShout ? equippedShout->formID : 0;
    modSystem.GetServerModId(shoutId, equipment.Shout);

    return equipment;
}

namespace
{
// The extra data that marks an item as worn, or as the second of two equal weapons in the left hand
ExtraDataList* FindWorn(const Actor& acActor, const TESForm* apItem, bool aLeft) noexcept
{
    const auto* pChanges = acActor.GetContainerChanges();
    if (!pChanges || !pChanges->entries)
        return nullptr;
    for (auto* pEntry : *pChanges->entries)
    {
        if (!pEntry || pEntry->form != apItem || !pEntry->dataList)
            continue;
        for (auto* pList : *pEntry->dataList)
            if (pList && pList->Contains(aLeft ? ExtraDataType::WornLeft : ExtraDataType::Worn))
                return pList;
    }
    return nullptr;
}
}

Inventory Actor::GetEquipment() const noexcept
{
    if (formID != 0x14)
    {
        auto gear = Gardner::CommonStacks(GetActorInventory());
        gear.RemoveByFilter([](const auto& entry) { return !entry.IsWorn(); });
        return gear;
    }

    auto& mods = World::Get().GetModSystem();
    const auto name = [&mods](const TESForm* apForm)
    {
        GameId id;
        return apForm && mods.GetServerModId(apForm->formID, id) && Gardner::StaticItem(id) ? id : GameId{};
    };
    // Something that was made in this game alone has no name for the others. Carrying it must not hide the rest.
    auto gear = GetInventory([&name](TESForm& aForm) { return aForm.formType == FormType::Armor && name(&aForm); });
    if (gear.LocalOnly && gear.Entries.empty())
        return gear;
    // A wrong count somewhere in the bag says nothing about what is worn.
    gear.LocalOnly = false;

    // Read the actual hands. Bound weapons can bypass ordinary bag changes,
    // and the summoning spell can remain cached in the same hand.
    const auto* pRight = GetEquippedWeapon(1);
    const auto* pLeft = GetEquippedWeapon(0);
    const auto spell = [&](const TESForm* apHeld, uint32_t aHand)
    {
        // One that needs both hands may be remembered for a single one.
        if (!apHeld || apHeld == magicItems[0] || apHeld == magicItems[1])
            return name(apHeld ? apHeld : magicItems[aHand]);
        return GameId{};
    };
    gear.CurrentMagicEquipment.RightHandSpell = spell(pRight, 1);
    gear.CurrentMagicEquipment.LeftHandSpell = spell(pLeft, 0);
    // A power sits in the same slot as a shout. It has no look, and an avatar can't be given it like a shout.
    if (Cast<TESShout>(equippedShout))
        gear.CurrentMagicEquipment.Shout = name(equippedShout);

    const auto add = [&](const TESForm* apForm, FormType aKind, bool aRight, bool aLeft)
    {
        const auto id = name(apForm);
        if (!id || apForm->formType != aKind)
            return;
        auto& entry = gear.Entries.emplace_back();
        entry.BaseId = id;
        entry.Count = 1;
        entry.ExtraWorn = aRight;
        entry.ExtraWornLeft = aLeft;
    };
    // The game keeps a two-handed weapon in both hands, but in the bag it is never the one of the left hand.
    const bool both = pRight && pRight == pLeft && !FindWorn(*this, pLeft, true);
    add(pRight, FormType::Weapon, true, both);
    if (!both)
        add(pLeft, FormType::Weapon, false, true);
    add(GetEquippedAmmo(), FormType::Ammo, true, false);
    return Gardner::DisplayEquipment(gear);
}

std::vector<Gardner::GearPiece> Actor::GetShownGear() const noexcept
{
    using Gardner::GearPlace;

    std::vector<Gardner::GearPiece> gear;
    const auto* pChanges = GetContainerChanges();
    if (pChanges && pChanges->entries)
        for (const auto* pEntry : *pChanges->entries)
            if (pEntry && pEntry->form && pEntry->form->formType == FormType::Armor &&
                (FindWorn(*this, pEntry->form, false) || FindWorn(*this, pEntry->form, true)))
                gear.push_back({pEntry->form->formID, GearPlace::Body});

    // Only the hands tell which weapon or spell is seen. A shield was found with the armor.
    const auto add = [&gear](const TESForm* apForm, GearPlace aPlace)
    {
        if (apForm && (apForm->formType == FormType::Weapon || Cast<SpellItem>(apForm)))
            gear.push_back({apForm->formID, aPlace});
    };
    // Like in GetEquipment, a hand that holds nothing may still have a chosen spell.
    const auto hand = [this](uint32_t aHand) -> const TESForm*
    {
        const auto* pHeld = GetEquippedWeapon(aHand);
        return pHeld ? pHeld : magicItems[aHand];
    };
    const auto* pRight = hand(1);
    const auto* pLeft = hand(0);
    const bool both = pRight && pRight == pLeft && pRight->formType == FormType::Weapon && !FindWorn(*this, pLeft, true);
    add(pRight, both ? GearPlace::BothHands : GearPlace::RightHand);
    if (!both)
        add(pLeft, GearPlace::LeftHand);
    if (const auto* pAmmo = GetEquippedAmmo(); pAmmo && pAmmo->formType == FormType::Ammo)
        gear.push_back({pAmmo->formID, GearPlace::Quiver});
    return gear;
}

int32_t Actor::GetGoldAmount() const noexcept
{
    TP_THIS_FUNCTION(TGetGoldAmount, int32_t, const Actor);
    POINTER_SKYRIMSE(TGetGoldAmount, s_getGoldAmount, 37527);
    return TiltedPhoques::ThisCall(s_getGoldAmount, this);
}

bool Actor::SetActorInventory(const Inventory& acInventory, const bool aKeepArms) noexcept
{
    if (formID == 0x14 || this == PlayerCharacter::Get() || !IsTemporary() || !GetExtension()->IsRemote() ||
        !Gardner::ShareableInventory(acInventory))
        return false;
    if (GetExtension()->IsRemotePlayer() && acInventory != Gardner::DisplayEquipment(acInventory))
        return false;

    auto& modSystem = World::Get().GetModSystem();
    const auto& magic = acInventory.CurrentMagicEquipment;
    const auto resolve = [&modSystem](const GameId& acId) -> TESForm*
    {
        const uint32_t id = modSystem.GetGameId(acId);
        return id ? TESForm::GetById(id) : nullptr;
    };
    // Whatever is in the voice slot must not decide about armor and weapons.
    if ((magic.LeftHandSpell && !Cast<SpellItem>(resolve(magic.LeftHandSpell))) ||
        (magic.RightHandSpell && !Cast<SpellItem>(resolve(magic.RightHandSpell))))
        return false;

    if (GetExtension()->IsRemotePlayer())
        SetMagicEquipment(magic);
    if (!SetInventory(acInventory, aKeepArms))
        return false;
    if (!GetExtension()->IsRemotePlayer())
        SetMagicEquipment(magic);
    return true;
}

void Actor::SetMagicEquipment(const MagicEquipment& acEquipment) noexcept
{
    if (formID == 0x14 || this == PlayerCharacter::Get() || !GetExtension()->IsRemote())
        return;
    auto* pEquipManager = EquipManager::Get();
    auto& modSystem = World::Get().GetModSystem();

    if (!acEquipment.LeftHandSpell && magicItems[0])
        pEquipManager->UnEquipSpell(this, magicItems[0], 0);
    if (!acEquipment.RightHandSpell && magicItems[1])
        pEquipManager->UnEquipSpell(this, magicItems[1], 1);
    // An avatar keeps the last shout of its player, which nobody can see either.
    if (!acEquipment.Shout && equippedShout && !GetExtension()->IsRemotePlayer())
        pEquipManager->UnEquipShout(this, equippedShout);

    if (acEquipment.LeftHandSpell)
    {
        uint32_t mainHandWeaponId = modSystem.GetGameId(acEquipment.LeftHandSpell);
        spdlog::debug("Setting left hand spell: {:X}", mainHandWeaponId);
        pEquipManager->EquipSpell(this, TESForm::GetById(mainHandWeaponId), 0);
    }

    if (acEquipment.RightHandSpell)
    {
        uint32_t secondaryHandWeaponId = modSystem.GetGameId(acEquipment.RightHandSpell);
        spdlog::debug("Setting right hand spell: {:X}", secondaryHandWeaponId);
        pEquipManager->EquipSpell(this, TESForm::GetById(secondaryHandWeaponId), 1);
    }

    if (acEquipment.Shout)
    {
        uint32_t shoutId = modSystem.GetGameId(acEquipment.Shout);
        spdlog::debug("Setting shout: {:X}", shoutId);
        if (auto* pShout = Cast<TESShout>(TESForm::GetById(shoutId)))
            pEquipManager->EquipShout(this, pShout);
    }
}

void Actor::PutOn(const Gardner::GearPiece& acPiece) noexcept
{
    if (formID == 0x14 || this == PlayerCharacter::Get() || !IsTemporary() || !GetExtension()->IsRemotePlayer())
        return;
    auto* pManager = EquipManager::Get();
    auto* pItem = Cast<TESBoundObject>(TESForm::GetById(acPiece.Form));
    if (!pManager || !pItem)
        return;
    const bool left = acPiece.Place == Gardner::GearPlace::LeftHand;
    if (Cast<SpellItem>(pItem))
    {
        pManager->EquipSpell(this, pItem, left ? 0 : 1);
        return;
    }

    ScopedInventoryOverride inventory;
    // A plain copy that nothing wears yet. The game would show a single weapon in both hands if it was given to the other one too.
    const auto held = GetInventory([pItem](TESForm& aForm) { return &aForm == pItem; });
    if (std::all_of(held.Entries.begin(), held.Entries.end(), [](const auto& acEntry) { return acEntry.ContainsExtraData(); }))
        AddObjectToContainer(pItem, nullptr, 1, nullptr);
    auto* pSlot = left ? DefaultObjectManager::Get().leftEquipSlot : DefaultObjectManager::Get().rightEquipSlot;
    pManager->Equip(this, pItem, nullptr, 1, pItem->formType == FormType::Weapon ? pSlot : nullptr, false, true, false, true);
}

void Actor::TakeOff(const Gardner::GearPiece& acPiece) noexcept
{
    if (formID == 0x14 || this == PlayerCharacter::Get() || !IsTemporary() || !GetExtension()->IsRemotePlayer())
        return;
    auto* pManager = EquipManager::Get();
    auto* pItem = Cast<TESBoundObject>(TESForm::GetById(acPiece.Form));
    if (!pManager || !pItem)
        return;
    const bool left = acPiece.Place == Gardner::GearPlace::LeftHand;
    if (Cast<SpellItem>(pItem))
    {
        pManager->UnEquipSpell(this, pItem, left ? 0 : 1);
        return;
    }

    ScopedInventoryOverride inventory;
    if (auto* pWorn = FindWorn(*this, pItem, left))
    {
        // Arrows are worn as a whole stack.
        Inventory::Entry worn{};
        worn.Count = 1;
        GetItemFromExtraData(worn, pWorn);
        RemoveItem(pItem, std::max(worn.Count, 1), ITEM_REMOVE_REASON::kRemove, pWorn, nullptr);
        return;
    }
    // Something in a hand without a mark in the bag, as a bound weapon can be
    auto* pSlot = left ? DefaultObjectManager::Get().leftEquipSlot : DefaultObjectManager::Get().rightEquipSlot;
    pManager->UnEquip(this, pItem, nullptr, 1, pItem->formType == FormType::Weapon ? pSlot : nullptr, false, true, false, true, nullptr);
}

void Actor::SetActorValues(const ActorValues& acActorValues) noexcept
{
    static_assert(Gardner::ActorValuePolicy::Count == ActorValueInfo::kActorValueCount);
    if (!acActorValues.Valid())
        return;
    for (auto& value : acActorValues.ActorMaxValuesList)
        if (!Gardner::LocalDisposition(value.first) && value.first != ActorValueInfo::kDragonSouls)
            SetOwnersMost(value.first, value.second);

    for (auto& value : acActorValues.ActorValuesList)
    {
        if (Gardner::LocalDisposition(value.first) || value.first == ActorValueInfo::kDragonSouls ||
            (!GetExtension()->IsReplica() && !Gardner::Vital(value.first)))
            continue;
        // Zero is not a death event. A snapshot may arrive ahead of the owner
        // confirmation and the engine must still run its real death transition.
        if (value.first == ActorValueInfo::kHealth && GetExtension()->IsRemote() &&
            (value.second <= 0.f || IsDead()))
            continue;
        ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, value.first, FromOwner(value.first, value.second));
    }
}

void Actor::SetFactions(const Factions& acFactions) noexcept
{
    // Keep placed NPCs' local history and a player replica's cooperative
    // faction intact. Only temporary non-player replicas import factions.
    if (this == PlayerCharacter::Get() || formID == 0x14 || !IsTemporary() || !GetExtension()->IsRemote() ||
        GetExtension()->IsPlayer())
        return;
    // The memberships of somebody with a name are part of their record. The real one in this save has the same record.
    if (const auto* pNpc = Cast<TESNPC>(baseForm); pNpc && !pNpc->IsTemporary() && pNpc->actorData.IsUnique())
        return;

    auto& modSystem = World::Get().GetModSystem();

    const auto resolvable = [&](const Faction& faction)
    {
        const auto id = modSystem.GetGameId(faction.Id);
        return id && Cast<TESFaction>(GetById(id));
    };
    if ((acFactions.NpcFactions.empty() && acFactions.ExtraFactions.empty()) ||
        !std::all_of(acFactions.NpcFactions.begin(), acFactions.NpcFactions.end(), resolvable) ||
        !std::all_of(acFactions.ExtraFactions.begin(), acFactions.ExtraFactions.end(), resolvable))
        return;
    RemoveFromAllFactions();

    for (auto& entry : acFactions.NpcFactions)
    {
        auto pForm = GetById(modSystem.GetGameId(entry.Id));
        auto pFaction = Cast<TESFaction>(pForm);
        if (pFaction)
        {
            SetFactionRank(pFaction, entry.Rank);
        }
    }

    for (auto& entry : acFactions.ExtraFactions)
    {
        auto pForm = GetById(modSystem.GetGameId(entry.Id));
        auto pFaction = Cast<TESFaction>(pForm);
        if (pFaction)
        {
            SetFactionRank(pFaction, entry.Rank);
        }
    }

    // The owner's list knows nothing of what this game settled for its own player.
    if (IsDead())
        WithholdEarlySoul();
}

void Actor::SetFactionRank(const TESFaction* apFaction, int8_t aRank) noexcept
{
    TP_THIS_FUNCTION(TSetFactionRankInternal, void, Actor, const TESFaction*, int8_t);

    POINTER_SKYRIMSE(TSetFactionRankInternal, s_setFactionRankInternal, 37677);

    TiltedPhoques::ThisCall(s_setFactionRankInternal, this, apFaction, aRank);
}

void Actor::SetPlayerTeammate(bool aSet) noexcept
{
    TP_THIS_FUNCTION(TSetPlayerTeammate, void, Actor, bool aSet, bool abCanDoFavor);
    POINTER_SKYRIMSE(TSetPlayerTeammate, setPlayerTeammate, 37717);
    return TiltedPhoques::ThisCall(setPlayerTeammate, this, aSet, true);
}

void Actor::UnEquipAll() noexcept
{
    EquipManager::Get()->UnequipAll(this);

    // Taken from skyrim's code shouts can be two form types apparently
    if (equippedShout && ((int)equippedShout->formType - 41) <= 1)
    {
        EquipManager::Get()->UnEquipShout(this, equippedShout);
        equippedShout = nullptr;
    }
}

// The script of a dead dragon gives its soul to this game's player as soon as they come near, whoever killed it. While Dragon
// Rising is running, that soul also sets its stage 90, as if the dragon at the watchtower had fallen. In a game alone no other
// dragon comes first, but a partner can bring one along. The quest takes away all souls gathered before that stage, so nobody
// loses one here.
void Actor::WithholdEarlySoul() noexcept
{
    constexpr uint32_t kDragonRising = 0x2610C, kItsDragon = 24, kDragonRace = 0x12E82;
    constexpr uint16_t kFirstSoul = 90;

    // A copy that arrives dead has never moved, so only its race tells what it is.
    if (!(IsDragon() || (race && race->formID == kDragonRace)) || !World::Get().GetTransport().IsOnline())
        return;
    auto* pQuest = Cast<TESQuest>(TESForm::GetById(kDragonRising));
    const auto* pFaction = Cast<TESFaction>(TESForm::GetById(kNoDragonAbsorb));
    if (!pQuest || !pFaction || !pQuest->IsRunning() || pQuest->currentStage >= kFirstSoul || pQuest->IsStageDone(kFirstSoul))
        return;
    // Without the soul of its own dragon the quest never ends. When in doubt, this may be that one.
    const auto* pOwn = pQuest->GetAliasedRef(kItsDragon);
    if (!pOwn || pOwn == this)
        return;
    SetFactionRank(pFaction, 0);
    spdlog::info("Dragon {:X} keeps its soul, Dragon Rising waits for its own at stage {}", formID, pQuest->currentStage);
}

void Actor::RemoveFromAllFactions() noexcept
{
    PAPYRUS_FUNCTION(void, Actor, RemoveFromAllFactions);

    s_pRemoveFromAllFactions(this);
}

TP_THIS_FUNCTION(TInitiateMountPackage, bool, Actor, Actor* apMount);
static TInitiateMountPackage* RealInitiateMountPackage = nullptr;

bool Actor::InitiateMountPackage(Actor* apMount) noexcept
{
    return TiltedPhoques::ThisCall(RealInitiateMountPackage, this, apMount);
}

void Actor::GenerateMagicCasters() noexcept
{
    using CS = MagicSystem::CastingSource;

    for (int i = 0; i < 4; i++)
    {
        if (casters[i] == nullptr)
            casters[i] = Cast<ActorMagicCaster>(GetMagicCaster(static_cast<CS>(i)));
    }
}

bool Actor::IsDead() const noexcept
{
    PAPYRUS_FUNCTION(bool, Actor, IsDead);

    return s_pIsDead(this);
}

// A quest can make somebody invulnerable or a ghost for a while. No blow hurts them in this save then.
bool Actor::IsUntouchable() const noexcept
{
    using ActorBase = TESNPC;

    PAPYRUS_FUNCTION(bool, Actor, IsGhost);
    PAPYRUS_FUNCTION(bool, ActorBase, IsInvulnerable);

    const auto* pBase = Cast<TESNPC>(baseForm);
    return s_pIsGhost(this) || (pBase && s_pIsInvulnerable(pBase));
}

bool Actor::IsDragon() const noexcept
{
    const ActorExtension* pExtension = const_cast<Actor*>(this)->GetExtension();
    return BehaviorVar::IsDragon(pExtension->GraphDescriptorHash);
}

void Actor::Kill(Actor* apKiller) noexcept
{
    // Never kill players
    ActorExtension* pExtension = GetExtension();
    if (pExtension->IsPlayer())
        return;

    // Whoever is protected in their own game dies all the same once a partner's game says so. The record is only theirs.
    if (pExtension->IsStandIn() && baseForm && baseForm->IsTemporary())
        SetEssentialEx(false);

    // TODO: the other args are kind of bogus of course
    pExtension->SetRemoteCorpse(true);
    KillImpl(apKiller, 100.f, true, true);

    // Papyrus kill will not go through if it is queued by a kill move
    /*
    PAPYRUS_FUNCTION(void, Actor, Kill, void*);
    s_pKill(this, NULL);
    */
}

void Actor::Reset() noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(void, ObjectReference, Reset, int, TESObjectREFR*);

    s_pReset(this, 0, nullptr);
}

bool Actor::PlayIdle(TESIdleForm* apIdle) noexcept
{
    PAPYRUS_FUNCTION(bool, Actor, PlayIdle, TESIdleForm*);
    return s_pPlayIdle(this, apIdle);
}

void Actor::Respawn() noexcept
{
    GetExtension()->SetRemoteCorpse(false);
    Resurrect(false);
    Reset();
}

bool Actor::IsVampireLord() const noexcept
{
    return race && race->formID == 0x200283A;
}

extern thread_local bool g_forceAnimation;

void Actor::FixVampireLordModel() noexcept
{
    TESBoundObject* pLordArmor = Cast<TESBoundObject>(TESForm::GetById(VampireLordArmor));
    if (!pLordArmor)
        return;

    {
        ScopedInventoryOverride _;
        AddObjectToContainer(pLordArmor, nullptr, 1, nullptr);
    }

    EquipManager::Get()->Equip(this, pLordArmor, nullptr, 1, nullptr, false, true, false, false);

    g_forceAnimation = true;

    BSFixedString str("isLevitating");
    uint32_t isLevitating = GetAnimationVariableInt(&str);
    spdlog::critical("isLevitating {}", isLevitating);

    // By default, a loaded vampire lord is not levitating.
    if (isLevitating)
    {
        BSFixedString levitation("LevitationToggle");
        SendAnimationEvent(&levitation);
    }

    // TODO: weapon draw code does not seem to take care of this
    //BSFixedString weapEquip("WeapEquip");
    //SendAnimationEvent(&weapEquip);

    g_forceAnimation = false;
}

static double Milliseconds() noexcept
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The interior or the land in which somebody is
static uint32_t SpaceOf(const TESObjectCELL* apCell, const TESWorldSpace* apLand) noexcept
{
    const TESForm* pSpace = apLand ? static_cast<const TESForm*>(apLand) : apCell && apCell->worldspace ? static_cast<const TESForm*>(apCell->worldspace) : apCell;
    return pSpace ? pSpace->formID : 0;
}

char TP_MAKE_THISCALL(HookSetPosition, Actor, NiPoint3& aPosition)
{
    const auto pExtension = apThis ? apThis->GetExtension() : nullptr;
    // Give the native body control during collapse and recovery as well as death.
    if (pExtension && (pExtension->IsRemoteCorpse() || (pExtension->IsRemote() && !pExtension->IsPlayer() &&
        apThis->actorState.IsBleedingOut())))
        return TiltedPhoques::ThisCall(RealSetPosition, apThis, aPosition);
    const auto bIsRemote = pExtension && pExtension->IsRemote();

    if (bIsRemote && !ScopedReferencesOverride::IsOverriden())
    {
        if (!pExtension->IsPlayer())
            pExtension->MoveQueue.Note(apThis->position.x, apThis->position.y, apThis->position.z, 0, aPosition.x, aPosition.y, aPosition.z, 0, Milliseconds());
        return 1;
    }

    // Don't interfere with non actor references, or the player, or if we are calling our self
    if (apThis->formType != Actor::Type || apThis == PlayerCharacter::Get() || ScopedReferencesOverride::IsOverriden())
        return TiltedPhoques::ThisCall(RealSetPosition, apThis, aPosition);

    ScopedReferencesOverride recursionGuard;

    // It just works TM
    apThis->SetPosition(aPosition, false);

    return 1;
}

TP_THIS_FUNCTION(TForceState, void, Actor, const NiPoint3&, float, float, TESObjectCELL*, TESWorldSpace*, bool);
static TForceState* RealForceState = nullptr;

void TP_MAKE_THISCALL(HookForceState, Actor, const NiPoint3& acPosition, float aX, float aZ, TESObjectCELL* apCell, TESWorldSpace* apWorldSpace, bool aUnkBool)
{
    /*const auto pNpc = Cast<TESNPC>(apThis->baseForm);
    if (pNpc)
    {
        spdlog::info("For TESNPC: {}, spawn at {} {} {}", pNpc->fullName.value, apPosition->m_x, apPosition->m_y,
                     apPosition->m_z);
    }*/

    // if (apThis != PlayerCharacter::Get())
    //     return;

    // See HookSetPosition. Only this one tells which place it is.
    if (auto* pExtension = apThis ? apThis->GetExtension() : nullptr;
        pExtension && pExtension->IsRemote() && !pExtension->IsPlayer() && !pExtension->IsRemoteCorpse() && !ScopedReferencesOverride::IsOverriden())
        pExtension->MoveQueue.Note(apThis->position.x, apThis->position.y, apThis->position.z, SpaceOf(apThis->parentCell, nullptr),
                                   acPosition.x, acPosition.y, acPosition.z, SpaceOf(apCell, apWorldSpace), Milliseconds());

    return TiltedPhoques::ThisCall(RealForceState, apThis, acPosition, aX, aZ, apCell, apWorldSpace, aUnkBool);
}

TP_THIS_FUNCTION(TSpawnActorInWorld, bool, Actor);
static TSpawnActorInWorld* RealSpawnActorInWorld = nullptr;

// While each game has its own of somebody whom a quest is leading, a step of the partner's can turn the enemies here on this one
// as well. They may wound them. The last blow or flame would end the quest here because of a fight that this save has not begun.
static bool SparesGuide(Actor* apTarget, Actor* apHitter) noexcept
{
    const auto* pTarget = apTarget->GetExtension();
    return pTarget->IsLocal() && pTarget->IsPrivate() && pTarget->IsOfStory() && apHitter && apHitter->GetExtension()->IsRemote() &&
           !apHitter->GetExtension()->IsPlayer();
}

// TODO: this isn't SpawnActorInWorld, this is TESObjectREFR::UpdateReference3D()
bool TP_MAKE_THISCALL(HookSpawnActorInWorld, Actor)
{
    const auto* pNpc = Cast<TESNPC>(apThis->baseForm);
    if (pNpc)
    {
        spdlog::info("Spawn Actor: {:X}, and NPC {}", apThis->formID, pNpc->fullName.value);
    }

    return TiltedPhoques::ThisCall(RealSpawnActorInWorld, apThis);
}

TP_THIS_FUNCTION(TDamageActor, bool, Actor, float aDamage, Actor* apHitter, bool aKillMove);
static TDamageActor* RealDamageActor = nullptr;

bool TP_MAKE_THISCALL(HookDamageActor, Actor, float aDamage, Actor* apHitter, bool aKillMove)
{
    if (apHitter)
        World::Get().GetRunner().Trigger(HitEvent(apHitter->formID, apThis->formID));

    float realDamage = GameplayFormulas::CalculateRealDamage(apThis, aDamage, aKillMove);

    float currentHealth = apThis->GetActorValue(ActorValueInfo::kHealth);
    // A copy with a maximum of its own loses the same share as the one in the owner's game.
    bool wouldKill = (currentHealth - apThis->FromOwner(ActorValueInfo::kHealth, realDamage)) <= 0.f;

    const auto* pExHittee = apThis->GetExtension();
    if (pExHittee->IsLocalPlayer())
    {
        if (!World::Get().GetServerSettings().PvpEnabled)
        {
            if (apHitter && apHitter->GetExtension()->IsRemotePlayer())
                return false;
            if (apHitter && apHitter->GetExtension()->IsRemote())
                if (auto* pCaster = apHitter->GetCommandingActor(); pCaster && pCaster->GetExtension()->IsRemotePlayer())
                    return false;
        }

        // The engine turns such a blow down by itself, so nobody else may hear of it.
        if (!apThis->IsUntouchable())
            World::Get().GetRunner().Trigger(HealthChangeEvent(apThis->formID, -realDamage));
        return TiltedPhoques::ThisCall(RealDamageActor, apThis, aDamage, apHitter, aKillMove);
    }
    else if (pExHittee->IsRemotePlayer())
    {
        return wouldKill;
    }
    // The server turns down every wound of a partner's companion beside this save's own one, so none may show here either.
    else if (pExHittee->IsHeldBack() || pExHittee->IsBeside() || (apHitter && pExHittee->KeepsApart(*apHitter->GetExtension())))
    {
        return false;
    }
    else if ((wouldKill || aKillMove) && (pExHittee->IsLent() || SparesGuide(apThis, apHitter)))
    {
        return false;
    }

    if (!apHitter && pExHittee->Lands())
        return false;

    // A partner's avatar deals no damage here, so the engine never hears of its blow either.
    if (apThis->IsUntouchable())
        return pExHittee->IsLocal() && !(apHitter && apHitter->GetExtension()->IsRemotePlayer()) &&
               TiltedPhoques::ThisCall(RealDamageActor, apThis, aDamage, apHitter, aKillMove);

    if (apHitter)
    {
        const auto* pExHitter = apHitter->GetExtension();
        if (pExHitter->IsLocalPlayer())
        {
            World::Get().GetRunner().Trigger(HealthChangeEvent(apThis->formID, -realDamage, true));
            // On a guest, a predicted kill or killmove races the owner's
            // decision. Leave the living replica in place for the confirmation.
            if (pExHittee->IsRemote() && (wouldKill || aKillMove))
                return false;
            return TiltedPhoques::ThisCall(RealDamageActor, apThis, apThis->FromOwner(ActorValueInfo::kHealth, aDamage), apHitter, aKillMove);
        }
        if (pExHitter->IsRemotePlayer())
        {
            return wouldKill;
        }
    }

    if (pExHittee->IsLocal())
    {
        World::Get().GetRunner().Trigger(HealthChangeEvent(apThis->formID, -realDamage));
        return TiltedPhoques::ThisCall(RealDamageActor, apThis, aDamage, apHitter, aKillMove);
    }
    else
    {
        return wouldKill;
    }
}

TP_THIS_FUNCTION(TApplyActorEffect, void, ActiveEffect, Actor* apTarget, float aEffectValue, unsigned int unk1);
static TApplyActorEffect* RealApplyActorEffect = nullptr;

void TP_MAKE_THISCALL(HookApplyActorEffect, ActiveEffect, Actor* apTarget, float aEffectValue, unsigned int unk1)
{
    const auto* pValueModEffect = Cast<ValueModifierEffect>(apThis);

    if (pValueModEffect)
    {
        if (pValueModEffect->actorValueIndex == ActorValueInfo::kHealth && aEffectValue < 0.0f && apTarget &&
            (apTarget->GetExtension()->IsHeldBack() || apTarget->GetExtension()->IsBeside()))
            return;
        if (pValueModEffect->actorValueIndex == ActorValueInfo::kHealth && aEffectValue < 0.0f && apTarget && apTarget->GetExtension()->IsLent() &&
            apTarget->GetActorValue(ActorValueInfo::kHealth) <= GameplayFormulas::CalculateRealDamage(apTarget, -aEffectValue, false))
            return;
        // The game of a partner who cast this reports every wound itself, and their avatar deals none here. Once the avatar has
        // gone through a door, fire or poison would hurt in nobody's name. It must not take the last health of a friend then.
        // The same flames go on for a while after the session, when all avatars are gone.
        if (pValueModEffect->actorValueIndex == ActorValueInfo::kHealth && aEffectValue < 0.0f && apTarget && pValueModEffect->hCaster)
        {
            static std::optional<std::chrono::steady_clock::time_point> s_lastOnline;
            const auto now = std::chrono::steady_clock::now();
            if (World::Get().GetTransport().IsOnline())
                s_lastOnline = now;
            if (s_lastOnline && now - *s_lastOnline < 1min && !apTarget->GetExtension()->IsPlayer() && apTarget->GetExtension()->IsLocal() &&
                apTarget->GetActorValue(ActorValueInfo::kHealth) <= GameplayFormulas::CalculateRealDamage(apTarget, -aEffectValue, false))
            {
                auto* pCaster = TESObjectREFR::GetByHandle(pValueModEffect->hCaster);
                if (!pCaster || SparesGuide(apTarget, Cast<Actor>(pCaster)))
                    return;
            }
        }

        if (pValueModEffect->actorValueIndex == ActorValueInfo::kHealth && aEffectValue > 0.0f)
        {
            if (apTarget && apTarget->GetExtension())
            {
                const auto pExTarget = apTarget->GetExtension();
                if (pExTarget->IsLocal())
                {
                    World::Get().GetRunner().Trigger(HealthChangeEvent(apTarget->formID, aEffectValue));
                    return TiltedPhoques::ThisCall(RealApplyActorEffect, apThis, apTarget, aEffectValue, unk1);
                }
                return;
            }
        }
    }

    return TiltedPhoques::ThisCall(RealApplyActorEffect, apThis, apTarget, aEffectValue, unk1);
}

TP_THIS_FUNCTION(TRegenAttributes, void*, Actor, int aId, float regenValue);
static TRegenAttributes* RealRegenAttributes = nullptr;

void* TP_MAKE_THISCALL(HookRegenAttributes, Actor, int aId, float aRegenValue)
{
    if (aId != ActorValueInfo::kHealth)
    {
        return TiltedPhoques::ThisCall(RealRegenAttributes, apThis, aId, aRegenValue);
    }

    const auto* pExTarget = apThis->GetExtension();
    if (pExTarget->IsRemote())
    {
        return 0;
    }

    World::Get().GetRunner().Trigger(HealthChangeEvent(apThis->formID, aRegenValue));
    return TiltedPhoques::ThisCall(RealRegenAttributes, apThis, aId, aRegenValue);
}

void TP_MAKE_THISCALL(HookAddInventoryItem, Actor, TESBoundObject* apItem, ExtraDataList* apExtraData, int32_t aCount, TESObjectREFR* apOldOwner)
{
    std::optional<ScopedInventoryOverride> inner;
    if (!ScopedInventoryOverride::IsOverriden() && apThis->formID != 0x14 && apItem && aCount > 0)
    {
        auto& modSystem = World::Get().GetModSystem();

        Inventory::Entry item{};
        modSystem.GetServerModId(apItem->formID, item.BaseId);
        if (apExtraData)
            apThis->GetItemFromExtraData(item, apExtraData);
        item.Count = aCount;

        InventoryChangeEvent event(apThis->formID, std::move(item));
        event.Base = apItem->formID;
        QueueActorInventoryChange(std::move(event), apOldOwner);
        // The engine may fill the bag through the hook of every other reference. That would be a second report.
        inner.emplace();
    }

    TiltedPhoques::ThisCall(RealAddInventoryItem, apThis, apItem, apExtraData, aCount, apOldOwner);
}

void* TP_MAKE_THISCALL(HookPickUpObject, Actor, TESObjectREFR* apObject, int32_t aCount, bool aUnk1, float aUnk2)
{
    if (!ScopedInventoryOverride::IsOverriden() && apThis->formID != 0x14 && apObject && apObject->baseForm && aCount > 0)
    {
        auto& modSystem = World::Get().GetModSystem();

        Inventory::Entry item{};
        modSystem.GetServerModId(apObject->baseForm->formID, item.BaseId);
        if (apObject->GetExtraDataList())
            apThis->GetItemFromExtraData(item, apObject->GetExtraDataList());
        item.Count = aCount;

        // No other game repeats what an NPC picks up. The partner's copy hears of it here, or it would fight bare-handed
        // and leave a different body behind.
        // The inventory change event should always be sent to the server, otherwise the server inventory won't be updated.
        bool shouldUpdateClients = !ScopedActivateOverride::IsOverriden() && Gardner::CarriedTogether(apObject->formID, apObject->baseForm->formID);

        QueueActorInventoryChange(InventoryChangeEvent(apThis->formID, std::move(item), false, shouldUpdateClients));
    }

    // The engine may fill the bag through the hook above. The server would refuse a second report of the same thing.
    ScopedInventoryOverride _;

    return TiltedPhoques::ThisCall(RealPickUpObject, apThis, apObject, aCount, aUnk1, aUnk2);
}

void Actor::PickUpObject(TESObjectREFR* apObject, int32_t aCount, bool aUnk1, float aUnk2) noexcept
{
    TiltedPhoques::ThisCall(RealPickUpObject, this, apObject, aCount, aUnk1, aUnk2);
}

void* TP_MAKE_THISCALL(HookDropObject, Actor, void* apResult, TESBoundObject* apObject, ExtraDataList* apExtraData, int32_t aCount, NiPoint3* apLocation, NiPoint3* apRotation)
{
    auto& modSystem = World::Get().GetModSystem();

    if (!ScopedInventoryOverride::IsOverriden() && apThis->formID != 0x14 && apObject && aCount > 0)
    {
        Inventory::Entry item{};
        modSystem.GetServerModId(apObject->formID, item.BaseId);
        if (apExtraData)
            apThis->GetItemFromExtraData(item, apExtraData);

        item.Count = -aCount;
        QueueActorInventoryChange(InventoryChangeEvent(apThis->formID, std::move(item), true));
    }

    const bool track = apThis->formID == 0x14 && apObject && aCount > 0 && !ScopedInventoryOverride::IsOverriden();
    // This player's own one still has this very weapon.
    const auto* pHolder = apThis->GetExtension();
    const bool second = pHolder->IsStandIn() && (pHolder->IsBeside() || !pHolder->IsStocked());
    const uint32_t base = track ? apObject->formID : 0;
    // Only what this player throws out of the open bag is meant for somebody. A weapon rack, for example, drops what hangs there.
    const auto* pUI = UI::Get();
    const bool byHand = track && pUI && pUI->GetMenuOpen(BSFixedString("InventoryMenu"));
    const auto stamp = Gardner::g_boundary.Capture();
    ScopedInventoryOverride _;
    auto* result = TiltedPhoques::ThisCall(RealDropObject, apThis, apResult, apObject, apExtraData, aCount, apLocation, apRotation);
    if ((track || second) && Gardner::g_boundary.Current(stamp))
    {
        // RealDropObject fills the same handle output used by Actor::DropObject.
        const uint32_t handle = apResult && result == apResult ? static_cast<BSPointerHandle<TESObjectREFR>*>(apResult)->handle.iBits : 0;
        World::Get().GetRunner().Queue([handle, base, stamp, aCount, second, byHand]
        {
            if (!Gardner::g_boundary.Current(stamp))
                return;
            if (second)
            {
                if (auto* pDropped = TESObjectREFR::GetByHandle(handle); pDropped && pDropped->IsTemporary())
                    pDropped->Delete();
            }
            else
            {
                World::Get().ctx().at<InventoryService>().RememberDrop(handle, base);
                World::Get().ctx().at<PartyDropService>().Dropped(handle, base, aCount, byHand);
            }
        });
    }
    return result;
}

void Actor::DropOrPickUpObject(const Inventory::Entry& arEntry, NiPoint3* apLocation, NiPoint3* apRotation) noexcept
{
    ExtraDataList* pExtraData = GetExtraDataFromItem(arEntry);

    ModSystem& modSystem = World::Get().GetModSystem();

    uint32_t objectId = modSystem.GetGameId(arEntry.BaseId);
    TESBoundObject* pObject = Cast<TESBoundObject>(TESForm::GetById(objectId));
    if (!pObject)
    {
        spdlog::warn("Object to drop not found, {:X}:{:X}.", arEntry.BaseId.ModId, arEntry.BaseId.BaseId);
        return;
    }

    if (arEntry.Count < 0)
        DropObject(pObject, pExtraData, -arEntry.Count, apLocation, apRotation);
    // TODO: pick up
}

void Actor::DropObject(TESBoundObject* apObject, ExtraDataList* apExtraData, int32_t aCount, NiPoint3* apLocation, NiPoint3* apRotation) noexcept
{
    spdlog::debug("Dropping object, form id: {:X}, count: {}, actor: {:X}", apObject->formID, aCount, formID);
    BSPointerHandle<TESObjectREFR> result{};
    TiltedPhoques::ThisCall(RealDropObject, this, &result, apObject, apExtraData, aCount, apLocation, apRotation);
}

TP_THIS_FUNCTION(TUpdateDetectionState, void, ActorKnowledge, void*);
static TUpdateDetectionState* RealUpdateDetectionState = nullptr;

void TP_MAKE_THISCALL(HookUpdateDetectionState, ActorKnowledge, void* apState)
{
    auto pOwner = TESObjectREFR::GetByHandle(apThis->hOwner);
    auto pTarget = TESObjectREFR::GetByHandle(apThis->hTarget);

    if (pOwner && pTarget)
    {
        auto pOwnerActor = Cast<Actor>(pOwner);
        auto pTargetActor = Cast<Actor>(pTarget);
        if (pOwnerActor && pTargetActor)
        {
            if (pOwnerActor->GetExtension()->IsRemotePlayer() && pTargetActor->GetExtension()->IsLocalPlayer())
            {
                spdlog::debug("Cancelling detection from remote player to local player, owner: {:X}, target: {:X}", pOwner->formID, pTarget->formID);
                return;
            }
            // Whoever fights in another party's world is only a picture in this one. Its people go on undisturbed.
            if (pTargetActor->GetExtension()->IsOutsider() && !pOwnerActor->GetExtension()->IsLocalPlayer())
                return;
            if (pTargetActor->GetExtension()->IsRemotePlayer() && pOwnerActor->GetExtension()->IsPrivate())
                return;
            // The guards of two saves in which the civil war stands differently. Neither could ever win.
            if (pOwnerActor->GetExtension()->KeepsApart(*pTargetActor->GetExtension()))
                return;
            if (pTargetActor->GetExtension()->IsHeldBack() || pOwnerActor->GetExtension()->IsHeldBack())
                return;
            // Whoever lives there would send the figure of a partner out. This also counts for those who have just been loaded, before
            // it is known whose game runs them. A fight goes on as anywhere else.
            if (pTargetActor->GetExtension()->IsOverlooked() && !pOwnerActor->GetExtension()->IsPlayer() &&
                !pOwnerActor->actorState.IsWeaponDrawn() && !pTargetActor->actorState.IsWeaponDrawn())
                return;
            // A calm copy would start fights that its owner knows nothing of and that never end here.
            const auto* pObserver = pOwnerActor->GetExtension();
            if (pObserver->IsRemote() && !pObserver->IsPlayer() &&
                (pObserver->IsOutsider() || (!pTargetActor->GetExtension()->IsLocalPlayer() && !pOwnerActor->actorState.IsWeaponDrawn())))
                return;
        }
    }

    return TiltedPhoques::ThisCall(RealUpdateDetectionState, apThis, apState);
}

struct DialogueItem;

// TODO: This is an AIProcess function
TP_THIS_FUNCTION(TProcessResponse, uint64_t, void, DialogueItem* apVoice, Actor* apTalkingActor, Actor* apTalkedToActor);
static TProcessResponse* RealProcessResponse = nullptr;

uint64_t TP_MAKE_THISCALL(HookProcessResponse, void, DialogueItem* apVoice, Actor* apTalkingActor, Actor* apTalkedToActor)
{
    if (apTalkingActor)
    {
        if (apTalkingActor->GetExtension()->IsRemotePlayer())
            return 0;
    }
    return TiltedPhoques::ThisCall(RealProcessResponse, apThis, apVoice, apTalkingActor, apTalkedToActor);
}

bool TP_MAKE_THISCALL(HookInitiateMountPackage, Actor, Actor* apMount)
{
    const auto rider = apThis->formID;
    const auto horse = apMount ? apMount->formID : 0;
    const bool local = apThis->GetExtension()->IsLocal();
    const auto result = TiltedPhoques::ThisCall(RealInitiateMountPackage, apThis, apMount);
    if (result && local && horse)
        World::Get().GetRunner().Trigger(MountEvent(rider, horse));
    return result;
}

TP_THIS_FUNCTION(TUnequipObject, void, Actor, void* apUnk1, TESBoundObject* apObject, int32_t aUnk2, void* apUnk3);
static TUnequipObject* RealUnequipObject = nullptr;

void TP_MAKE_THISCALL(HookUnequipObject, Actor, void* apUnk1, TESBoundObject* apObject, int32_t aUnk2, void* apUnk3)
{
    TiltedPhoques::ThisCall(RealUnequipObject, apThis, apUnk1, apObject, aUnk2, apUnk3);
}

// Returns a float in xmm0, 0 when nothing was played. Callers check it for -1.0 (lip file failed to load).
TP_THIS_FUNCTION(TSpeakSoundFunction, float, Actor, const char* apName, uint32_t* a3, uint32_t a4, uint32_t a5, uint32_t a6, uint64_t a7, uint64_t a8, uint64_t a9, bool a10, uint64_t a11, bool a12, bool a13, bool a14);
static TSpeakSoundFunction* RealSpeakSoundFunction = nullptr;

float TP_MAKE_THISCALL(HookSpeakSoundFunction, Actor, const char* apName, uint32_t* a3, uint32_t a4, uint32_t a5, uint32_t a6, uint64_t a7, uint64_t a8, uint64_t a9, bool a10, uint64_t a11, bool a12, bool a13, bool a14)
{
    spdlog::debug("a3: {:X}, a4: {}, a5: {}, a6: {}, a7: {}, a8: {:X}, a9: {:X}, a10: {}, a11: {:X}, a12: {}, a13: {}, a14: {}", (uint64_t)a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14);

    // An interacting client can be the only one running the follow-up scene.
    // Ambient dialogue outside a scene still comes from the simulation owner.
    const bool cIsPlayerDialogue = MenuTopicManager::IsPlayerDialogueSpeaker(apThis);
    const bool cShouldSync = apThis->GetExtension()->IsLocal() || cIsPlayerDialogue;

    // Lines from a scene let other clients that play the same scene skip them, unless their copy is stuck in an earlier
    // phase. Menu dialogue always plays.
    BGSScene* pScene = cIsPlayerDialogue ? nullptr : apThis->GetCurrentScene();
    uint32_t sceneId = 0;
    uint32_t scenePhase = 0;
    if (pScene && pScene->isPlaying)
    {
        sceneId = pScene->formID;
        scenePhase = pScene->currentPhaseIndex;
    }

    DialogueEvent event(apThis->formID, apName ? apName : "", sceneId, scenePhase, cIsPlayerDialogue, cShouldSync || sceneId);
    event.Length = TiltedPhoques::ThisCall(RealSpeakSoundFunction, apThis, apName, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14);
    const float length = event.Length;
    if (!event.VoiceFile.empty() && !apThis->GetExtension()->IsPlayer())
        World::Get().GetRunner().Trigger(std::move(event));
    return length;
}

float Actor::SpeakSound(const char* pFile)
{
    uint32_t handle[3]{};
    handle[0] = -1;
    return TiltedPhoques::ThisCall(RealSpeakSoundFunction, this, pFile, handle, 0, 0x32, 0, 0, 0, 0, 0, 0, 0, 1, 1);
}

char TP_MAKE_THISCALL(HookActorProcess, Actor, float aDeltaTime)
{
    // Suppress local movement for remote actors, but preserve controller timing.
    if (apThis->GetExtension()->NetworkMotion())
    {
        if (apThis->currentProcess)
        {
            if (auto* pController = apThis->currentProcess->GetCharController())
                pController->UpdateStepTiming(aDeltaTime);
        }
        return 0;
    }

    return TiltedPhoques::ThisCall(RealActorProcess, apThis, aDeltaTime);
}

TP_THIS_FUNCTION(TAddDeathItems, void, Actor);
static TAddDeathItems* RealAddDeathItems = nullptr;

void TP_MAKE_THISCALL(HookAddDeathItems, Actor)
{
    // Whoever dies comes through here before any script hears of it, copies included.
    apThis->WithholdEarlySoul();

    if (apThis->GetExtension()->IsRemote())
        return;

    const Inventory before = apThis->GetInventory();
    TiltedPhoques::ThisCall(RealAddDeathItems, apThis);
    // The body in a partner's game gets nothing from its own game, see above.
    Gardner::g_ownDeaths.Note(apThis->formID, Gardner::AbsentStacks(before, apThis->GetInventory()));
}

TP_THIS_FUNCTION(TIsFleeing, bool, Actor);
static TIsFleeing* RealIsFleeing = nullptr;

bool TP_MAKE_THISCALL(HookIsFleeing, Actor)
{
    // TODO: Player or RemotePlayer? Can players be in fleeing mode in skyrim?
    // TODO: investigate why the flee flag is set at all on remote players sometimes.
    if (apThis->GetExtension()->IsPlayer())
        return false;
    
    return TiltedPhoques::ThisCall(RealIsFleeing, apThis);
}

static TiltedPhoques::Initializer s_actorHooks(
    []()
    {
        POINTER_SKYRIMSE(TActorProcess, s_actorProcess, 37356);
        POINTER_SKYRIMSE(TSetPosition, s_setPosition, 19790);
        POINTER_SKYRIMSE(TRemoveSpell, s_removeSpell, 38717);
        POINTER_SKYRIMSE(TCharacterConstructor, s_characterCtor, 40245);
        POINTER_SKYRIMSE(TCharacterConstructor2, s_characterCtor2, 40246);
        POINTER_SKYRIMSE(TCharacterDestructor, s_characterDtor, 37175);
        POINTER_SKYRIMSE(TGetLocation, s_GetActorLocation, 19812);
        POINTER_SKYRIMSE(TForceState, s_ForceState, 37313);
        POINTER_SKYRIMSE(TSpawnActorInWorld, s_SpawnActorInWorld, 19742);
        POINTER_SKYRIMSE(TDamageActor, s_damageActor, 37335);
        POINTER_SKYRIMSE(TApplyActorEffect, s_applyActorEffect, 35086);
        POINTER_SKYRIMSE(TRegenAttributes, s_regenAttributes, 37448);
        POINTER_SKYRIMSE(TAddInventoryItem, s_addInventoryItem, 37525);
        POINTER_SKYRIMSE(TPickUpObject, s_pickUpObject, 37521);
        POINTER_SKYRIMSE(TDropObject, s_dropObject, 40454);
        POINTER_SKYRIMSE(TUpdateDetectionState, s_updateDetectionState, 42704);
        POINTER_SKYRIMSE(TProcessResponse, s_processResponse, 39643);
        POINTER_SKYRIMSE(TInitiateMountPackage, s_initiateMountPackage, 37905);
        POINTER_SKYRIMSE(TUnequipObject, s_unequipObject, 37975);
        POINTER_SKYRIMSE(TSpeakSoundFunction, s_speakSoundFunction, 37542);
        POINTER_SKYRIMSE(TAddDeathItems, addDeathItems, 37198);
        POINTER_SKYRIMSE(TIsFleeing, isFleeing, 37577);

        RealActorProcess = s_actorProcess.Get();
        RealSetPosition = s_setPosition.Get();
        RealRemoveSpell = s_removeSpell.Get();
        FUNC_GetActorLocation = s_GetActorLocation.Get();
        RealCharacterConstructor = s_characterCtor.Get();
        RealCharacterConstructor2 = s_characterCtor2.Get();
        RealForceState = s_ForceState.Get();
        RealSpawnActorInWorld = s_SpawnActorInWorld.Get();
        RealDamageActor = s_damageActor.Get();
        RealApplyActorEffect = s_applyActorEffect.Get();
        RealRegenAttributes = s_regenAttributes.Get();
        RealAddInventoryItem = s_addInventoryItem.Get();
        RealPickUpObject = s_pickUpObject.Get();
        RealDropObject = s_dropObject.Get();
        RealUpdateDetectionState = s_updateDetectionState.Get();
        RealProcessResponse = s_processResponse.Get();
        RealInitiateMountPackage = s_initiateMountPackage.Get();
        RealUnequipObject = s_unequipObject.Get();
        RealSpeakSoundFunction = s_speakSoundFunction.Get();
        RealAddDeathItems = addDeathItems.Get();
        RealIsFleeing = isFleeing.Get();

        TP_HOOK(&RealActorProcess, HookActorProcess);
        TP_HOOK(&RealSetPosition, HookSetPosition);
        TP_HOOK(&RealRemoveSpell, HookRemoveSpell);
        TP_HOOK(&RealCharacterConstructor, HookCharacterConstructor);
        TP_HOOK(&RealCharacterConstructor2, HookCharacterConstructor2);
        TP_HOOK(&RealForceState, HookForceState);
        TP_HOOK(&RealSpawnActorInWorld, HookSpawnActorInWorld);
        TP_HOOK(&RealDamageActor, HookDamageActor);
        TP_HOOK(&RealApplyActorEffect, HookApplyActorEffect);
        TP_HOOK(&RealRegenAttributes, HookRegenAttributes);
        TP_HOOK(&RealAddInventoryItem, HookAddInventoryItem);
        TP_HOOK(&RealPickUpObject, HookPickUpObject);
        TP_HOOK(&RealDropObject, HookDropObject);
        TP_HOOK(&RealUpdateDetectionState, HookUpdateDetectionState);
        TP_HOOK(&RealProcessResponse, HookProcessResponse);
        TP_HOOK(&RealInitiateMountPackage, HookInitiateMountPackage);
        TP_HOOK(&RealUnequipObject, HookUnequipObject);
        TP_HOOK(&RealSpeakSoundFunction, HookSpeakSoundFunction);
        TP_HOOK(&RealAddDeathItems, HookAddDeathItems);
        TP_HOOK(&RealIsFleeing, HookIsFleeing);
    });
