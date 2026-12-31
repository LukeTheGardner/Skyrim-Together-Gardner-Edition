#include <TiltedOnlinePCH.h>
#include <Gardner/GeneratedLoot.h>
#include <Gardner/Guard.h>
#include <Gardner/Furniture.h>
#include <Services/DiscoveryService.h>
#include <Forms/TESNPC.h>
#include <Games/ActorExtension.h>
#include <atomic>
#include <unordered_map>

#include <Games/References.h>
#include <Games/Overrides.h>
#include <Games/Skyrim/Interface/UI.h>

#include <World.h>
#include <Services/InventoryService.h>
#include <Services/HomeService.h>
#include <Services/HelpService.h>
#include <Services/ObjectService.h>
#include <Services/PapyrusService.h>
#include <Events/ActivateEvent.h>
#include <Events/InventoryChangeEvent.h>
#include <Gardner/InventoryPolicy.h>
#include <Gardner/MovingItems.h>
#include <Events/LockChangeEvent.h>

#include <ExtraData/ExtraDataList.h>
#include <ExtraData/ExtraCharge.h>
#include <ExtraData/ExtraCount.h>
#include <ExtraData/ExtraEnchantment.h>
#include <ExtraData/ExtraHealth.h>
#include <ExtraData/ExtraPoison.h>
#include <ExtraData/ExtraSoul.h>
#include <ExtraData/ExtraTextDisplayData.h>
#include <ExtraData/ExtraWorn.h>
#include <ExtraData/ExtraWornLeft.h>
#include <Forms/EnchantmentItem.h>
#include <Forms/AlchemyItem.h>
#include <EquipManager.h>
#include <DefaultObjectManager.h>
#include <BSAnimationGraphManager.h>
#include <Havok/BShkbAnimationGraph.h>
#include <Havok/hkbBehaviorGraph.h>
#include <Havok/hkbVariableValueSet.h>
#include <Havok/hkbStateMachine.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Forms/TESActorBase.h>

#include <Structs/AnimationGraphDescriptorManager.h>
#include <Structs/AnimationVariables.h>

extern const AnimationGraphDescriptor* BehaviorVarPatch(BSAnimationGraphManager* pManager, Actor* pActor);

namespace
{
// AI updates run on job threads, so ownership is resolved when the runner hands the event to the main thread
void QueueReferenceInventoryChange(InventoryChangeEvent aEvent, TESObjectREFR* apTransferReference)
{
    aEvent.IsPlayerTransfer = apTransferReference && apTransferReference == PlayerCharacter::Get();
    if (const auto* pUI = aEvent.IsPlayerTransfer ? UI::Get() : nullptr)
        aEvent.ByHand = pUI->GetMenuOpen(BSFixedString("ContainerMenu"));
    // Only the plain stack is counted. An improved or named copy beside it is not part of what the server knows.
    if (Gardner::ShareableItem(aEvent.Item, true))
        aEvent.Move = Gardner::g_movingItems.Begin(aEvent.FormId, aEvent.Item.BaseId, aEvent.Item.Count);
    World::Get().GetRunner().Trigger(std::move(aEvent));
}

// Descriptor indices are only valid for the behavior project they came from, and the same Actor can switch projects
// (e.g. Respawn() re-rolling a leveled hare into a fox), so recompute the descriptor whenever the project changes.
void UpdateGraphDescriptorHash(Actor* apActor, BSAnimationGraphManager* apManager, int aForceIndex) noexcept
{
    auto* pExtension = apActor->GetExtension();
    const auto cProjectKey = apManager->GetProjectKey(aForceIndex);
    if (pExtension->GraphDescriptorHash != 0 && pExtension->GraphDescriptorProjectKey == cProjectKey)
        return;

    const auto cPreviousHash = pExtension->GraphDescriptorHash;
    pExtension->GraphDescriptorHash = apManager->GetDescriptorKey(aForceIndex);
    pExtension->GraphDescriptorProjectKey = cProjectKey;

    if (cPreviousHash != 0)
        spdlog::info("Animation graph project of actor {:X} changed, graph descriptor {} -> {}", apActor->formID, cPreviousHash, pExtension->GraphDescriptorHash);
}
}

TP_THIS_FUNCTION(TActivate, bool, TESObjectREFR, TESObjectREFR* apActivator, uint8_t aUnk1, TESBoundObject* apObjectToGet, int32_t aCount, char aDefaultProcessing);
TP_THIS_FUNCTION(TAddInventoryItem, void, TESObjectREFR, TESBoundObject* apItem, ExtraDataList* apExtraData, int32_t aCount, TESObjectREFR* apOldOwner);
TP_THIS_FUNCTION(
    TRemoveInventoryItem, BSPointerHandle<TESObjectREFR>*, TESObjectREFR, BSPointerHandle<TESObjectREFR>* apResult, TESBoundObject* apItem, int32_t aCount, ITEM_REMOVE_REASON aReason, ExtraDataList* apExtraList, TESObjectREFR* apMoveToRef, const NiPoint3* apDropLoc, const NiPoint3* apRotate);
TP_THIS_FUNCTION(TRotate, void, TESObjectREFR, float aAngle);
TP_THIS_FUNCTION(TLockChange, void, TESObjectREFR);
TP_THIS_FUNCTION(TSetLeveledCreature, void, TESObjectREFR, TESActorBase* apOriginalBase, TESActorBase* apTemplateBase);

static TActivate* RealActivate = nullptr;
static TAddInventoryItem* RealAddInventoryItem = nullptr;
static TRemoveInventoryItem* RealRemoveInventoryItem = nullptr;
static TRotate* RealRotateX = nullptr;
static TRotate* RealRotateY = nullptr;
static TRotate* RealRotateZ = nullptr;
static TLockChange* RealLockChange = nullptr;
static TSetLeveledCreature* RealSetLeveledCreature = nullptr;

#ifdef SAVE_STUFF

#include <Games/Skyrim/SaveLoad.h>

void TESObjectREFR::Save_Reversed(const uint32_t aChangeFlags, Buffer::Writer& aWriter)
{
    TESForm::Save_Reversed(aChangeFlags, aWriter);

    if (aChangeFlags & CHANGE_REFR_BASEOBJECT)
    {
        // save baseForm->formID;
        // we don't because each player has it's own form id system
    }

    if (aChangeFlags & CHANGE_REFR_SCALE)
    {
        // So skyrim does some weird conversion shit here, we are going to do the same for now
        float fScale = scale;
        fScale /= 100.f;
        aWriter.WriteBytes((uint8_t*)&fScale, 4);
    }

    // So skyrim
    uint32_t extraFlags = 0xA6021C40;
    if (formType == Character)
        extraFlags = 0xA6061840;

    if (aChangeFlags & extraFlags)
    {
        // We have flags to save
    }

    if (aChangeFlags & (CHANGE_REFR_INVENTORY | CHANGE_REFR_LEVELED_INVENTORY))
    {
    }

    if (aChangeFlags & CHANGE_REFR_ANIMATION)
    {
        // do something with animations
        // get extradata 0x41
    }
}

#endif

TESObjectREFR* TESObjectREFR::GetByHandle(uint32_t aHandle) noexcept
{
    TESObjectREFR* pResult = nullptr;

    using TGetRefrByHandle = void(uint32_t & aHandle, TESObjectREFR * &apResult);

    POINTER_SKYRIMSE(TGetRefrByHandle, s_getRefrByHandle, 17201);

    s_getRefrByHandle.Get()(aHandle, pResult);

    if (pResult)
        pResult->handleRefObject.DecRefHandle();

    return pResult;
}

BSPointerHandle<TESObjectREFR> TESObjectREFR::GetHandle() const noexcept
{
    TP_THIS_FUNCTION(TGetHandle, BSPointerHandle<TESObjectREFR>, const TESObjectREFR, BSPointerHandle<TESObjectREFR>* apResult);
    POINTER_SKYRIMSE(TGetHandle, s_getHandle, 19846);

    BSPointerHandle<TESObjectREFR> result{};
    TiltedPhoques::ThisCall(s_getHandle, this, &result);

    return result;
}

