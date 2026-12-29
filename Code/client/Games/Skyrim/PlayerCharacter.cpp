#include <PlayerCharacter.h>
#include <Games/ActorExtension.h>

#include <Structs/Skyrim/AnimationGraphDescriptor_Master_Behavior.h>
#include <Structs/Skyrim/AnimationGraphDescriptor_VampireLordBehavior.h>

#include <Games/Overrides.h>

#include <Events/BeastFormChangeEvent.h>
#include <Events/AddExperienceEvent.h>
#include <Events/SetWaypointEvent.h>
#include <Events/RemoveWaypointEvent.h>

#include <World.h>

#include <Games/Skyrim/Forms/ActorValueInfo.h>
#include <Games/ActorExtension.h>
#include <Games/TES.h>
#include <Forms/TESFaction.h>
#include <Forms/TESQuest.h>
#include <Forms/TESRace.h>
#include <Services/PapyrusService.h>
#include <Gardner/PlainBag.h>
#include <Gardner/Recovery.h>
#include <Games/References.h>
#include <Forms/TESWorldSpace.h>

#include <Forms/TESObjectCELL.h>
#include <Games/Skyrim/CellRespawnOverrides.h>

#include <ModCompat/BehaviorVar.h>

int32_t PlayerCharacter::LastUsedCombatSkill = -1;

TP_THIS_FUNCTION(TPickUpObject, char, PlayerCharacter, TESObjectREFR* apObject, int32_t aCount, bool aUnk1, bool aUnk2);
TP_THIS_FUNCTION(TSetBeastForm, void, void, void* apUnk1, void* apUnk2, bool aEntering);
TP_THIS_FUNCTION(TAddSkillExperience, void, PlayerCharacter, int32_t aSkill, float aExperience);
TP_THIS_FUNCTION(TCalculateExperience, bool, int32_t, float* aFactor, float* aBonus, float* aUnk1, float* aUnk2);
TP_THIS_FUNCTION(TSetWaypoint, void, PlayerCharacter, NiPoint3* apPosition, TESWorldSpace* apWorldSpace);
TP_THIS_FUNCTION(TRemoveWaypoint, void, PlayerCharacter);

static TPickUpObject* RealPickUpObject = nullptr;
static TSetBeastForm* RealSetBeastForm = nullptr;
static TAddSkillExperience* RealAddSkillExperience = nullptr;
static TCalculateExperience* RealCalculateExperience = nullptr;
static TSetWaypoint* RealSetWaypoint = nullptr;
static TRemoveWaypoint* RealRemoveWaypoint = nullptr;

PlayerCharacter* PlayerCharacter::Get() noexcept
{
    POINTER_SKYRIMSE(PlayerCharacter*, s_character, 401069);

    return *s_character.Get();
}

const GameArray<TintMask*>& PlayerCharacter::GetTints() const noexcept
{
    if (overlayTints)
        return *overlayTints;

    return baseTints;
}

bool PlayerCharacter::SetGodMode(bool aSet) noexcept
{
    POINTER_SKYRIMSE(bool, bGodMode, 404238);
    const bool previous = *bGodMode.Get();
    *bGodMode.Get() = aSet;
    return previous;
}

std::optional<int32_t> PlayerCharacter::CountPlain(const uint32_t aBase) const noexcept
{
    const auto bag = Gardner::ReadBag(GetContainer(), GetContainerChanges());
    const auto item = bag.find(aBase);
    if (item == bag.end())
        return 0;
    if (!item->second.Plain || item->second.Count < 0 || item->second.Count > std::numeric_limits<int32_t>::max())
        return std::nullopt;
    return static_cast<int32_t>(item->second.Count);
}