uint32_t* TESObjectREFR::GetNullHandle() noexcept
{
    POINTER_SKYRIMSE(uint32_t, s_nullHandle, 400312);

    return s_nullHandle.Get();
}

void TESObjectREFR::SetRotation(float aX, float aY, float aZ) noexcept
{
    TiltedPhoques::ThisCall(RealRotateX, this, aX);
    TiltedPhoques::ThisCall(RealRotateY, this, aY);
    TiltedPhoques::ThisCall(RealRotateZ, this, aZ);
}

void TESObjectREFR::SetLeveledCreature(TESActorBase* apOriginalBase, TESActorBase* apTemplateA) noexcept
{
    TP_THIS_FUNCTION(TSetLeveledCreature, void, TESObjectREFR, TESActorBase*, TESActorBase*);
    POINTER_SKYRIMSE(TSetLeveledCreature, s_SetLeveledCreature, 20231);
    TiltedPhoques::ThisCall(s_SetLeveledCreature, this, apOriginalBase, apTemplateA);
}

using TiltedPhoques::Serialization;

void TESObjectREFR::SaveAnimationVariables(AnimationVariables& aVariables) const noexcept
{
    aVariables = {};
    const auto spManager = animationGraphHolder.GetAnimationGraphManagerPtr();
    if (spManager)
    {
        BSAnimationGraphManager* pManager = spManager.get();
        BSScopedLock<BSRecursiveLock> _{pManager->lock};

        if (pManager->animationGraphIndex < pManager->animationGraphs.size)
        {
            auto* pActor = Cast<Actor>(this);
            if (!pActor)
                return;

            const BShkbAnimationGraph* pGraph = nullptr;

            if (pActor->formID == 0x14)
                pGraph = pManager->animationGraphs.Get(0);
            else
                pGraph = pManager->animationGraphs.Get(pManager->animationGraphIndex);

            if (!pGraph)
                return;

            if (!pGraph->behaviorGraph || !pGraph->behaviorGraph->stateMachine || !pGraph->behaviorGraph->stateMachine->name)
                return;

            // Force third person graph to be used on player
            UpdateGraphDescriptorHash(pActor, pManager, pActor->formID == 0x14 ? 0 : -1);
            auto* pExtendedActor = pActor->GetExtension();

            auto pDescriptor = AnimationGraphDescriptorManager::Get().GetDescriptor(pExtendedActor->GraphDescriptorHash);

            // Modded behavior check if descriptor wasn't found
            if (!pDescriptor)
                pDescriptor = BehaviorVarPatch(pManager, pActor);

            if (!pDescriptor)
                return;

            const auto* pVariableSet = pGraph->behaviorGraph->animationVariables;

            if (!pVariableSet)
                return;

            aVariables.GraphKey = pExtendedActor->GraphDescriptorHash;
            aVariables.Booleans.assign(pDescriptor->BooleanLookUpTable.size(), false);
            aVariables.Floats.assign(pDescriptor->FloatLookupTable.size(), 0.f);
            aVariables.Integers.assign(pDescriptor->IntegerLookupTable.size(), 0);

            for (size_t i = 0; i < pDescriptor->BooleanLookUpTable.size(); ++i)
            {
                const auto idx = pDescriptor->BooleanLookUpTable[i];

                if (pVariableSet->size > idx && pVariableSet->data[idx] != 0)
                    aVariables.Booleans[i] = true;
            }

            for (size_t i = 0; i < pDescriptor->FloatLookupTable.size(); ++i)
            {
                const auto idx = pDescriptor->FloatLookupTable[i];

                if (pVariableSet->size > idx)
                    aVariables.Floats[i] = *reinterpret_cast<float*>(&pVariableSet->data[idx]);
            }

            for (size_t i = 0; i < pDescriptor->IntegerLookupTable.size(); ++i)
            {
                const auto idx = pDescriptor->IntegerLookupTable[i];

                if (pVariableSet->size > idx)
                    aVariables.Integers[i] = *reinterpret_cast<uint32_t*>(&pVariableSet->data[idx]);
            }
        }
    }
}

void TESObjectREFR::LoadAnimationVariables(const AnimationVariables& aVariables) const noexcept
{
    const auto spManager = animationGraphHolder.GetAnimationGraphManagerPtr();
    if (spManager)
    {
        BSAnimationGraphManager* pManager = spManager.get();
        BSScopedLock<BSRecursiveLock> _{pManager->lock};

        if (pManager->animationGraphIndex < pManager->animationGraphs.size)
        {
            const auto* pGraph = pManager->animationGraphs.Get(pManager->animationGraphIndex);

            if (!pGraph)
                return;

            if (!pGraph->behaviorGraph || !pGraph->behaviorGraph->stateMachine || !pGraph->behaviorGraph->stateMachine->name)
                return;

            auto* pActor = Cast<Actor>(this);
            if (!pActor)
                return;

            UpdateGraphDescriptorHash(pActor, pManager, -1);
            auto* pExtendedActor = pActor->GetExtension();

            auto pDescriptor = AnimationGraphDescriptorManager::Get().GetDescriptor(pExtendedActor->GraphDescriptorHash);

            // Modded behavior check if descriptor wasn't found
            if (!pDescriptor)
                pDescriptor = BehaviorVarPatch(pManager, pActor);

            if (!pDescriptor)
                return;

            // A missing or different animation graph cannot be fixed by filling
            // the active graph with zeros. Wait for a compatible owner sample.
            if (!Gardner::MatchingGraph(aVariables, pExtendedActor->GraphDescriptorHash, *pDescriptor))
                return;
            const auto* pBehaviorGraph = pGraph->behaviorGraph;
            const auto* pVariableSet = pBehaviorGraph->animationVariables;

            if (!pVariableSet)
                return;

            // Never write into a variable whose word is an index: a wrong descriptor would turn the synced value into an
            // out-of-bounds index that Havok reads later, when it copies the variable to a bound node.
            for (size_t i = 0; i < pDescriptor->BooleanLookUpTable.size(); ++i)
            {
                const auto idx = pDescriptor->BooleanLookUpTable[i];

                if (pVariableSet->size > idx && pBehaviorGraph->IsWordVariable(idx))
                {
                    pVariableSet->data[idx] = aVariables.Booleans.size() > i ? aVariables.Booleans[i] : false;
                }
            }

            for (size_t i = 0; i < pDescriptor->FloatLookupTable.size(); ++i)
            {
                const auto idx = pDescriptor->FloatLookupTable[i];

                if (pVariableSet->size > idx && pBehaviorGraph->IsWordVariable(idx))
                {
                    *reinterpret_cast<float*>(&pVariableSet->data[idx]) = aVariables.Floats.size() > i ? aVariables.Floats[i] : 0.f;
                }
            }

            for (size_t i = 0; i < pDescriptor->IntegerLookupTable.size(); ++i)
            {
                const auto idx = pDescriptor->IntegerLookupTable[i];

                if (pVariableSet->size > idx && pBehaviorGraph->IsWordVariable(idx))
                {
                    *reinterpret_cast<uint32_t*>(&pVariableSet->data[idx]) = aVariables.Integers.size() > i ? aVariables.Integers[i] : 0;
                }
            }
        }
    }
}

uint32_t TESObjectREFR::GetCellId() const noexcept
{
    if (!parentCell)
        return 0;

    const auto* pWorldSpace = parentCell->worldspace;

    return pWorldSpace != nullptr ? pWorldSpace->formID : parentCell->formID;
}

TESWorldSpace* TESObjectREFR::GetWorldSpace() const noexcept
{
    auto* pParentCell = GetParentCellEx();
    if (pParentCell && !(pParentCell->cellFlags & 1))
        return pParentCell->worldspace;

    return nullptr;
}

ExtraDataList* TESObjectREFR::GetExtraDataList() noexcept
{
    return &extraData;
}

// Delete() should only be used on temporaries
void TESObjectREFR::Delete() const noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(void, ObjectReference, Delete);

    s_pDelete(this);
}

void TESObjectREFR::Disable() const noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(void, ObjectReference, Disable, bool);

    s_pDisable(this, true);
}

void TESObjectREFR::Enable() const noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(void, ObjectReference, Enable, bool);

    s_pEnable(this, true);
}

// Skyrim: MoveTo() can fail, causing the object to be deleted
void TESObjectREFR::MoveTo(TESObjectCELL* apCell, const NiPoint3& acPosition) const noexcept
{
    ScopedReferencesOverride recursionGuard;

    TP_THIS_FUNCTION(TInternalMoveTo, bool, const TESObjectREFR, uint32_t*&, TESObjectCELL*, TESWorldSpace*, const NiPoint3&, const NiPoint3&);

    POINTER_SKYRIMSE(TInternalMoveTo, s_internalMoveTo, 56626);

    TiltedPhoques::ThisCall(s_internalMoveTo, this, GetNullHandle(), apCell, apCell->worldspace, acPosition, rotation);
}

void TESObjectREFR::PayGold(int32_t aAmount) noexcept
{
    ScopedInventoryOverride _;
    PayGoldToContainer(nullptr, aAmount);
}

void TESObjectREFR::PayGoldToContainer(TESObjectREFR* pContainer, int32_t aAmount) noexcept
{
    TP_THIS_FUNCTION(TPayGoldToContainer, void, TESObjectREFR, TESObjectREFR*, int32_t);
    POINTER_SKYRIMSE(TPayGoldToContainer, s_payGoldToContainer, 37511);
    TiltedPhoques::ThisCall(s_payGoldToContainer, this, pContainer, aAmount);
}

Lock* TESObjectREFR::GetLock() const noexcept
{
    TP_THIS_FUNCTION(TGetLock, Lock*, const TESObjectREFR);
    POINTER_SKYRIMSE(TGetLock, realGetLock, 20223);

    return TiltedPhoques::ThisCall(realGetLock, this);
}

void TESObjectREFR::LockChange() noexcept
{
    TiltedPhoques::ThisCall(RealLockChange, this);
}

const float TESObjectREFR::GetHeight() noexcept
{
    auto boundMax = GetBoundMax();
    return boundMax.z - GetBoundMin().z;
}

TESObjectREFR::OpenState TESObjectREFR::GetOpenState() noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(TESObjectREFR::OpenState, ObjectReference, GetOpenState);

    return s_pGetOpenState(this);
}

ExtraContainerChanges::Data* TESObjectREFR::GetContainerChanges() const noexcept
{
    TP_THIS_FUNCTION(TGetContainterChanges, ExtraContainerChanges::Data*, const TESObjectREFR);

    POINTER_SKYRIMSE(TGetContainterChanges, s_getContainerChangs, 16040);

    return TiltedPhoques::ThisCall(s_getContainerChangs, this);
}

TESContainer* TESObjectREFR::GetContainer() const noexcept
{
    TP_THIS_FUNCTION(TGetContainer, TESContainer*, const TESObjectREFR);

    POINTER_SKYRIMSE(TGetContainer, s_getContainer, 19702);

    return TiltedPhoques::ThisCall(s_getContainer, this);
}

int64_t TESObjectREFR::GetItemCountInInventory(TESForm* apItem) const noexcept
{
    int64_t count = GetContainer()->GetItemCount(apItem);

    auto* pContainerChanges = GetContainerChanges()->entries;
    for (auto pChange : *pContainerChanges)
    {
        if (pChange && pChange->form)
        {
            if (pChange->form->formID == apItem->formID)
            {
                count += pChange->count;
                break;
            }
        }
    }

    return count;
}

TESObjectCELL* TESObjectREFR::GetParentCellEx() const noexcept
{
    return parentCell ? parentCell : GetSaveParentCell();
}

uint32_t TESObjectREFR::GetPlace() const noexcept
{
    if (const auto* pWorldSpace = GetWorldSpace())
        return pWorldSpace->formID;
    const auto* pCell = GetParentCellEx();
    return pCell ? pCell->formID : 0;
}

void TESObjectREFR::GetItemFromExtraData(Inventory::Entry& arEntry, ExtraDataList* apExtraDataList) noexcept
{
    auto& modSystem = World::Get().GetModSystem();

    // Read these first. An unreadable enchantment ends early, and the piece is still worn or quest-bound.
    arEntry.ExtraWorn = apExtraDataList->Contains(ExtraDataType::Worn);
    arEntry.ExtraWornLeft = apExtraDataList->Contains(ExtraDataType::WornLeft);
    arEntry.IsQuestItem = apExtraDataList->HasQuestObjectAlias();

    if (ExtraCount* pExtraCount = Cast<ExtraCount>(apExtraDataList->GetByType(ExtraDataType::Count)))
    {
        arEntry.Count = pExtraCount->count;
    }

    if (ExtraCharge* pExtraCharge = Cast<ExtraCharge>(apExtraDataList->GetByType(ExtraDataType::Charge)))
    {
        arEntry.ExtraCharge = pExtraCharge->fCharge;
    }

    if (ExtraEnchantment* pExtraEnchantment = Cast<ExtraEnchantment>(apExtraDataList->GetByType(ExtraDataType::Enchantment)))
    {
        if (!pExtraEnchantment->pEnchantment || !modSystem.GetServerModId(pExtraEnchantment->pEnchantment->formID, arEntry.ExtraEnchantId))
        {
            arEntry.LocalOnly = true;
            return;
        }

        if (arEntry.ExtraEnchantId.ModId == 0xffffffffu)
        {
            for (EffectItem* pEffectItem : pExtraEnchantment->pEnchantment->listOfEffects)
            {
                if (!pEffectItem || !pEffectItem->pEffectSetting || arEntry.EnchantData.Effects.size() >= 64)
                {
                    arEntry.LocalOnly = true;
                    return;
                }

                Inventory::EffectItem effect;
                effect.Magnitude = pEffectItem->data.fMagnitude;
                effect.Area = pEffectItem->data.iArea;
                effect.Duration = pEffectItem->data.iDuration;
                effect.RawCost = pEffectItem->fRawCost;
                if (!modSystem.GetServerModId(pEffectItem->pEffectSetting->formID, effect.EffectId))
                    arEntry.LocalOnly = true;
                arEntry.EnchantData.Effects.push_back(effect);
            }

            uint32_t objectId = modSystem.GetGameId(arEntry.BaseId);
            TESForm* pObject = TESForm::GetById(objectId);
            if (pObject)
                arEntry.EnchantData.IsWeapon = pObject->formType == FormType::Weapon;
        }

        arEntry.ExtraEnchantCharge = pExtraEnchantment->usCharge;
        arEntry.ExtraEnchantRemoveUnequip = pExtraEnchantment->bRemoveOnUnequip;
    }

    if (ExtraHealth* pExtraHealth = Cast<ExtraHealth>(apExtraDataList->GetByType(ExtraDataType::Health)))
    {
        arEntry.ExtraHealth = pExtraHealth->fHealth;
    }

    if (ExtraPoison* pExtraPoison = Cast<ExtraPoison>(apExtraDataList->GetByType(ExtraDataType::Poison)))
    {
        if (!pExtraPoison->pPoison || !modSystem.GetServerModId(pExtraPoison->pPoison->formID, arEntry.ExtraPoisonId))
            arEntry.LocalOnly = true;
        arEntry.ExtraPoisonCount = pExtraPoison->uiCount;
    }

    if (ExtraSoul* pExtraSoul = Cast<ExtraSoul>(apExtraDataList->GetByType(ExtraDataType::Soul)))
    {
        arEntry.ExtraSoulLevel = (int32_t)pExtraSoul->cSoul;
    }

    /*
    if (ExtraTextDisplayData* pExtraTextDisplayData = Cast<ExtraTextDisplayData>(apExtraDataList->GetByType(ExtraDataType::TextDisplayData)))
    {
        if (pExtraTextDisplayData->DisplayName)
            arEntry.ExtraTextDisplayName = pExtraTextDisplayData->DisplayName;
        else
            arEntry.ExtraTextDisplayName = "";
    }
    */

    arEntry.LocalOnly |= apExtraDataList->Contains(ExtraDataType::AliasInstanceArray) || apExtraDataList->Contains(ExtraDataType::TextDisplayData);
}