bool PlayerCharacter::LosePlain(const uint32_t aBase, const int32_t aCount) noexcept
{
    auto* pItem = Cast<TESBoundObject>(TESForm::GetById(aBase));
    const auto before = CountPlain(aBase);
    if (!pItem || aCount <= 0 || !before || *before < aCount)
        return false;
    ScopedInventoryOverride inventory;
    ScopedEquipOverride equipment;
    RemoveItem(pItem, aCount, ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
    UpdateItemList(nullptr);
    return CountPlain(aBase) == *before - aCount;
}

void PlayerCharacter::SetDifficulty(const int32_t aDifficulty, bool aForceUpdate, bool aExpectGameDataLoaded) noexcept
{
    if (aDifficulty > 5 || aDifficulty < 0)
        return;

    int32_t* difficultySetting = Settings::GetDifficulty();
    *difficultySetting = difficulty = aDifficulty;
}

void PlayerCharacter::AddSkillExperience(int32_t aSkill, float aExperience) noexcept
{
    Skills::Skill skill = Skills::GetSkillFromActorValue(aSkill);
    float oldExperience = GetSkillExperience(skill);

    ScopedExperienceOverride _;

    TiltedPhoques::ThisCall(RealAddSkillExperience, this, aSkill, aExperience);

    float newExperience = GetSkillExperience(skill);
    float deltaExperience = newExperience - oldExperience;

    spdlog::debug("Added {} experience to skill {}", deltaExperience, aSkill);
}

// Which cell a position of the place this player is in belongs to, if it is loaded
TESObjectCELL* PlayerCharacter::GetCellAround(const NiPoint3& acPosition) const noexcept
{
    TESObjectCELL* pCell = parentCell;
    if (auto* pWorldSpace = GetWorldSpace())
    {
        const auto grid = GridCellCoords::CalculateGridCellCoords(acPosition.x, acPosition.y);
        pCell = ModManager::Get()->GetCellFromCoordinates(grid.X, grid.Y, pWorldSpace, false);
    }
    return pCell && pCell->IsAttached() ? pCell : nullptr;
}

NiPoint3 PlayerCharacter::RespawnPlayer(const NiPoint3* apPoint) noexcept
{
    // Make bleedout state recoverable
    SetNoBleedoutRecovery(false);

    DispelAllSpells();

    // Only somebody without any health gets up when it comes back. A teammate's spell may have healed them already.
    if (GetActorValue(ActorValueInfo::kHealth) > 0.f)
        ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, 0);

    // Reset health to max
    // TODO(cosideci): there's a cleaner way to do this
    ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, 1000000);

    if (auto* pOwnCell = apPoint ? GetCellAround(*apPoint) : nullptr)
    {
        MoveTo(pOwnCell, *apPoint);
        SetNoBleedoutRecovery(true);
        return *apPoint;
    }

    TESObjectCELL* pCell = nullptr;

    if (GetWorldSpace())
    {
        // TP to Whiterun temple when killed in world space
        TES* pTes = TES::Get();
        pCell = ModManager::Get()->GetCellFromCoordinates(pTes->centerGridX, pTes->centerGridY, GetWorldSpace(), false);
    }
    else
    {
        // TP to start of cell when killed in an interior
        pCell = GetSaveParentCell();
    }

    NiPoint3 pos{};
    NiPoint3 rot{};

    if (!pCell)
    {
        SetNoBleedoutRecovery(true);
        return pos;
    }

    // If we find an override position for this respawn cell, we will use that instead of COC.
    if (!CellRespawnOverrides::GetRespawnPos(pCell, pos))
    {
        pCell->GetCOCPlacementInfo(&pos, &rot, true);
        // Hundreds of cells have no marker. Then they get up where they are.
        if (pos == glm::vec3{})
        {
            pCell = parentCell;
            pos = position;
        }
    }

    MoveTo(pCell, pos);

    // Make bleedout state unrecoverable again for when the player goes down the next time
    SetNoBleedoutRecovery(true);

    return pos;
}

// The only quests of the game that mark their player as essential, through an alias. Each of them ends a defeat in a
// script of its own: a brawl, the rampage of the Companions and a fall in Apocrypha.
TESQuest* PlayerCharacter::GetProtectingQuest() const noexcept
{
    const void* isRunning = World::Get().ctx().at<PapyrusService>().Get("Quest", "IsRunning");
    if (!isRunning)
        return nullptr;
    const PapyrusFunction<bool, TESQuest> running(isRunning);
    const auto protects = [&](uint32_t aQuest, uint32_t aAlias) -> TESQuest*
    {
        auto* pQuest = Cast<TESQuest>(TESForm::GetById(aQuest));
        return pQuest && running(pQuest) && pQuest->GetAliasedRef(aAlias) == this ? pQuest : nullptr;
    };
    if (auto* pBrawl = protects(0x47AE6, 352))
        return pBrawl;
    if (auto* pRampage = protects(0xAEBFE, 0))
        return pRampage;
    // This quest runs all the time. Its alias holds the player only while a black book has them.
    auto* pMods = ModManager::Get();
    auto* pDlc = pMods ? pMods->GetByName("Dragonborn.esm") : nullptr;
    return pDlc && pDlc->IsLoaded() ? protects(pDlc->GetFormId(0x16E21), 0) : nullptr;
}