ExtraDataList* TESObjectREFR::GetExtraDataFromItem(const Inventory::Entry& arEntry) noexcept
{
    auto& modSystem = World::Get().GetModSystem();

    ExtraDataList* pExtraDataList = nullptr;

    if (!arEntry.ContainsExtraData())
        return pExtraDataList;

    pExtraDataList = ExtraDataList::New();

    if (arEntry.ExtraCharge > 0.f)
    {
        pExtraDataList->SetChargeData(arEntry.ExtraCharge);
    }

    if (arEntry.ExtraEnchantId != 0)
    {
        EnchantmentItem* pEnchantment = nullptr;
        if (arEntry.ExtraEnchantId.ModId == 0xFFFFFFFF)
        {
            pEnchantment = EnchantmentItem::Create(arEntry.EnchantData);
        }
        else
        {
            uint32_t enchantId = modSystem.GetGameId(arEntry.ExtraEnchantId);
            pEnchantment = Cast<EnchantmentItem>(TESForm::GetById(enchantId));
        }

        TP_ASSERT(pEnchantment, "No Enchantment created or found.");

        pExtraDataList->SetEnchantmentData(pEnchantment, arEntry.ExtraEnchantCharge, arEntry.ExtraEnchantRemoveUnequip);
    }

    if (arEntry.ExtraPoisonId != 0)
    {
        // TODO: does poison have the same temp problem as enchants?
        // doesn't seem to be the case, there are only like 3 poisons, and no custom ones
        TP_ASSERT(arEntry.ExtraPoisonId.ModId != 0xFFFFFFFF, "Poison is sent as temp!");

        uint32_t poisonId = modSystem.GetGameId(arEntry.ExtraPoisonId);
        if (AlchemyItem* pPoison = Cast<AlchemyItem>(TESForm::GetById(poisonId)))
        {
            pExtraDataList->SetPoison(pPoison, arEntry.ExtraPoisonCount);
        }
    }

    if (arEntry.ExtraHealth > 0.f)
    {
        pExtraDataList->SetHealth(arEntry.ExtraHealth);
    }

    if (arEntry.ExtraSoulLevel > 0 && arEntry.ExtraSoulLevel <= 5)
    {
        pExtraDataList->SetSoulData(static_cast<SOUL_LEVEL>(arEntry.ExtraSoulLevel));
    }

    if (arEntry.ExtraWorn)
    {
        pExtraDataList->SetWorn(false);
    }

    if (arEntry.ExtraWornLeft)
    {
        pExtraDataList->SetWorn(true);
    }

    // TODO: this is causing crashes
    /*
    if (!arEntry.ExtraTextDisplayName.empty())
    {
        ExtraTextDisplayData* pExtraText = Memory::Allocate<ExtraTextDisplayData>();
        *((uint64_t*)pExtraText) = 0x1416244D0;
        pExtraText->next = nullptr;
        pExtraText->DisplayName = arEntry.ExtraTextDisplayName.c_str();
        pExtraText->usCustomNameLength = arEntry.ExtraTextDisplayName.length();
        pExtraText->iOwnerInstance = -2;
        pExtraText->fTemperFactor = 1.0F;
        pExtraDataList->Add(ExtraDataType::TextDisplayData, pExtraText);
    }
    */

    if (pExtraDataList->data == nullptr)
    {
        Memory::Delete(pExtraDataList->bitfield);
        Memory::Delete(pExtraDataList);
        pExtraDataList = nullptr;
    }

    return pExtraDataList;
}

Inventory TESObjectREFR::GetInventory() const noexcept
{
    return GetInventory([](TESForm& aForm) { return true; });
}

Inventory TESObjectREFR::GetInventory(std::function<bool(TESForm&)> aFilter) const noexcept
{
    auto& modSystem = World::Get().GetModSystem();
    Inventory inventory{};

    // A base count plus a negative change can be legitimate. Do not apply delta rules until
    // the final counts have been calculated. Extra lists identify individual special stacks.
    std::unordered_map<GameId, int64_t> plain;
    const auto resolve = [&](TESForm* apForm, GameId& aId)
    {
        // A leveled list is a generator. Its resolved stacks are in the change list.
        if (apForm && (apForm->formType == FormType::LeveledItem || !aFilter(*apForm)))
            return false;
        if (!apForm || !modSystem.GetServerModId(apForm->formID, aId) || !Gardner::StaticItem(aId))
        {
            inventory.LocalOnly = true;
            return false;
        }
        return true;
    };

    if (const TESContainer* pBaseContainer = GetContainer())
    {
        if (pBaseContainer->count && !pBaseContainer->entries)
            return Gardner::WithheldInventory();
        for (uint32_t i = 0; i < pBaseContainer->count; ++i)
        {
            const auto* pGameEntry = pBaseContainer->entries[i];
            GameId id;
            if (resolve(pGameEntry ? pGameEntry->form : nullptr, id))
                plain[id] += pGameEntry->count;
        }
    }

    const auto* pChanges = GetContainerChanges();
    if (!pChanges)
        return Gardner::WithheldInventory();
    if (pChanges->entries)
    {
        for (auto* pGameEntry : *pChanges->entries)
        {
            GameId id;
            if (!pGameEntry || !resolve(pGameEntry->form, id))
                continue;
            int64_t remaining = pGameEntry->count;
            if (pGameEntry->dataList)
            {
                for (auto* pExtraDataList : *pGameEntry->dataList)
                {
                    if (!pExtraDataList)
                        continue;
                    Inventory::Entry inner{};
                    inner.BaseId = id;
                    inner.Count = 1;
                    GetItemFromExtraData(inner, pExtraDataList);
                    // What a leveled list rolled in a chest and somebody has taken stays here with its count turned around. The entry
                    // itself counts only what is left.
                    if (inner.Count <= 0 && pExtraDataList->Contains(ExtraDataType::LeveledItem))
                        continue;
                    if (inner.Count <= 0)
                        return Gardner::WithheldInventory();

                    if (inner.ContainsExtraData())
                    {
                        remaining -= inner.Count;
                        inventory.Entries.push_back(std::move(inner));
                    }
                }
            }
            plain[id] += remaining;
        }
    }

    for (const auto& [id, count] : plain)
    {
        if (count == 0)
            continue;
        if (count < 0 || count > std::numeric_limits<int32_t>::max())
        {
            inventory.LocalOnly = true;
            continue;
        }
        auto& entry = inventory.Entries.emplace_back();
        entry.BaseId = id;
        entry.Count = static_cast<int32_t>(count);
    }
    return inventory;
}

Inventory TESObjectREFR::GetArmor() const noexcept
{
    return GetInventory([](TESForm& aForm) { return aForm.formType == FormType::Armor; });
}

Inventory TESObjectREFR::GetWornArmor() const noexcept
{
    Inventory wornArmor = GetArmor();
    wornArmor.RemoveByFilter([](const auto& entry) { return !entry.IsWorn(); });
    return wornArmor;
}

bool TESObjectREFR::IsItemInInventory(uint32_t aFormID) const noexcept
{
    Inventory inventory = GetInventory([aFormID](TESForm& aForm) { return aForm.formID == aFormID; });
    return !inventory.Entries.empty();
}

namespace
{
TESBoundObject* ResolveSharedItem(const Inventory::Entry& acItem, bool aActor) noexcept
{
    if (!Gardner::ShareableItem(acItem, true))
        return nullptr;

    const uint32_t id = World::Get().GetModSystem().GetGameId(acItem.BaseId);
    auto* pForm = id ? TESForm::GetById(id) : nullptr;
    if (!pForm || pForm->formID != id)
        return nullptr;

    const bool equipment = pForm->formType == FormType::Armor || pForm->formType == FormType::Weapon || pForm->formType == FormType::Ammo;
    // Nobody gets a torch into the hand this way, but one that somebody holds can be taken.
    if ((acItem.IsWorn() && (!aActor || (!equipment && acItem.Count > 0))) ||
        (!equipment && pForm->formType != FormType::Ingredient && pForm->formType != FormType::Alchemy && !Gardner::LootIds::Material(id)))
        return nullptr;
    return Cast<TESBoundObject>(pForm);
}
}

bool TESObjectREFR::CanSyncItem(const Inventory::Entry& acItem, bool aActor) noexcept
{
    return ResolveSharedItem(acItem, aActor) != nullptr;
}

// What this change has left behind when it got stuck counts as touched too. Whoever tries it again knows that nothing else has.
Gardner::Swap TESObjectREFR::AlignGeneratedLoot(const Inventory& acTarget, const bool aAgain) noexcept
{
    if (!baseForm || !parentCell || IsTemporary() || IsDisabled() || IsDeleted() || IsStillLoading() ||
        this == PlayerCharacter::Get() || formID == 0x14 || extraData.Contains(ExtraDataType::AliasInstanceArray) ||
        extraData.HasQuestObjectAlias() || (GetChangeFlags() & ((aAgain ? 0 : CHANGE_REFR_INVENTORY) | CHANGE_REFR_EXTRA_OWNERSHIP)) ||
        !DiscoveryService::UsesDefaultModlist())
        return Gardner::Swap::Kept;

    auto* pActor = Cast<Actor>(this);
    if (pActor)
    {
        const auto* pPick = pActor->GetLeveledPick();
        if (!pActor->GetExtension()->IsRemote() || pActor->GetExtension()->IsPlayer() || !pPick ||
            pPick->actorData.IsEssential() || pActor->IsEssential() || pActor->IsMount() || pActor->IsDragon() ||
            pActor->GetCommandingActor() || !pActor->GetNiNode() || pActor->IsInCombat())
            return Gardner::Swap::Kept;
    }
    else
    {
        if (baseForm->formType != FormType::Container || !Gardner::LootIds::TreasureChest(baseForm->formID))
            return Gardner::Swap::Kept;
        const auto* pBase = GetContainer();
        if (!pBase || !pBase->count || !pBase->entries)
            return Gardner::Swap::Kept;
        for (uint32_t i = 0; i < pBase->count; ++i)
        {
            const auto* pItem = pBase->entries[i];
            if (!pItem || !pItem->form ||
                (pItem->form->formType != FormType::LeveledItem && !Gardner::AlwaysThere(baseForm->formID, pItem->form->formID, static_cast<int32_t>(pItem->count))))
                return Gardner::Swap::Kept;
        }
    }

    const auto* pChanges = GetContainerChanges();
    if (!pChanges)
        return Gardner::Swap::Kept;
    if (pChanges->entries)
        for (auto* pEntry : *pChanges->entries)
            if (!pEntry || !pEntry->form || (pEntry->dataList && pEntry->IsQuestObject()))
                return Gardner::Swap::Kept;

    const bool actor = pActor != nullptr;
    const auto current = actor ? Gardner::CommonStacks(pActor->GetActorInventory()) : Gardner::TreasureStacks(GetInventory());
    if (!actor && Gardner::NotRolledYet(baseForm->formID, current))
        return Gardner::Swap::Kept;
    const auto plan = Gardner::GeneratedLootPlan(current, acTarget, actor);
    if (!plan)
        return Gardner::Swap::Kept;
    for (const auto& change : *plan)
        if (!ResolveSharedItem(change, actor))
            return Gardner::Swap::Kept;

    ScopedInventoryOverride inventory;
    ScopedEquipOverride equipment;
    const auto result = Gardner::ChangeTogether(*plan, actor, [&] { return GetInventory(); }, [&](const auto& acChange) { return AddOrRemoveItem(acChange); });
    if (result != Gardner::Swap::Done)
    {
        spdlog::warn("Native roll differed on {:X}. {}", formID, result == Gardner::Swap::Half ? "Some of it has changed." : "Left local and as it was.");
        return result;
    }
    const auto observed = actor ? Gardner::CommonStacks(GetInventory()) : Gardner::TreasureStacks(GetInventory());
    if ((!actor && observed.Partial) || !Gardner::MatchingContents(observed, acTarget, actor))
    {
        // Each change went through. Somebody alive may have put on what came, and another try would find nothing to do.
        spdlog::warn("Roll changed during assignment on {:X}. Stopped before enabling sharing.", formID);
        return Gardner::Swap::Kept;
    }
    spdlog::info("Matched {} generated loot changes on {:X}", plan->size(), formID);
    return Gardner::Swap::Done;
}

// An enemy with another axe than in the owner's game is no reason for another purse. Weapons, armor and arrows stay, because it
// fights with them.
Gardner::Swap TESObjectREFR::AlignSpoils(const Inventory& acTarget, const bool aLay, bool& arMatched) noexcept
{
    auto* pActor = Cast<Actor>(this);
    if (!pActor || pActor == PlayerCharacter::Get() || !parentCell || IsTemporary() || IsDisabled() || IsDeleted() || IsStillLoading() ||
        !pActor->GetExtension()->IsRemote() || pActor->GetExtension()->IsPlayer() || !pActor->GetNiNode() || pActor->IsEssential() ||
        pActor->IsMount() || pActor->IsDragon() || pActor->GetCommandingActor() || extraData.Contains(ExtraDataType::AliasInstanceArray) ||
        extraData.HasQuestObjectAlias() || !DiscoveryService::UsesDefaultModlist())
        return Gardner::Swap::Kept;
    // Whoever follows a player carries what that player gave them.
    if (const auto* pPick = pActor->GetLeveledPick(); !pPick || pPick->actorData.IsEssential() || Gardner::PlayerFollower(pActor->GetFactions()))
        return Gardner::Swap::Kept;
    const auto* pChanges = GetContainerChanges();
    if (!pChanges)
        return Gardner::Swap::Kept;
    if (pChanges->entries)
        for (auto* pEntry : *pChanges->entries)
            if (!pEntry || !pEntry->form || (pEntry->dataList && pEntry->IsQuestObject()))
                return Gardner::Swap::Kept;
    // Nobody can tell what would have to change in a list that can't be read. That is not the same as nothing.
    const auto current = Gardner::CommonStacks(GetInventory());
    if (!Gardner::ShareableInventory(current) || !Gardner::ShareableInventory(acTarget))
        return Gardner::Swap::Kept;
    auto plan = Gardner::SpoilsPlan(current, acTarget);
    std::erase_if(plan, [](const auto& acChange)
    {
        const auto* pItem = ResolveSharedItem(acChange, true);
        return !pItem || pItem->formType == FormType::Weapon || pItem->formType == FormType::Armor || pItem->formType == FormType::Ammo;
    });
    // It lay here before. What is missing in it can be in this player's bag since then and must not come into the body a second time.
    // What is in there beside the shared things can be this player's own. The server says what others have taken, see CatchUpBody.
    if (aLay && (GetChangeFlags() & CHANGE_REFR_INVENTORY) && !plan.empty())
    {
        spdlog::info("Body {:X} differs from its owner's one in {} stacks. It lay here before and stays as it is", formID, plan.size());
        return Gardner::Swap::Kept;
    }
    const auto result = Gardner::ChangeTogether(plan, true, [&] { return GetInventory(); }, [&](const auto& acChange) { return AddOrRemoveItem(acChange); });
    arMatched = result == Gardner::Swap::Done;
    if (arMatched)
        spdlog::info("Matched {} things that {:X} carries", plan.size(), formID);
    else
        spdlog::warn("The things that {:X} carries {}", formID, result == Gardner::Swap::Half ? "have changed in part" : "stay as they were");
    return result;
}