namespace
{
// The factions that keep a crime ledger for this save. Raven Rock's comes with Dragonborn.
std::array<TESFaction*, 10> LocalHolds() noexcept
{
    constexpr uint32_t holds[]{0x28170, 0x267E3, 0x29DB0, 0x2816D, 0x2816E, 0x2816C, 0x2816B, 0x267EA, 0x2816F};
    std::array<TESFaction*, 10> found{};
    size_t count = 0;
    for (uint32_t hold : holds)
        found[count++] = Cast<TESFaction>(TESForm::GetById(hold));
    if (auto* pMods = ModManager::Get())
        if (auto* pDlc = pMods->GetByName("Dragonborn.esm"); pDlc && pDlc->IsLoaded())
            found[count] = Cast<TESFaction>(TESForm::GetById(pDlc->GetFormId(0x18279)));
    return found;
}
}

// Skyrim's own scripts settle a crime in three steps: the gold, the hold's hostility, the alarm. A hold
// that keeps the second one still attacks this player on sight, with nothing left to pay.
uint32_t PlayerCharacter::EndLeftoverHostility() noexcept
{
    if (this != Get() || !GetExtension()->IsLocalPlayer())
        return 0;
    // A beast form turns every hold hostile on purpose and ends that itself.
    if (!race || race->formID == 0xCDD84 || race->formID == 0x200283A)
        return 0;

    const auto& vm = World::Get().ctx().at<PapyrusService>();
    const void* getOther = vm.Get("Faction", "GetCrimeGoldNonViolent");
    const void* getViolent = vm.Get("Faction", "GetCrimeGoldViolent");
    const void* setEnemy = vm.Get("Faction", "SetPlayerEnemy");
    const void* isRunning = vm.Get("Quest", "IsRunning");
    if (!getOther || !getViolent || !setEnemy || !isRunning)
    {
        spdlog::warn("Hold hostility check unavailable: missing native");
        return 0;
    }

    // To Kill an Empire makes Solitude hostile without a fine. Leave that to the quest.
    constexpr uint32_t kSolitude = 0x29DB0;
    auto* pEscape = Cast<TESQuest>(TESForm::GetById(0x1EA58));
    const bool escaping = pEscape && PapyrusFunction<bool, TESQuest>(isRunning)(pEscape);

    const PapyrusFunction<int32_t, TESFaction> violent(getViolent), other(getOther);
    const PapyrusFunction<void, TESFaction, bool> setHostile(setEnemy);
    uint32_t ended = 0;
    for (auto* pHold : LocalHolds())
    {
        if (!pHold || !pHold->IsPlayerEnemy() || (escaping && pHold->formID == kSolitude))
            continue;
        if (violent(pHold) > 0 || other(pHold) > 0)
            continue;
        setHostile(pHold, false);
        if (pHold->IsPlayerEnemy())
            spdlog::warn("Hold {:X} stayed hostile without a bounty", pHold->formID);
        else
            ++ended;
    }
    if (ended)
        spdlog::info("Ended leftover hostility in {} holds without a bounty", ended);
    return ended;
}

// A whole castle can turn on this player within a moment. Only the hold's ledger and the last talk can tell why.
void PlayerCharacter::NoteHostility() const noexcept
{
    static uint32_t s_known{};
    static uint64_t s_next{};
    auto& world = World::Get();
    const uint64_t now = world.GetTick();
    if (now < s_next)
        return;
    s_next = now + 1000;

    const void* getFine = world.ctx().at<PapyrusService>().Get("Faction", "GetCrimeGold");
    const auto holds = LocalHolds();
    for (size_t i = 0; i != holds.size(); ++i)
    {
        const bool enemy = holds[i] && holds[i]->IsPlayerEnemy();
        if (enemy == ((s_known >> i & 1) != 0))
            continue;
        s_known ^= 1u << i;
        const int32_t fine = holds[i] && getFine ? PapyrusFunction<int32_t, TESFaction>(getFine)(holds[i]) : 0;
        spdlog::info("Hold {:X} is hostile to this player: {}, fine {}, last talk with {:X}", holds[i] ? holds[i]->formID : 0, enemy, fine,
                     world.GetStoryService().SpokeWith(now, 60000));
    }
}

Vector<PlayerCharacter::Trouble> PlayerCharacter::GetTroubles() const noexcept
{
    const void* getFine = World::Get().ctx().at<PapyrusService>().Get("Faction", "GetCrimeGold");
    Vector<Trouble> troubles;
    for (auto* pHold : LocalHolds())
    {
        const Trouble trouble{pHold ? pHold->formID : 0, pHold && pHold->IsPlayerEnemy(), pHold && getFine ? PapyrusFunction<int32_t, TESFaction>(getFine)(pHold) : 0};
        if (trouble.Hostile || trouble.Fine)
            troubles.push_back(trouble);
    }
    return troubles;
}