bool TESObjectREFR::SetInventory(const Inventory& acInventory, const bool aKeepArms) noexcept
{
    // A full replacement is only for a newly created, disposable replica. Placed actors
    // and containers keep their own first-contact history and use checked deltas.
    auto* pActor = Cast<Actor>(this);
    if (!pActor || !IsTemporary() || !pActor->GetExtension()->IsRemote() || this == PlayerCharacter::Get())
        return false;

    if (pActor->GetExtension()->IsRemotePlayer())
    {
        if (formID == 0x14 || !pActor->currentProcess || !pActor->GetNiNode() || pActor->IsStillLoading() ||
            pActor->IsDeleted() || pActor->IsDisabled() || !EquipManager::Get())
            return false;
        const auto current = GetInventory([](TESForm& aForm) {
            return aForm.formType == FormType::Weapon || aForm.formType == FormType::Armor || aForm.formType == FormType::Ammo;
        });
        const auto plan = Gardner::AvatarPlan(current, acInventory);
        if (!plan)
            return false;
        for (const auto& entry : acInventory.Entries)
            if (!ResolveSharedItem(entry, true))
                return false;
        ScopedInventoryOverride inventoryOverride;
        ScopedEquipOverride equipOverride;
        bool applied = true;
        for (const auto& change : plan->Remove)
            if (!AddOrRemoveItem(change))
                applied = false;
        for (const auto& change : plan->Add)
            if (!AddOrRemoveItem(change))
                applied = false;
        for (const auto& visual : plan->Equip)
        {
            auto* item = ResolveSharedItem(visual, true);
            if (!item)
                continue;
            const auto held = GetInventory([item](TESForm& aForm) { return aForm.formID == item->formID; });
            auto id = visual.BaseId;
            if (!Gardner::UnambiguousStack(held, id) || held.GetEntryCountById(id) != 1)
            {
                applied = false;
                continue;
            }
            auto* hand = visual.ExtraWornLeft && !visual.ExtraWorn ? DefaultObjectManager::Get().leftEquipSlot :
                                                                   DefaultObjectManager::Get().rightEquipSlot;
            auto* slot = item->formType == FormType::Weapon ? hand : nullptr;
            EquipManager::Get()->Equip(pActor, item, nullptr, 1, slot, false, true, false, true);
        }
        return applied;
    }

    // Somebody whom only this session has put here. The game has rolled things for them, and some of those are improved, belong to a
    // quest or can't be told from others by their number alone. All of them make way, one stack at a time.
    if (!Gardner::ShareableInventory(acInventory) || extraData.Contains(ExtraDataType::AliasInstanceArray))
        return false;
    const bool dead = pActor->IsDead();
    const auto arms = [&](const TESForm* apForm) { return aKeepArms && (apForm->formType == FormType::Weapon || apForm->formType == FormType::Ammo); };
    std::vector<std::pair<TESBoundObject*, const Inventory::Entry*>> wanted;
    for (const auto& entry : acInventory.Entries)
    {
        auto* pObject = ResolveSharedItem(entry, true);
        if (!pObject)
            return false;
        if (!arms(pObject))
            wanted.emplace_back(pObject, &entry);
    }
    const auto find = [&](const TESForm* apForm) -> const Inventory::Entry*
    {
        const auto it = std::find_if(wanted.begin(), wanted.end(), [&](const auto& acWanted) { return acWanted.first == apForm; });
        return it == wanted.end() ? nullptr : it->second;
    };

    struct Surplus
    {
        TESForm* Form{};
        ExtraDataList* Extra{};
        int64_t Count{};
        bool operator==(const Surplus&) const = default;
    };
    std::unordered_map<const TESForm*, int64_t> held;
    std::unordered_set<const TESForm*> worn;
    const auto look = [&]() -> std::optional<Surplus>
    {
        const auto* pBase = GetContainer();
        const auto* pChanges = GetContainerChanges();
        if (!pChanges || (pBase && pBase->count && !pBase->entries))
            return std::nullopt;
        held.clear();
        worn.clear();
        std::unordered_map<TESForm*, int64_t> plain;
        for (uint32_t i = 0; pBase && i < pBase->count; ++i)
            if (const auto* pEntry = pBase->entries[i]; pEntry && pEntry->form && pEntry->form->formType != FormType::LeveledItem)
                plain[pEntry->form] += pEntry->count;
        if (pChanges->entries)
            for (auto* pEntry : *pChanges->entries)
            {
                if (!pEntry || !pEntry->form || pEntry->form->formType == FormType::LeveledItem)
                    continue;
                auto& rest = plain[pEntry->form] += pEntry->count;
                if (!pEntry->dataList || arms(pEntry->form))
                    continue;
                for (auto* pExtra : *pEntry->dataList)
                {
                    if (!pExtra)
                        continue;
                    Inventory::Entry item{};
                    item.Count = 1;
                    GetItemFromExtraData(item, pExtra);
                    if (item.Count <= 0 || !item.ContainsExtraData())
                        continue;
                    // Dead people keep on what they wear, and the living put it on again. But two stacks of one thing can't be told
                    // apart, so arrows that are not all in the quiver make way as well.
                    const auto* pWanted = find(pEntry->form);
                    Inventory::Entry same{};
                    same.ExtraWorn = item.ExtraWorn;
                    same.ExtraWornLeft = item.ExtraWornLeft;
                    const bool fits = pWanted && item.Count == pWanted->Count && same.IsExtraDataEquals(item) &&
                                      (dead || (item.ExtraWorn == pWanted->ExtraWorn && item.ExtraWornLeft == pWanted->ExtraWornLeft));
                    if (!fits)
                        return Surplus{pEntry->form, pExtra, item.Count};
                    if (!worn.insert(pEntry->form).second)
                        return Surplus{pEntry->form, pExtra, item.Count};
                    held[pEntry->form] = item.Count;
                    rest -= item.Count;
                }
            }
        for (const auto& [pForm, count] : plain)
        {
            if (count <= 0 || arms(pForm))
                continue;
            const auto* pWanted = find(pForm);
            auto& all = held[pForm] += count;
            if (const int64_t most = pWanted ? pWanted->Count : 0; all > most)
                return Surplus{pForm, nullptr, std::min(all - most, count)};
        }
        return Surplus{};
    };

    ScopedInventoryOverride inventoryOverride;
    ScopedEquipOverride equipOverride;
    Surplus last{};
    for (size_t i = 0;; ++i)
    {
        const auto surplus = look();
        if (!surplus)
            return false;
        if (!surplus->Form)
            break;
        auto* pObject = Cast<TESBoundObject>(surplus->Form);
        if (!pObject || *surplus == last || i > 2 * Gardner::kInventoryLimit)
        {
            spdlog::warn("Copy {:X} could not lose {} of {:X}", formID, surplus->Count, surplus->Form->formID);
            return false;
        }
        last = *surplus;
        RemoveItem(pObject, static_cast<int32_t>(surplus->Count), ITEM_REMOVE_REASON::kRemove, surplus->Extra, nullptr);
    }
    for (const auto& [pObject, pWanted] : wanted)
    {
        const auto it = held.find(pObject);
        const int64_t missing = pWanted->Count - (it == held.end() ? 0 : it->second);
        if (missing > 0)
            AddObjectToContainer(pObject, nullptr, static_cast<int32_t>(missing), nullptr);
        if (dead || !pWanted->IsWorn() || worn.contains(pObject) || !EquipManager::Get())
            continue;
        auto* pHand = pWanted->ExtraWornLeft && !pWanted->ExtraWorn ? DefaultObjectManager::Get().leftEquipSlot : DefaultObjectManager::Get().rightEquipSlot;
        EquipManager::Get()->Equip(pActor, pObject, nullptr, pWanted->Count, pObject->formType == FormType::Weapon ? pHand : nullptr, false, true, false, true);
    }
    UpdateItemList(nullptr);

    const auto after = look();
    return after && !after->Form && std::ranges::all_of(wanted, [&](const auto& acWanted) { return held[acWanted.first] == acWanted.second->Count; });
}