void PlayerCharacter::ForgiveLocalBounties() noexcept
{
    if (this != Get() || !GetExtension()->IsLocalPlayer())
        return;

    // Native Faction getters and setters operate on this save's own ledgers.
    // Never pay, jail, confiscate, change factions or invoke these for a replica.
    const auto& vm = World::Get().ctx().at<PapyrusService>();
    const void* getOther = vm.Get("Faction", "GetCrimeGoldNonViolent");
    const void* getViolent = vm.Get("Faction", "GetCrimeGoldViolent");
    const void* clearOther = vm.Get("Faction", "SetCrimeGold");
    const void* clearViolent = vm.Get("Faction", "SetCrimeGoldViolent");
    if (!getOther || !getViolent || !clearOther || !clearViolent)
    {
        spdlog::warn("Bounty recovery unavailable: missing Faction native");
        return;
    }

    uint32_t cleared = 0;
    bool outstanding = false;
    for (auto* pHold : LocalHolds())
    {
        if (!pHold)
            continue;
        const auto read = [&](bool aViolent)
        {
            return PapyrusFunction<int32_t, TESFaction>(aViolent ? getViolent : getOther)(pHold);
        };
        const auto clear = [&](bool aViolent)
        {
            PapyrusFunction<void, TESFaction, int32_t> setter(aViolent ? clearViolent : clearOther);
            setter(pHold, 0);
        };
        if (Gardner::ForgiveBounty(read, clear))
            ++cleared;
        else if (read(true) > 0 || read(false) > 0)
        {
            outstanding = true;
            spdlog::warn("Bounty remained after local recovery for hold {:X}", pHold->formID);
        }
    }
    EndLeftoverHostility();

    // A party witness can have a live alarm with no personal bounty at
    // all. Run this once at confirmed local recovery, never on a guest.
    if (!outstanding)
    {
        if (const auto* alarm = vm.Get("Actor", "StopCombatAlarm"))
        {
            PapyrusFunction<void, Actor> stop(alarm);
            stop(this);
            spdlog::info("Ended local combat alarm on recovery");
        }
    }
    if (cleared)
        spdlog::info("Cleared {} local hold bounties on recovery", cleared);
}

void PlayerCharacter::PayCrimeGoldToAllFactions() noexcept
{
    // Yes, yes, this isn't great, but there's no "pay fines everywhere" function
    const uint32_t crimeFactionIds[]{0x28170, 0x267E3, 0x29DB0, 0x2816D, 0x2816e, 0x2816C, 0x2816B, 0x267EA, 0x2816F, 0x4018279};

    for (uint32_t crimeFactionId : crimeFactionIds)
    {
        TESFaction* pCrimeFaction = Cast<TESFaction>(TESForm::GetById(crimeFactionId));
        if (!pCrimeFaction)
        {
            spdlog::error("This isn't a crime faction! {:X}", crimeFactionId);
            continue;
        }

        PayFine(pCrimeFaction, false, false);
    }
}

void PlayerCharacter::SetWaypoint(NiPoint3* apPosition, TESWorldSpace* apWorldSpace) noexcept
{
    return TiltedPhoques::ThisCall(RealSetWaypoint, this, apPosition, apWorldSpace);
}

void PlayerCharacter::RemoveWaypoint() noexcept
{
    return TiltedPhoques::ThisCall(RealRemoveWaypoint, this);
}

bool PlayerCharacter::IsSleepingOrWaiting() const noexcept
{
    TP_THIS_FUNCTION(TIsSleepingOrWaiting, bool, const PlayerCharacter);
    POINTER_SKYRIMSE(TIsSleepingOrWaiting, s_isSleepingOrWaiting, 40413);
    return TiltedPhoques::ThisCall(s_isSleepingOrWaiting, this);
}

char TP_MAKE_THISCALL(HookPickUpObject, PlayerCharacter, TESObjectREFR* apObject, int32_t aCount, bool aUnk1, bool aUnk2)
{
    // A local pickup remains personal. Never broadcast a second copy into other players' bags.
    ScopedInventoryOverride _;

    return TiltedPhoques::ThisCall(RealPickUpObject, apThis, apObject, aCount, aUnk1, aUnk2);
}

void TP_MAKE_THISCALL(HookSetBeastForm, void, void* apUnk1, void* apUnk2, bool aEntering)
{
    if (!aEntering)
    {
        PlayerCharacter::Get()->GetExtension()->GraphDescriptorHash = BehaviorVar::GetHumanoidHash();
        World::Get().GetRunner().Trigger(BeastFormChangeEvent());
    }

    TiltedPhoques::ThisCall(RealSetBeastForm, apThis, apUnk1, apUnk2, aEntering);
}