bool TESObjectREFR::AddOrRemoveItem(const Inventory::Entry& arEntry) noexcept
{
    if (formID == 0x14 || this == PlayerCharacter::Get() || !baseForm)
        return false;
    auto* pActor = Cast<Actor>(this);
    if (!pActor && baseForm->formType != FormType::Container)
        return false;

    TESBoundObject* pObject = ResolveSharedItem(arEntry, pActor != nullptr);
    if (!pObject)
        return false;
    const auto read = [&]()
    {
        // On a disposable avatar inspect just this visual. The replica may
        // already hold unrelated, non-shareable defaults from its template.
        if (pActor && pActor->GetExtension()->IsRemotePlayer() && IsTemporary())
            return GetInventory([&](TESForm& aForm) { return aForm.formID == pObject->formID; });
        return GetInventory();
    };
    const auto raw = read();
    if (!Gardner::UnambiguousStack(raw, arEntry.BaseId, pActor != nullptr))
        return false;
    auto planned = Gardner::CommonStacks(raw, pActor != nullptr);
    if (!planned.AddOrRemoveEntry(arEntry))
        return false;
    auto id = arEntry.BaseId;
    const auto expected = planned.GetEntryCountById(id);

    // A newly allocated Worn marker is neither an existing instance to
    // remove nor a request for the engine to equip a newly added object.
    // Resolve the actual instance before removing an equipped item.
    ExtraDataList* pExtraDataList = nullptr;
    if (arEntry.Count < 0 && arEntry.IsWorn())
    {
        const auto* pChanges = GetContainerChanges();
        if (!pActor || !pChanges || !pChanges->entries)
            return false;
        for (auto* pEntry : *pChanges->entries)
        {
            if (!pEntry || pEntry->form != pObject || !pEntry->dataList)
                continue;
            for (auto* pList : *pEntry->dataList)
            {
                if (!pList)
                    continue;
                Inventory::Entry existing{};
                existing.BaseId = id;
                existing.Count = 1;
                GetItemFromExtraData(existing, pList);
                if (!existing.CanBeMerged(arEntry))
                    continue;
                if (pExtraDataList || existing.Count < -arEntry.Count)
                    return false;
                pExtraDataList = pList;
            }
        }
    }
    if (arEntry.Count > 0 && arEntry.IsWorn() && (!pActor || !EquipManager::Get()))
        return false;

    ScopedInventoryOverride inventoryOverride;
    ScopedEquipOverride equipOverride;
    if (arEntry.Count < 0 && arEntry.IsWorn() && !pExtraDataList)
        return false;

    if (arEntry.Count > 0)
    {
        AddObjectToContainer(pObject, nullptr, arEntry.Count, nullptr);
        if (arEntry.IsWorn())
        {
            auto* pHand = arEntry.ExtraWornLeft && !arEntry.ExtraWorn ? DefaultObjectManager::Get().leftEquipSlot : DefaultObjectManager::Get().rightEquipSlot;
            auto* pSlot = pObject->formType == FormType::Weapon ? pHand : nullptr;
            EquipManager::Get()->Equip(pActor, pObject, nullptr, arEntry.Count, pSlot, false, true, false, true);
        }
    }
    else
        RemoveItem(pObject, -arEntry.Count, ITEM_REMOVE_REASON::kRemove, pExtraDataList, nullptr);

    UpdateItemList(nullptr);
    const auto observed = read();
    const int32_t after = observed.GetEntryCountById(id);
    if (!Gardner::UnambiguousStack(observed, id, pActor != nullptr) || after != expected)
    {
        spdlog::warn("Stack verification on {:X} for {:X} expected {} observed {}", formID, pObject->formID, expected, after);
        return false;
    }
    return true;
}

void TESObjectREFR::UpdateItemList(TESForm* pUnkForm) noexcept
{
    TP_THIS_FUNCTION(TUpdateItemList, void, TESObjectREFR, TESForm*);
    POINTER_SKYRIMSE(TUpdateItemList, updateItemList, 52849);
    TiltedPhoques::ThisCall(updateItemList, this, pUnkForm);
}

bool TESObjectREFR::Activate(TESObjectREFR* apActivator, uint8_t aUnk1, TESBoundObject* aObjectToGet, int32_t aCount, char aDefaultProcessing) noexcept
{
    ScopedActivateOverride _;

    return TiltedPhoques::ThisCall(RealActivate, this, apActivator, aUnk1, aObjectToGet, aCount, aDefaultProcessing);
}

void TESObjectREFR::EnableImpl() noexcept
{
    TP_THIS_FUNCTION(TEnableImpl, void, TESObjectREFR, bool aResetInventory);

    POINTER_SKYRIMSE(TEnableImpl, s_enable, 19800);

    TiltedPhoques::ThisCall(s_enable, this, false);
}

bool TESObjectREFR::GetAnimationVariableBool(BSFixedString* apVariableName) noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(bool, ObjectReference, GetAnimationVariableBool, BSFixedString*);

    return s_pGetAnimationVariableBool(this, apVariableName);
}

uint32_t TESObjectREFR::GetAnimationVariableInt(BSFixedString* apVariableName) noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(uint32_t, ObjectReference, GetAnimationVariableInt, BSFixedString*);

    return s_pGetAnimationVariableInt(this, apVariableName);
}

bool TESObjectREFR::SendAnimationEvent(BSFixedString* apEventName) noexcept
{
    return animationGraphHolder.SendAnimationEvent(apEventName);
}

// What the player of this game used last
static std::atomic<uint32_t> s_lastUsed{0};

bool TP_MAKE_THISCALL(HookActivate, TESObjectREFR, TESObjectREFR* apActivator, uint8_t aUnk1, TESBoundObject* apObjectToGet, int32_t aCount, char aDefaultProcessing)
{
    Actor* pActivator = Cast<Actor>(apActivator);

    // A partner's avatar has pockets that a thief could reach into. What is in there is only for show, but taken out it would
    // be real. Whatever somebody put in would be gone with the avatar.
    if (auto* pAvatar = Cast<Actor>(apThis); pAvatar && pAvatar->GetExtension()->IsRemotePlayer())
        return false;

    // The horse of another party is only shown under its rider. Nobody here can mount or search it. A stand-in would answer
    // like the real one and move this player's quest on, far away from where it belongs.
    if (auto* pShown = Cast<Actor>(apThis); pShown && !pShown->GetExtension()->IsPlayer() &&
        (pShown->GetExtension()->IsOutsider() || (pShown->GetExtension()->IsStandIn() && !pShown->IsDead())))
    {
        // This player has the same companion, and the two look alike.
        if (pShown->GetExtension()->IsBeside() && pActivator && pActivator->formID == 0x14)
            Utils::ShowHudMessage("This one travels with your partner.");
        // Without a word it looks like a broken quest.
        else if (pShown->GetExtension()->IsStandIn() && !pShown->IsMount() && pActivator && pActivator->formID == 0x14)
            World::Get().ctx().at<HelpService>().Meet(pShown);
        return false;
    }
    // The body of a copy opens as soon as it holds what its owner's one does. Nobody finds a second roll in it.
    if (auto* pBody = Cast<Actor>(apThis); pBody && pBody->IsDead() && !pBody->GetExtension()->IsPlayer() &&
        (pBody->GetExtension()->IsStandIn() || pBody->GetExtension()->IsReplica()) && !InventoryService::MaySearch(pBody, pActivator && pActivator->formID == 0x14))
        return false;

    // No save holds a horse that only the partner's game has. Whoever saved in its saddle would later sit on nothing.
    if (auto* pHorse = Cast<Actor>(apThis); pHorse && pActivator && pActivator->formID == 0x14 && pHorse->IsMount() && !pHorse->IsDead() && pHorse->GetExtension()->IsReplica())
    {
        Utils::ShowHudMessage("Only your partner can ride this horse.");
        return false;
    }
    if (auto* pHorse = Cast<Actor>(apThis); pHorse && pActivator && pActivator->formID == 0x14 && pHorse->IsMount() && !pHorse->IsDead() &&
        World::Get().GetCharacterService().HasRider(pHorse))
    {
        Utils::ShowHudMessage("Your partner is riding this horse.");
        return false;
    }

    if (auto* pOther = Cast<Actor>(apThis); pOther && pActivator && pActivator->formID == 0x14 && !World::Get().GetStoryService().MayTalk(pOther))
        return false;
    if (pActivator && pActivator->formID == 0x14 && !InventoryService::MayOpen(apThis))
        return false;
    if (pActivator && pActivator->formID == 0x14 && HomeService::LetOut(apThis))
        return false;

    if (pActivator && pActivator->formID == 0x14)
        s_lastUsed = apThis->formID;

    // Only this game's own people use something here. A partner's double repeats what already happened in their game.
    if (pActivator && pActivator->GetExtension()->IsLocal() && !ScopedActivateOverride::IsOverriden() && apThis->baseForm && !apThis->IsTemporary())
        World::Get().GetRunner().Trigger(ActivateEvent(ObjectService::Look(apThis), pActivator->formID));

    return TiltedPhoques::ThisCall(RealActivate, apThis, apActivator, aUnk1, apObjectToGet, aCount, aDefaultProcessing);
}

void TP_MAKE_THISCALL(HookAddInventoryItem, TESObjectREFR, TESBoundObject* apItem, ExtraDataList* apExtraData, int32_t aCount, TESObjectREFR* apOldOwner)
{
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
        QueueReferenceInventoryChange(std::move(event), apOldOwner);
    }

    spdlog::debug("Adding inventory item {:X} to {:X}", apItem->formID, apThis->formID);

    TiltedPhoques::ThisCall(RealAddInventoryItem, apThis, apItem, apExtraData, aCount, apOldOwner);
}

BSPointerHandle<TESObjectREFR>*
TP_MAKE_THISCALL(HookRemoveInventoryItem, TESObjectREFR, BSPointerHandle<TESObjectREFR>* apResult, TESBoundObject* apItem, int32_t aCount, ITEM_REMOVE_REASON aReason, ExtraDataList* apExtraList, TESObjectREFR* apMoveToRef, const NiPoint3* apDropLoc, const NiPoint3* apRotate)
{
    if (!ScopedInventoryOverride::IsOverriden() && apThis->formID != 0x14 && apItem && aCount > 0)
    {
        auto& modSystem = World::Get().GetModSystem();

        Inventory::Entry item{};
        modSystem.GetServerModId(apItem->formID, item.BaseId);

        if (apExtraList)
        {
            ScopedExtraDataOverride _;
            apThis->GetItemFromExtraData(item, apExtraList);
        }

        item.Count = -aCount;

        InventoryChangeEvent event(apThis->formID, std::move(item));
        event.Base = apItem->formID;
        QueueReferenceInventoryChange(std::move(event), apMoveToRef);
    }

    spdlog::debug("Removing inventory item {:X} from {:X}", apItem->formID, apThis->formID);

    ScopedEquipOverride _;

    return TiltedPhoques::ThisCall(RealRemoveInventoryItem, apThis, apResult, apItem, aCount, aReason, apExtraList, apMoveToRef, apDropLoc, apRotate);
}

void TP_MAKE_THISCALL(HookRotateX, TESObjectREFR, float aAngle)
{
    if (apThis->formType == Actor::Type)
    {
        const auto pActor = static_cast<Actor*>(apThis);
        // Corpses must be free to rotate during the engine's ragdoll transition.
        if (pActor->GetExtension()->NetworkMotion())
            return;
    }

    return TiltedPhoques::ThisCall(RealRotateX, apThis, aAngle);
}

void TP_MAKE_THISCALL(HookRotateY, TESObjectREFR, float aAngle)
{
    if (apThis->formType == Actor::Type)
    {
        const auto pActor = static_cast<Actor*>(apThis);
        // Corpses must be free to rotate during the engine's ragdoll transition.
        if (pActor->GetExtension()->NetworkMotion())
            return;
    }

    return TiltedPhoques::ThisCall(RealRotateY, apThis, aAngle);
}

void TP_MAKE_THISCALL(HookRotateZ, TESObjectREFR, float aAngle)
{
    if (apThis->formType == Actor::Type)
    {
        const auto pActor = static_cast<Actor*>(apThis);
        // Corpses must be free to rotate during the engine's ragdoll transition.
        if (pActor->GetExtension()->NetworkMotion())
            return;
    }

    return TiltedPhoques::ThisCall(RealRotateZ, apThis, aAngle);
}

void TP_MAKE_THISCALL(HookLockChange, TESObjectREFR)
{
    TiltedPhoques::ThisCall(RealLockChange, apThis);

    // Keys and quest scripts turn locks as well, and those are each player's own business. A pick is what turns the lock
    // that the player here has just tried, while its menu is open.
    if (apThis->formID != s_lastUsed)
        return;
    const auto* pLock = apThis->GetLock();
    const auto* pUI = UI::Get();
    if (pLock && !pLock->IsLocked() && pUI && pUI->GetMenuOpen(BSFixedString("Lockpicking Menu")))
        World::Get().GetRunner().Trigger(LockChangeEvent(apThis->formID));
}

static TiltedPhoques::Initializer s_objectReferencesHooks(
    []()
    {
        POINTER_SKYRIMSE(TLockChange, s_lockChange, 19512);
        // POINTER_SKYRIMSE(TSetLeveledCreature, s_SetLeveledCreature, 20231);
        POINTER_SKYRIMSE(TRotate, s_rotateX, 19787);
        POINTER_SKYRIMSE(TRotate, s_rotateY, 19788);
        POINTER_SKYRIMSE(TRotate, s_rotateZ, 19789);
        POINTER_SKYRIMSE(TActivate, s_activate, 19796);
        POINTER_SKYRIMSE(TAddInventoryItem, s_addInventoryItem, 19708);
        POINTER_SKYRIMSE(TRemoveInventoryItem, s_removeInventoryItem, 19689);

        RealLockChange = s_lockChange.Get();
        // RealSetLeveledCreature = s_SetLeveledCreature.Get();
        RealRotateX = s_rotateX.Get();
        RealRotateY = s_rotateY.Get();
        RealRotateZ = s_rotateZ.Get();
        RealActivate = s_activate.Get();
        RealAddInventoryItem = s_addInventoryItem.Get();
        RealRemoveInventoryItem = s_removeInventoryItem.Get();

        TP_HOOK(&RealLockChange, HookLockChange);
        // TP_HOOK(&RealSetLeveledCreature, HookSetLeveledCreature);
        TP_HOOK(&RealRotateX, HookRotateX);
        TP_HOOK(&RealRotateY, HookRotateY);
        TP_HOOK(&RealRotateZ, HookRotateZ);
        TP_HOOK(&RealActivate, HookActivate);
        TP_HOOK(&RealAddInventoryItem, HookAddInventoryItem);
        TP_HOOK(&RealRemoveInventoryItem, HookRemoveInventoryItem);
    });