void TP_MAKE_THISCALL(HookAddSkillExperience, PlayerCharacter, int32_t aSkill, float aExperience)
{
    // TODO: armor skills? sneak?
    static const Set<int32_t> combatSkills{ActorValueInfo::kAlteration, ActorValueInfo::kConjuration, ActorValueInfo::kDestruction, ActorValueInfo::kIllusion, ActorValueInfo::kRestoration, ActorValueInfo::kOneHanded, ActorValueInfo::kTwoHanded, ActorValueInfo::kMarksman, ActorValueInfo::kBlock};

    Skills::Skill skill = Skills::GetSkillFromActorValue(aSkill);
    float oldExperience = apThis->GetSkillExperience(skill);

    TiltedPhoques::ThisCall(RealAddSkillExperience, apThis, aSkill, aExperience);

    float newExperience = apThis->GetSkillExperience(skill);
    float deltaExperience = newExperience - oldExperience;

    spdlog::debug("Skill (AVI): {}, experience: {}", aSkill, deltaExperience);

    if (combatSkills.contains(aSkill))
    {
        spdlog::debug("Set new last used combat skill to {}.", aSkill);
        PlayerCharacter::LastUsedCombatSkill = aSkill;

        World::Get().GetRunner().Trigger(AddExperienceEvent(deltaExperience));
    }
}

bool TP_MAKE_THISCALL(HookCalculateExperience, int32_t, float* aFactor, float* aBonus, float* aUnk1, float* aUnk2)
{
    bool result = TiltedPhoques::ThisCall(RealCalculateExperience, apThis, aFactor, aBonus, aUnk1, aUnk2);

    if (ScopedExperienceOverride::IsOverriden())
    {
        *aFactor = 1.f;
        *aBonus = 0.f;
    }

    return result;
}

void TP_MAKE_THISCALL(HookSetWaypoint, PlayerCharacter, NiPoint3* apPosition, TESWorldSpace* apWorldSpace)
{
    // apWorldSpace is the map's worldspace, or its cell on an interior map. A waypoint without one can't be placed
    // by the other players. It still replaces the native marker, so the earlier shared pin has to go.
    if (apPosition && apWorldSpace)
    {
        Vector3_NetQuantize position{};
        position.x = apPosition->x;
        position.y = apPosition->y;
        position.z = apPosition->z;
        World::Get().GetRunner().Trigger(SetWaypointEvent(position, apWorldSpace->formID));
    }
    else
        World::Get().GetRunner().Trigger(RemoveWaypointEvent());

    return TiltedPhoques::ThisCall(RealSetWaypoint, apThis, apPosition, apWorldSpace);
}

void TP_MAKE_THISCALL(HookRemoveWaypoint, PlayerCharacter)
{
    World::Get().GetRunner().Trigger(RemoveWaypointEvent());

    return TiltedPhoques::ThisCall(RealRemoveWaypoint, apThis);
}

static TiltedPhoques::Initializer s_playerCharacterHooks(
    []()
    {
        POINTER_SKYRIMSE(TPickUpObject, s_pickUpObject, 40533);
        POINTER_SKYRIMSE(TSetBeastForm, s_setBeastForm, 55497);
        POINTER_SKYRIMSE(TAddSkillExperience, s_addSkillExperience, 40488);
        POINTER_SKYRIMSE(TCalculateExperience, s_calculateExperience, 27244);
        POINTER_SKYRIMSE(TSetWaypoint, s_setWaypoint, 40535);
        POINTER_SKYRIMSE(TRemoveWaypoint, s_removeWaypoint, 40536);

        RealPickUpObject = s_pickUpObject.Get();
        RealSetBeastForm = s_setBeastForm.Get();
        RealAddSkillExperience = s_addSkillExperience.Get();
        RealCalculateExperience = s_calculateExperience.Get();
        RealSetWaypoint = s_setWaypoint.Get();
        RealRemoveWaypoint = s_removeWaypoint.Get();

        TP_HOOK(&RealPickUpObject, HookPickUpObject);
        TP_HOOK(&RealSetBeastForm, HookSetBeastForm);
        TP_HOOK(&RealAddSkillExperience, HookAddSkillExperience);
        TP_HOOK(&RealCalculateExperience, HookCalculateExperience);
        TP_HOOK(&RealSetWaypoint, HookSetWaypoint);
        TP_HOOK(&RealRemoveWaypoint, HookRemoveWaypoint);
    });
