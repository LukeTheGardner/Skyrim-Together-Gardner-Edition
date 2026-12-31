#include <TiltedOnlinePCH.h>

#include <Services/StoryService.h>
#include <Services/CharacterService.h>
#include <Services/OverlayService.h>
#include <Services/PapyrusService.h>
#include <Services/TransportService.h>
#include <Systems/LeveledNpcSystem.h>
#include <Systems/OwnershipSystem.h>

#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/NotifyNpcApart.h>
#include <Messages/RequestNpcNeeds.h>
#include <Messages/RequestOwnershipTransfer.h>

#include <Gardner/Authority.h>
#include <Gardner/Boss.h>
#include <Gardner/Bounty.h>
#include <Gardner/Combat.h>
#include <Gardner/Encounter.h>
#include <Gardner/GeneratedDeaths.h>
#include <Gardner/GeneratedGates.h>
#include <Gardner/GeneratedPeople.h>
#include <Gardner/GeneratedStory.h>
#include <Gardner/GeneratedWanted.h>
#include <Gardner/Homes.h>
#include <Gardner/Need.h>
#include <Gardner/PartyDrop.h>
#include <Gardner/RetiredEncounters.h>
#include <Games/References.h>
#include <Forms/TESFaction.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESGlobal.h>
#include <Forms/TESNPC.h>
#include <Forms/TESQuest.h>
#include <Forms/TESRace.h>
#include <Interface/UI.h>
#include <Games/Misc/MenuTopicManager.h>
#include <PlayerCharacter.h>
#include <Components.h>
#include <World.h>
#include <utility>

namespace
{
// The game's own answer to a question about somebody. If it does not know the question, the answer is no.
template <class... Args> bool Says(World& aWorld, const char* apQuestion, Actor* apActor, Args... aArgs) noexcept
{
    const auto* pNative = aWorld.ctx().at<PapyrusService>().Get("Actor", apQuestion);
    return pNative && PapyrusFunction<bool, Actor, Args...>(pNative)(apActor, aArgs...);
}

Gardner::Bond ReadBond(World& aWorld, const entt::entity aEntity, Actor* apActor) noexcept
{
    const auto* pBase = Cast<TESNPC>(apActor->baseForm);
    // Asking about somebody whose record is not complete yet would reach into nothing.
    const bool ready = apActor->race && !apActor->IsStillLoading();
    Gardner::Bond bond{};
    // Somebody whom a quest of this save has made stays its own while a partner's game runs them.
    bond.Copied = apActor->GetExtension()->IsReplica() && aWorld.all_of<RemoteComponent>(aEntity);
    bond.Essential = apActor->IsEssential() || (pBase && pBase->actorData.IsEssential());
    bond.Named = pBase && (pBase->actorData.IsUnique() || std::binary_search(std::begin(Gardner::Stuck::Tables::Known), std::end(Gardner::Stuck::Tables::Known), apActor->formID));
    bond.Cast = apActor->extraData.Contains(ExtraDataType::AliasInstanceArray) || apActor->extraData.HasQuestObjectAlias();
    // The giants of a camp leave a player alone until somebody comes too close. The only role that these ones ever get is the one
    // of a bounty's or a hunt's target.
    constexpr uint32_t kGiantRace = 0x131F9;
    const bool target = bond.Cast && ready && apActor->race->formID == kGiantRace &&
                        Gardner::CommonKill(apActor->formID, !apActor->GetWorldSpace(), false);
    // The partner's one stands for an enemy who has attacked in a scene here. See SceneFight.
    const auto* pForm = aWorld.valid(aEntity) && aWorld.all_of<RemoteComponent>(aEntity) ? aWorld.try_get<FormIdComponent>(aEntity) : nullptr;
    bond.Enemy = target || (pForm && pForm->SceneFight.Scene) || (ready && Says(aWorld, "IsHostileToActor", apActor, static_cast<Actor*>(PlayerCharacter::Get())));
    bond.Company = ready && Says(aWorld, "IsPlayerTeammate", apActor);
    const auto& stories = aWorld.GetStoryService();
    bond.Early = stories.TooEarly(apActor);
    const auto answer = [&](const Gardner::Story::Check& acCheck) { return stories.Answer(acCheck, apActor->formID); };
    // Two players who have both made up their mind about somebody carry it out together. Whoever has not keeps them alive.
    const bool decided = Gardner::HasDecided(Gardner::Deaths::Decided, Gardner::Deaths::Decisions, apActor->formID, answer);
    bond.Wanted = !bond.Company && (decided || Gardner::IsWanted(Gardner::Deaths::Wanted, apActor->formID, answer));
    bond.Choice = !decided && std::binary_search(std::begin(Gardner::Deaths::Choices), std::end(Gardner::Deaths::Choices), apActor->formID);
    return bond;
}

// Every quest that asks this player for the death of somebody, or of anybody (0)
template <class Use> void EachOrder(const uint32_t aWho, Use&& aUse) noexcept
{
    using namespace Gardner::Deaths;
    for (const auto& row : Wanted)
        if (!aWho || row.Who == aWho)
            aUse(row.Quest);
    for (const auto& row : Decided)
        if (!aWho || row.Who == aWho)
            for (const auto& check : std::span(Decisions).subspan(row.First, row.Count))
                if (check.Asks == Gardner::Story::Fact::Done)
                    aUse(check.About);
}

bool Says(World& aWorld, const char* apQuestion, const TESQuest* apQuest) noexcept
{
    const auto* pNative = aWorld.ctx().at<PapyrusService>().Get("Quest", apQuestion);
    return pNative && PapyrusFunction<bool, TESQuest>(pNative)(apQuest);
}

// Whether a guard's hold still wants this player's gold, or has its guards attack them on sight
bool Owed(World& aWorld, Actor* apGuard, const bool aOnSight) noexcept
{
    const auto& papyrus = aWorld.ctx().at<PapyrusService>();
    const auto* pFaction = papyrus.Get("Actor", "GetCrimeFaction");
    const auto* pGold = papyrus.Get("Faction", "GetCrimeGold");
    const auto* pHold = pFaction ? PapyrusFunction<TESFaction*, Actor>(pFaction)(apGuard) : nullptr;
    if (aOnSight)
        return pHold && pHold->IsPlayerEnemy();
    return pHold && pGold && PapyrusFunction<int32_t, TESFaction>(pGold)(pHold) > 0;
}

// The step before their death is a talk with them. Until then they are a friend, and somebody who stands still can't listen.
bool StaysAwake(const Actor* apActor) noexcept
{
    return std::ranges::find(Gardner::Deaths::Talks, apActor->formID) != std::ranges::end(Gardner::Deaths::Talks);
}

// Whether a scene is going on with somebody that has to do with a quest. Townspeople have small talk of their own. If everybody
// in it is an enemy without a name (aChats), this player alone could end it at any time with an arrow, so no quest needs its end.
bool PlaysStory(World& aWorld, const Actor* apActor, bool& aChats) noexcept
{
    const auto* pScene = apActor->GetCurrentScene();
    auto* pQuest = pScene && pScene->isPlaying ? pScene->owningQuest : nullptr;
    if (!pQuest)
        return false;
    const bool journal = pQuest->type != TESQuest::Type::None && pQuest->type != TESQuest::Type::Miscellaneous;
    if (!journal && pQuest->objectives.Empty() &&
        !std::binary_search(std::begin(Gardner::Story::Tables::Scenes), std::end(Gardner::Story::Tables::Scenes), pScene->formID))
        return false;
    aChats = !pScene->actorIds.Empty();
    for (uint32_t i = 0; aChats && i < pScene->actorIds.length; ++i)
    {
        auto* pOther = Cast<Actor>(pQuest->GetAliasedRef(pScene->actorIds[i]));
        if (!pOther || pOther->IsDead())
            continue;
        const auto* pBase = Cast<TESNPC>(pOther->baseForm);
        aChats = pBase && pOther->race && !pOther->IsStillLoading() && !pOther->GetExtension()->IsPlayer() && !pOther->IsEssential() &&
                 !pBase->actorData.IsEssential() && !pBase->actorData.IsUnique() &&
                 Says(aWorld, "IsHostileToActor", pOther, static_cast<Actor*>(PlayerCharacter::Get()));
    }
    return true;
}

// Whether a quest of this save has given them one of these roles
bool HasRole(const std::span<const Gardner::BossFight> acRoles, const Actor* apActor) noexcept
{
    return std::any_of(acRoles.begin(), acRoles.end(), [apActor](const Gardner::BossFight& acRole)
    {
        auto* pQuest = Cast<TESQuest>(TESForm::GetById(acRole.Quest));
        const auto* pReference = pQuest ? pQuest->GetAliasedRef(acRole.Role) : nullptr;
        return pReference && pReference->formID == apActor->formID;
    });
}

// The wounds and the grudge are from a fight in the other game.
void Recover(Actor* apActor) noexcept
{
    if (auto* pTarget = apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr; pTarget && pTarget->GetExtension()->IsPlayer())
        apActor->StopCombat();
    const float most = apActor->GetActorPermanentValue(ActorValueInfo::kHealth) + apActor->healthModifiers.temporaryModifier;
    if (std::isfinite(most) && apActor->GetActorValue(ActorValueInfo::kHealth) < most)
        apActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, most);
}
}

StoryService::StoryService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_dispatcher(aDispatcher)
    , m_transport(aTransport)
{
    m_updateConnection = m_dispatcher.sink<UpdateEvent>().connect<&StoryService::OnUpdate>(this);
    m_talkConnection = m_dispatcher.sink<UpdateEvent>().connect<&StoryService::BeginTalk>(this);
    m_disconnectedConnection = m_dispatcher.sink<DisconnectedEvent>().connect<&StoryService::OnDisconnected>(this);
    m_apartConnection = m_dispatcher.sink<NotifyNpcApart>().connect<&StoryService::OnNpcApart>(this);
}

bool StoryService::PartWays(const entt::entity aEntity, Actor* apActor, const bool aDeadThere, const uint32_t aStriker) noexcept
{
    if (!apActor || apActor->GetExtension()->IsPlayer() || apActor->IsDead() == aDeadThere)
        return false;
    // A body that a partner's game left here gets up when it does there. One that this save made stays down.
    if (!aDeadThere && apActor->GetExtension()->IsRemoteCorpse())
        return false;
    if (aDeadThere && m_world.GetCharacterService().SeeOff(aEntity, apActor))
        return true;
    const auto bond = ReadBond(m_world, aEntity, apActor);
    // Whoever this player has struck dead is dead in their own save, no matter whose game ran the NPC.
    if (aDeadThere && aStriker && aStriker == m_transport.GetLocalPlayerId() && !bond.Essential && !bond.Early)
        return false;
    if (!(aDeadThere ? Gardner::LivesOn(bond) : Gardner::Matters(bond)))
        return false;

    // Somebody whom a player may spare can be drawn into a partner's fight with them. Only this player's own blow keeps it going here.
    const bool drawnIn = bond.Choice && !Gardner::OwnFight(m_world.get<FormIdComponent>(aEntity).StruckAt, m_world.GetTick());
    // This player may have struck them dead in the last moment of their own turn, or while a partner's game ran them.
    const auto* pOwn = m_world.try_get<LocalComponent>(aEntity);
    const auto* pCopy = m_world.try_get<RemoteComponent>(aEntity);
    const uint32_t shared = pOwn ? pOwn->Id : pCopy ? pCopy->Id : 0;
    m_world.GetCharacterService().KeepOwn(aEntity, apActor, aDeadThere ? Gardner::Encounter::EarlierDeath : Gardner::Encounter::LocalDeath);
    if (!aDeadThere)
    {
        // The partner's one lives on, and this player goes on seeing them.
        if (shared)
            m_world.GetCharacterService().ShowBesideBody(shared, apActor->formID, false);
        return true;
    }
    if (!bond.Enemy || bond.Early || drawnIn)
        Recover(apActor);
    if (bond.Early && !StaysAwake(apActor))
    {
        HoldBack(aEntity, apActor, false);
        Tell(apActor, "fell in a partner's game. In yours they wait until your own quest gets to them.");
    }
    else if (bond.Named || bond.Company || bond.Essential)
        Tell(apActor, "died in a partner's game. In yours they live on.");
    return true;
}

bool StoryService::TooEarly(const Actor* apActor) const noexcept
{
    using namespace Gardner;
    return DiesTooEarly(Deaths::Early, Deaths::Checks, apActor->formID, [this](const Story::Check& acCheck) { return Answer(acCheck); });
}

bool StoryService::FallsLate(Actor* apActor, const FormIdComponent& acForm) const noexcept
{
    // Somebody whom only a partner's save knows is always temporary, so nobody else has to be asked about here.
    if (acForm.Want.Kind != Gardner::Need::Fight || apActor->IsTemporary())
        return false;
    const auto bond = ReadBond(m_world, entt::null, apActor);
    return (!acForm.Friend || bond.Wanted) && Gardner::FallsLate(bond, acForm.Want.Kind);
}

void StoryService::FallNow(const entt::entity aEntity, Actor* apActor, const uint32_t aStriker) const noexcept
{
    auto* pKiller = Killer(aEntity, apActor, aStriker);
    Disown(aEntity, apActor, aStriker);
    // A dragon that is hostile in the air falls from there. Nobody has seen yet how often that happens.
    spdlog::info("Actor {:X} has fallen to the party before and falls here as well, killer {:X}, flight {}, at {} {} {}", apActor->formID, aStriker, apActor->actorState.flags1 >> 18 & 7,
                 apActor->position.x, apActor->position.y, apActor->position.z);
    apActor->Kill(pKiller);
    Tell(apActor, "has already fallen to your party.");
}

// Many quests ask for this player as the killer. An enemy with a part in one of them falls for everybody in the party who
// is in the same place, no matter how far away. Any other kill is only the striker's own.
Actor* StoryService::Killer(const entt::entity aEntity, Actor* apActor, const uint32_t aStriker) const noexcept
{
    auto* pPlayer = PlayerCharacter::Get();
    if (!aStriker || !pPlayer || aStriker == m_transport.GetLocalPlayerId())
        return aStriker ? pPlayer : nullptr;
    const auto bond = ReadBond(m_world, aEntity, apActor);
    const bool there = apActor->parentCell && pPlayer->parentCell && apActor->GetWorldSpace() == pPlayer->GetWorldSpace() &&
                       (pPlayer->GetWorldSpace() || apActor->parentCell == pPlayer->parentCell);
    // A guard after this player counts as an enemy too. Nobody may blame somebody far away for that body.
    const bool blameless = Gardner::WithinReach(apActor->position, pPlayer->position, Gardner::kParticipationRadius) || !Says(m_world, "IsGuard", apActor);
    return bond.Cast && bond.Enemy && there && blameless ? pPlayer : nullptr;
}

// A guard who finds a body in this world may question this player about it and even fine them. The game has a mark of its own
// for bodies that nobody asks about.
void StoryService::Disown(const entt::entity aEntity, Actor* apActor, const uint32_t aStriker) const noexcept
{
    constexpr uint32_t kUnquestionedBody = 0x38C72; // WICorpseWontTriggerScenes
    if (aStriker == m_transport.GetLocalPlayerId())
        return;
    const auto bond = ReadBond(m_world, aEntity, apActor);
    // Skyrim lets some people die only by the player's hand. Here nobody is named as the killer, and the job is done all the same.
    if (const auto* pProtect = bond.Wanted && !bond.Essential ? m_world.ctx().at<PapyrusService>().Get("ActorBase", "SetProtected") : nullptr)
        PapyrusFunction<void, TESNPC, bool>{pProtect}(Cast<TESNPC>(apActor->baseForm), false);
    if (!aStriker)
        return;
    const auto* pFaction = Cast<TESFaction>(TESForm::GetById(kUnquestionedBody));
    if (pFaction && ((bond.Wanted && !bond.Enemy) || Gardner::Faceless(bond, apActor->GetLeveledPick() != nullptr)))
        apActor->SetFactionRank(pFaction, 0);
}

bool StoryService::Survives(const entt::entity aEntity, Actor* apActor) const noexcept
{
    const auto bond = ReadBond(m_world, aEntity, apActor);
    // Somebody who can't die yet goes down on their knees, as after any other blow.
    if (bond.Essential || !(Gardner::LivesOn(bond) || apActor->GetExtension()->IsLent()))
        return false;
    // In the game of the partner who struck it, that blow was deadly. They run the NPC from here on and it dies there.
    if (const auto* pOwner = bond.Company ? nullptr : m_world.try_get<LocalComponent>(aEntity))
    {
        RequestOwnershipTransfer request{};
        request.ServerId = pOwner->Id;
        request.OwnershipEpoch = pOwner->OwnershipEpoch;
        request.Reason = OwnershipReleaseReason::Concede;
        m_transport.Send(request);
    }
    spdlog::info("A partner's last blow does not kill actor {:X} here, travels with this player {}", apActor->formID, bond.Company);
    return true;
}

int32_t StoryService::Answer(const Gardner::Story::Check& acCheck, const uint32_t aSpeaker) const noexcept
{
    using enum Gardner::Story::Fact;
    if (acCheck.Asks == Level || acCheck.Asks == Skill || acCheck.Asks == Rank || acCheck.Asks == Member || acCheck.Asks == Among || acCheck.Asks == Foe)
        return Trait(acCheck, aSpeaker);
    auto* pForm = TESForm::GetById(acCheck.About);
    if (!pForm)
        return 0;
    if (acCheck.Asks == Carries)
    {
        const auto* pPlayer = PlayerCharacter::Get();
        return pPlayer ? static_cast<int32_t>(std::clamp<int64_t>(pPlayer->GetItemCountInInventory(pForm), 0, INT32_MAX)) : 0;
    }
    if (acCheck.Asks == Global)
    {
        const auto* pGlobal = Cast<TESGlobal>(pForm);
        return pGlobal && std::isfinite(pGlobal->f) ? static_cast<int32_t>(std::clamp(pGlobal->f, -1e6f, 1e6f)) : 0;
    }
    if (acCheck.Asks == Person)
    {
        // Somebody whose level the game picks has a record of their own. The lines ask for the one whom it was made from.
        const auto* pSpeaker = aSpeaker ? Cast<TESObjectREFR>(TESForm::GetById(aSpeaker)) : nullptr;
        return pSpeaker && (pSpeaker->baseForm == pForm || LeveledNpcSystem::GetOriginalBase(Cast<Actor>(TESForm::GetById(aSpeaker))) == pForm);
    }
    auto* pQuest = Cast<TESQuest>(pForm);
    if (!pQuest)
        return 0;
    switch (acCheck.Asks)
    {
    case Done: return pQuest->IsStageDone(acCheck.Stage);
    case Stage: return pQuest->currentStage;
    case Running: return Says(m_world, "IsRunning", pQuest);
    case Completed: return Says(m_world, "IsCompleted", pQuest);
    case Filled: return pQuest->GetAliasedRef(acCheck.Stage) != nullptr;
    case Speaker:
    {
        const auto* pRole = aSpeaker ? pQuest->GetAliasedRef(acCheck.Stage) : nullptr;
        return pRole && pRole->formID == aSpeaker;
    }
    default: return 0;
    }
}

Vector<uint32_t> StoryService::Spoken(const uint64_t aNow, const uint64_t aWithin) const noexcept
{
    Vector<uint32_t> result;
    if (aNow >= m_spokeAt + aWithin)
        return result;
    const uint32_t last = std::min(m_spokeWith, kSomebody);
    for (const auto& [who, at] : m_spoken)
        if (who != last && aNow < at + aWithin)
            result.push_back(who);
    std::sort(result.begin(), result.end(), [&](const uint32_t aLeft, const uint32_t aRight) { return m_spoken.at(aLeft) > m_spoken.at(aRight); });
    result.insert(result.begin(), last);
    return result;
}

int32_t StoryService::Trait(const Gardner::Story::Check& acCheck, const uint32_t aSpeaker) const noexcept
{
    using enum Gardner::Story::Fact;
    auto* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return 0;
    if (acCheck.Asks == Level)
        return pPlayer->GetLevel();
    if (acCheck.Asks == Skill)
    {
        const float skill = pPlayer->GetActorValue(acCheck.Stage);
        return std::isfinite(skill) ? static_cast<int32_t>(std::clamp(skill, 0.f, 10000.f)) : 0;
    }
    if (acCheck.Asks == Member)
    {
        auto* pFaction = Cast<TESFaction>(TESForm::GetById(acCheck.About));
        return pFaction && Says(m_world, "IsInFaction", pPlayer, pFaction);
    }
    if (acCheck.Asks == Foe)
    {
        constexpr uint32_t kPlayerFaction = 0xDB1;
        constexpr int32_t kEnemy = 1;
        const auto* pFaction = Cast<TESFaction>(TESForm::GetById(acCheck.About));
        auto* pOwn = Cast<TESFaction>(TESForm::GetById(kPlayerFaction));
        const auto* pReaction = m_world.ctx().at<PapyrusService>().Get("Faction", "GetReaction");
        return pFaction && pOwn && pReaction && PapyrusFunction<int32_t, TESFaction, TESFaction*>(pReaction)(pFaction, pOwn) == kEnemy;
    }
    auto* pSpeaker = aSpeaker ? Cast<Actor>(TESForm::GetById(aSpeaker)) : nullptr;
    // The game keeps this for people, not for bodies whose record is not there yet.
    if (!pSpeaker || !pSpeaker->baseForm || pSpeaker->IsStillLoading())
        return 0;
    if (acCheck.Asks == Among)
    {
        auto* pFaction = Cast<TESFaction>(TESForm::GetById(acCheck.About));
        return pFaction && Says(m_world, "IsInFaction", pSpeaker, pFaction);
    }
    const auto* pRank = m_world.ctx().at<PapyrusService>().Get("Actor", "GetRelationshipRank");
    if (!pRank)
        return 0;
    return PapyrusFunction<int32_t, Actor, Actor*>(pRank)(pSpeaker, pPlayer);
}

// This save's quests give their actors something to do for as long as certain stages are done or open. Others walk up to the
// player on their own account until they have had their say. The tables are made from the game's own data.
void StoryService::FindSent(const uint64_t aNow) noexcept
{
    if (aNow < m_nextSent)
        return;
    m_nextSent = aNow + 2000;
    m_sent.clear();

    using namespace Gardner::Story;
    const auto answer = [this](const Check& acCheck) { return Answer(acCheck); };
    // Somebody whom two roles hold follows both plans.
    const auto send = [this](const uint32_t aFormId, const uint32_t aTask)
    {
        if (!m_sent.try_emplace(aFormId, Gardner::Errand{aTask}).second)
            m_sent[aFormId].Join(aTask);
    };
    TESQuest* pQuest = nullptr;
    uint32_t last{}, role{};
    for (const Hold& hold : Tables::Holds)
    {
        if (hold.Quest != last)
        {
            last = hold.Quest;
            role = UINT32_MAX;
            pQuest = Cast<TESQuest>(TESForm::GetById(last));
            if (pQuest && !Says(m_world, "IsRunning", pQuest))
                pQuest = nullptr;
        }
        // Several packages of a role can hold at once.
        if (!pQuest || hold.Alias == role || !Holds(std::span{Tables::Checks}.subspan(hold.First, hold.Count), answer))
            continue;
        role = hold.Alias;
        if (const auto* pReference = pQuest->GetAliasedRef(hold.Alias))
            send(pReference->formID, TaskOf(pQuest, hold.Alias));
    }
    // Another quest can have plans with the same person, about which no check says anything.
    for (const Aside& aside : Tables::Asides)
    {
        auto* pOther = Cast<TESQuest>(TESForm::GetById(aside.Quest));
        const auto* pReference = pOther ? pOther->GetAliasedRef(aside.Alias) : nullptr;
        if (pReference && m_sent.contains(pReference->formID) && Says(m_world, "IsRunning", pOther))
            m_sent[pReference->formID].Join(Gardner::Errand::Number(static_cast<uint32_t>(std::size(Tables::Tasks) + (&aside - std::begin(Tables::Asides))), false));
    }
    for (const Greeting& greeting : Tables::Greetings)
        if (TESForm::GetById(greeting.Reference) && Holds(std::span{Tables::Checks}.subspan(greeting.First, greeting.Count), answer))
            send(greeting.Reference, Gardner::Errand::kNoTask);
}

// What a quest wants of whoever has this role at the moment, as a number that is the same in every game. The end of a walk makes it
// another one. The table is the same for everybody, because players with different builds never meet.
uint32_t StoryService::TaskOf(TESQuest* apQuest, const uint16_t aRole) const noexcept
{
    using namespace Gardner::Story;
    const auto answer = [this](const Check& acCheck) { return Answer(acCheck); };
    Gardner::Errand errand{};
    bool first = true;
    for (const Task& task : Of(Tables::Tasks, apQuest->formID))
    {
        if (task.Alias != aRole || !Holds(std::span{Tables::Checks}.subspan(task.First, task.Count), answer))
            continue;
        if (!task.Copy)
            return Gardner::Errand::kNoTask;
        const bool onTheWay = task.Step && !Answer({apQuest->formID, task.Step, 0, Fact::Done, Relation::Equal, false});
        Gardner::Errand one{Gardner::Errand::Number(static_cast<uint32_t>(&task - std::begin(Tables::Tasks)), onTheWay)};
        // Two saves can have chosen somebody else for them to follow, or another place. While nobody is chosen, nothing says it is the same.
        for (const uint16_t other : task.Others)
        {
            if (!other)
                continue;
            const auto* pOther = apQuest->GetAliasedRef(other - 1);
            GameId id{};
            if (!pOther || pOther->IsTemporary() || pOther->formID == 0x14 || !m_world.GetModSystem().GetServerModId(pOther->formID, id))
                return Gardner::Errand::kNoTask;
            one.Join(Gardner::Errand::Number(id.ModId * 0x9E3779B1u ^ id.BaseId, false));
        }
        if (first)
            errand = one;
        else
            errand.Join(one.Task);
        first = false;
        // At other times they do what comes next, so that counts as well.
        if (!task.Skips)
            break;
    }
    return errand.Task;
}

Gardner::Need StoryService::NeedOf(const entt::entity aEntity, Actor* apActor) noexcept
{
    auto* pPlayer = PlayerCharacter::Get();
    auto& form = m_world.get<FormIdComponent>(aEntity);
    if (!pPlayer || !pPlayer->parentCell || pPlayer->IsStillLoading())
        return form.Want.Kind;
    if (apActor->IsDead() || apActor->IsDeleted() || apActor->IsDisabled() || apActor->IsStillLoading() || !apActor->race)
    {
        form.Want = {};
        form.Hunts = form.Collects = false;
        // Whoever falls on the way stays a companion, and partners go on seeing the body.
        form.Along &= apActor->IsDead();
        return Gardner::Need::None;
    }
    const auto now = m_world.GetTick();
    FindSent(now);
    auto bond = ReadBond(m_world, aEntity, apActor);
    const auto* pCopy = m_world.try_get<RemoteComponent>(aEntity);
    Gardner::Moment moment{};
    moment.Busy = MenuTopicManager::IsPlayerDialogueSpeaker(apActor) || m_asked == apActor->formID || PlaysStory(m_world, apActor, moment.Chats);
    const auto* pScene = apActor->GetCurrentScene();
    const uint32_t before = form.SceneFight.Scene;
    moment.Fighting = form.SceneFight.See(pScene && pScene->isPlaying ? pScene->formID : 0, apActor->IsInCombat(), pCopy != nullptr, pCopy && pCopy->WeaponDrawn,
                                          bond.Enemy, now);
    if (before && !form.SceneFight.Scene)
        bond = ReadBond(m_world, aEntity, apActor);
    const auto sent = m_sent.find(apActor->formID);
    moment.Sent = sent != m_sent.end();
    moment.Struck = form.Strike.At && now >= form.Strike.At && now - form.Strike.At < Gardner::kStruckRecently;
    moment.Owed = !bond.Enemy && Gardner::WithinReach(apActor->position, pPlayer->position, 1500.f) && Says(m_world, "IsGuard", apActor) &&
                  Owed(m_world, apActor, false);
    // A guard fights over an open fine as well, for example after an assault, before the whole hold has turned against this
    // player. One who only walks up for the arrest is in no fight. The figure of a partner's guard who has no place in this save
    // can't come over, so its fight has to end like any other that nobody answers.
    const bool fighting = apActor->IsInCombat() && apActor->GetCombatTarget() == pPlayer;
    const bool hunts = !bond.Copied && (bond.Enemy || fighting) && Says(m_world, "IsGuard", apActor) &&
                       (Owed(m_world, apActor, true) || (fighting && Owed(m_world, apActor, false)));
    // The two bodies that Harkon has in his last fight, and Miraak with his dragons. Harkon's lie in wait in every save long
    // before. If they fell with a partner's Harkon, this player could never finish the quest. Halldir and the three into whom he
    // splits have their roles only once the quest runs, and a script leads them before as well.
    constexpr uint32_t kLed[] = {0x642C0, 0x642C4, 0x642C5, 0x642C6, 0x200EC1B, 0x200EC8B, 0x4019ACC, 0x401D572, 0x401D573, 0x401FB99};
    moment.Led = std::binary_search(std::begin(kLed), std::end(kLed), apActor->formID) ||
                 (bond.Cast && (HasRole(Gardner::kBossFights, apActor) || HasRole(Gardner::kKneeling, apActor)));
    // After a talk with a partner's one this game keeps them a little longer, because a song only begins up to three seconds after
    // the words that ask for it. Then the player whose save has made them can have them back.
    if (apActor->GetExtension()->IsReplica() && !moment.Busy && form.Want.Kind == Gardner::Need::Story && now >= form.Want.SeenAt + 5000)
        form.Want = {};
    form.Hunts = hunts;
    form.Collects = moment.Owed;
    form.Along = bond.Company;
    const auto wants = Gardner::NeedOf(bond, moment);
    if (wants != Gardner::Need::None || bond.Copied || bond.Enemy || bond.Wanted || bond.Early || !Gardner::Matters(bond))
        form.CalmAt = 0;
    else if (!form.CalmAt)
        form.CalmAt = now;
    form.Friend |= form.CalmAt && now >= form.CalmAt + 5000;
    // Nobody but a person is shared like that, and whoever travels with this player goes where they go.
    const bool common = moment.Sent && !moment.Led && !bond.Company && !apActor->IsDragon() && !apActor->IsMount();
    auto errand = common ? sent->second : Gardner::Errand{};
    // A blow lands on the partner's one otherwise, and a guard who wants a fine from this player can't come over in the partner's game.
    // The same goes for a step that has put them somewhere else, if the partner's quest doesn't do it too.
    const auto* pMotion = pCopy ? m_world.try_get<InterpolationComponent>(aEntity) : nullptr;
    errand.Own = moment.Busy || moment.Struck || moment.Owed || (pMotion && pMotion->SentAway.Alone);
    const auto need = form.Want.See(wants, now, errand);
    apActor->GetExtension()->SetOfStory(bond.Named && need == Gardner::Need::Story);
    return need;
}

namespace
{
bool CanBeRoused(Actor* apActor) noexcept
{
    return !apActor->IsDead() && !apActor->IsDeleted() && !apActor->IsDisabled() && !apActor->IsStillLoading() && apActor->GetNiNode() &&
           !apActor->GetExtension()->IsRemote();
}

// The engine held this actor still while it was a copy. Their plan is from before that. Returns whether it is done. In a talk, a fight
// or on a chair it has to wait.
bool Rouse(World& aWorld, Actor* apActor, const bool aSitting = false) noexcept
{
    const auto& papyrus = aWorld.ctx().at<PapyrusService>();
    const auto* pEvaluate = papyrus.Get("Actor", "EvaluatePackage");
    const auto* pSitting = papyrus.Get("Actor", "GetSitState");
    if (!pEvaluate || !pSitting)
        return true;
    if (apActor->IsInCombat() || MenuTopicManager::IsPlayerDialogueSpeaker(apActor) || (!aSitting && PapyrusFunction<int32_t, Actor>(pSitting)(apActor) != 0))
        return false;
    PapyrusFunction<void, Actor>{pEvaluate}(apActor);
    return true;
}
}

bool StoryService::LookAgain(Actor* apActor) const noexcept
{
    // In a scene they do what the scene says.
    const auto* pScene = apActor ? apActor->GetCurrentScene() : nullptr;
    return apActor && !(pScene && pScene->isPlaying) && !apActor->actorState.IsBleedingOut() && CanBeRoused(apActor) && Rouse(m_world, apActor);
}

bool StoryService::IsFoe(Actor* apActor) const noexcept
{
    return Says(m_world, "IsHostileToActor", apActor, static_cast<Actor*>(PlayerCharacter::Get()));
}

Gardner::Stuck::Word StoryService::TalkOf(const Actor* apActor, const uint32_t aQuest) const noexcept
{
    Gardner::Stuck::Word word{};
    const TESQuest* pFirst = nullptr;
    const TESQuest* pQuest = nullptr;
    uint32_t last{};
    for (const auto& talk : Gardner::Stuck::Tables::Talks)
    {
        if (talk.Quest != last)
        {
            last = talk.Quest;
            pQuest = Cast<TESQuest>(TESForm::GetById(last));
            if (pQuest && !Says(m_world, "IsRunning", pQuest))
                pQuest = nullptr;
        }
        const auto checks = std::span(Gardner::Stuck::Tables::Checks).subspan(talk.First, talk.Count);
        if (!pQuest || (pFirst && pQuest != pFirst && pQuest->priority <= pFirst->priority) ||
            !Gardner::Story::Holds(checks, [&](const auto& acCheck) { return Answer(acCheck, apActor->formID); }))
            continue;
        if (std::exchange(pFirst, pQuest) != pQuest)
            word = {last, true};
        word.Refusal &= talk.Refusal;
        if (!talk.Own && std::any_of(checks.begin(), checks.end(), [&](const auto& acCheck) { return Gardner::Stuck::Belongs(acCheck, aQuest); }))
            word.Quest = aQuest;
    }
    return word;
}

uint32_t StoryService::PlanOf(const Actor* apActor) const noexcept
{
    using namespace Gardner::Story;
    const TESQuest* pFirst = nullptr;
    TESQuest* pQuest = nullptr;
    uint32_t last{};
    for (const Hold& hold : Tables::Holds)
    {
        if (hold.Quest != last)
        {
            last = hold.Quest;
            pQuest = Cast<TESQuest>(TESForm::GetById(last));
            if (pQuest && !Says(m_world, "IsRunning", pQuest))
                pQuest = nullptr;
        }
        const auto* pReference = pQuest && (!pFirst || pQuest->priority > pFirst->priority) ? pQuest->GetAliasedRef(hold.Alias) : nullptr;
        if (pReference && pReference->formID == apActor->formID && Holds(std::span{Tables::Checks}.subspan(hold.First, hold.Count), [this](const Check& acCheck) { return Answer(acCheck); }))
            pFirst = pQuest;
    }
    return pFirst ? pFirst->formID : 0;
}

void StoryService::RouseLater(const uint32_t aFormId) noexcept
{
    m_released.push_back({aFormId, std::chrono::steady_clock::now()});
    m_rouseAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
}

// What somebody says, takes and promises happens in the game of whoever talks to them, and only the game that runs them does
// their part of it. A copy would take the gold for a song and never sing. The game that has made somebody shows a copy as well
// while a partner talks to them.
bool StoryService::MayTalk(Actor* apActor) noexcept
{
    const auto* pExtension = apActor->GetExtension();
    auto* pPlayer = PlayerCharacter::Get();
    if (!m_transport.IsOnline() || !m_world.GetPartyService().IsInParty() || !apActor->IsTemporary() || !pExtension->IsRemote() ||
        apActor->IsDead() || apActor->IsMount() || apActor->IsInCombat() || !apActor->race || apActor->IsStillLoading() || !pPlayer)
        return true;
    const auto view = m_world.view<RemoteComponent, FormIdComponent>(entt::exclude<PlayerComponent, WaitingFor3D>);
    const auto it = std::find_if(view.begin(), view.end(), [&](auto entity) { return view.get<FormIdComponent>(entity).Id == apActor->formID; });
    // Nobody talks to a summoned creature or to an enemy, and a thief doesn't want to talk.
    if (it == view.end() || view.get<RemoteComponent>(*it).SummonerId || ReadBond(m_world, *it, apActor).Enemy || Says(m_world, "IsSneaking", pPlayer))
        return true;
    if (m_asked != apActor->formID)
    {
        m_asked = apActor->formID;
        m_askedUntil = m_world.GetTick() + 1500;
        m_nextCheck = 0;
    }
    return false;
}

// Begins the talk that this player has asked for, as soon as this game runs the other one.
void StoryService::BeginTalk(const UpdateEvent&) noexcept
{
    if (!m_asked)
        return;
    auto* pActor = Cast<Actor>(TESForm::GetById(m_asked));
    auto* pPlayer = PlayerCharacter::Get();
    const auto* pUI = UI::Get();
    const auto* pTopics = MenuTopicManager::Get();
    // Nobody is kept for a talk that never was.
    const auto giveUp = [this]
    {
        const auto view = m_world.view<FormIdComponent>();
        for (auto entity : view)
            if (auto& form = view.get<FormIdComponent>(entity); form.Id == m_asked)
                form.Want = {};
        m_asked = 0;
        m_nextCheck = 0;
    };
    if (!pActor || !pPlayer || !pUI || pUI->numPausesGame || (pTopics && pTopics->menuOpen) || pActor->IsDead() ||
        pActor->IsDeleted() || pActor->IsDisabled() || pActor->IsStillLoading() || !pActor->GetNiNode() ||
        !Gardner::WithinReach(pActor->position, pPlayer->position, 384.f))
        return giveUp();
    if (!pActor->GetExtension()->IsRemote())
    {
        m_asked = 0;
        // These are the parameters of the papyrus Activate fn.
        pActor->Activate(pPlayer, 0, nullptr, 1, 0);
    }
    else if (m_world.GetTick() >= m_askedUntil)
    {
        giveUp();
        const char* pName = pActor->baseForm ? pActor->baseForm->GetName() : nullptr;
        spdlog::info("No talk with actor {:X}, a partner's game still needs them", pActor->formID);
        Utils::ShowHudMessage(fmt::format("{} only has time for your partner right now.", pName && *pName ? pName : "This one").c_str());
    }
}

// Takes note of when a job begins, also while nobody is connected
void StoryService::WatchOrders() noexcept
{
    const auto now = std::chrono::steady_clock::now();
    if (now < m_nextOrders)
        return;
    const auto* pPlayer = PlayerCharacter::Get();
    const auto* pUI = UI::Get();
    if (!pPlayer || !pPlayer->parentCell || !pUI || pUI->GetMenuOpen(BSFixedString("Loading Menu")) || pUI->GetMenuOpen(BSFixedString("Main Menu")))
        return;
    m_nextOrders = now + std::chrono::milliseconds(500);
    const uint64_t load = Gardner::g_boundary.Load();
    const bool brought = std::exchange(m_ordersOf, load) != load;
    EachOrder(0, [&](const uint32_t aQuest)
    {
        const auto it = m_orders.find(aQuest);
        if (!Answer({aQuest, 0, 0, Gardner::Story::Fact::Stage, Gardner::Story::Relation::Equal, false}))
            m_orders[aQuest] = {};
        else if (it == m_orders.end() || !it->second.Taken)
            m_orders[aQuest] = {true, it == m_orders.end() || brought ? std::nullopt : std::optional(now)};
    });
}

uint64_t StoryService::HeldFor(const Actor* apActor) const noexcept
{
    const auto now = std::chrono::steady_clock::now();
    uint64_t longest{};
    bool unknown{};
    EachOrder(apActor->formID, [&](const uint32_t aQuest)
    {
        const auto it = m_orders.find(aQuest);
        if (it == m_orders.end() || (it->second.Taken && !it->second.Since))
            unknown = true;
        else
            longest = std::max<uint64_t>(longest, it->second.Taken ? 1 + std::chrono::duration_cast<std::chrono::milliseconds>(now - *it->second.Since).count() : 1);
    });
    return unknown ? 0 : longest;
}

// A quest can send somebody to a hidden room whose door only another quest opens. Players who come to that quest out of order would never
// get to them. This turns the lock in this player's own game and tells nobody.
void StoryService::OpenShutIn() noexcept
{
    const auto now = std::chrono::steady_clock::now();
    if (now < m_nextDoors)
        return;
    m_nextDoors = now + std::chrono::seconds(2);
    const auto* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || pPlayer->IsStillLoading())
        return;
    for (const auto& shut : Gardner::Gates::Doors)
    {
        if (pPlayer->parentCell->formID != shut.Room || !Holds(std::span(Gardner::Gates::Checks).subspan(shut.First, shut.Count), [this](const Gardner::Story::Check& acCheck) { return Answer(acCheck); }))
            continue;
        auto* pDoor = Cast<TESObjectREFR>(TESForm::GetById(shut.Door));
        auto* pLock = pDoor && !pDoor->IsDeleted() && !pDoor->IsDisabled() && !pDoor->IsStillLoading() ? pDoor->GetLock() : nullptr;
        if (!pLock || !pLock->IsLocked())
            continue;
        pLock->SetLock(false);
        pDoor->LockChange();
        spdlog::info("Opened door {:X}, this save's own quest needs somebody behind it", shut.Door);
        m_world.GetOverlayService().SendSystemMessage(shut.Text);
    }
}

void StoryService::OnUpdate(const UpdateEvent&) noexcept
{
    WatchOrders();
    if (!m_released.empty() && std::chrono::steady_clock::now() >= m_rouseAt)
    {
        const auto now = std::chrono::steady_clock::now();
        for (const auto& released : std::exchange(m_released, {}))
        {
            auto* pActor = Cast<Actor>(TESForm::GetById(released.Id));
            if (!pActor || pActor->IsDead() || pActor->IsDeleted() || pActor->GetExtension()->IsRemote())
                continue;
            // Whoever has no model at the moment may have one soon. Townspeople keep their seats, like in SettlePrivate.
            const auto waited = now - released.Since;
            if (CanBeRoused(pActor) ? !Rouse(m_world, pActor, pActor->GetExtension()->IsOfStory() && waited >= std::chrono::seconds(5)) : waited < std::chrono::minutes(1))
                m_released.push_back(released);
        }
        m_rouseAt = now + std::chrono::seconds(2);
    }
    // The quests are the same without a server.
    OpenShutIn();
    if (!m_transport.IsOnline())
        return;
    const auto now = m_world.GetTick();
    // The first words of a talk may already move a quest on, so whom this player talks to can't wait for the next look.
    const auto* pTopics = MenuTopicManager::Get();
    const uint32_t speaker = pTopics && pTopics->menuOpen ? pTopics->speaker.handle.iBits : 0;
    if (speaker)
    {
        m_spokeAt = now;
        const auto* pSpeaker = speaker != m_speaker ? TESObjectREFR::GetByHandle(speaker) : nullptr;
        if (speaker != m_speaker)
            m_spokeWith = pSpeaker ? pSpeaker->formID : 0;
        if (m_spokeWith)
            m_spoken[std::min(m_spokeWith, kSomebody)] = now;
    }
    if (speaker == m_speaker && now < m_nextCheck)
        return;
    m_speaker = speaker;
    m_nextCheck = now + 500;
    FindOwnDeaths(now);
    ReviewNeeds(now);
}

void StoryService::OnDisconnected(const DisconnectedEvent& acEvent) noexcept
{
    if (acEvent.ChangedSave)
        m_released.clear();
    m_nextCheck = m_nextSent = m_nextReport = 0;
    m_speaker = m_spokeWith = m_asked = 0;
    m_spoken.clear();
    m_sent.clear();
    m_told.clear();
    m_toldErrands.clear();
    m_toldAttacks.clear();
    m_toldFacing.clear();
    m_toldAlong.clear();
    m_toldFights.clear();
    for (auto entity : m_world.view<FormIdComponent>())
    {
        auto& form = m_world.get<FormIdComponent>(entity);
        form.Want = {};
        form.Hunts = form.Collects = form.Along = false;
        form.Apart = false;
        form.RouseAt = form.ArmedAt = 0;
        auto* pActor = std::exchange(form.Waits, false) && acEvent.WasOnline ? Cast<Actor>(TESForm::GetById(form.Id)) : nullptr;
        if (!pActor)
            continue;
        pActor->GetExtension()->SetRemote(false);
        // After another save has been loaded, nobody is told to do anything. Whoever loads again starts anew.
        if (!acEvent.ChangedSave)
            RouseLater(form.Id);
    }
}

// The server's number of whoever an NPC of this game attacks for good. A copy can go for this player as well, for a crime that
// only this save knows or because nobody noticed them in the other game. It can't strike, so the server gives it to this player
// if it has no fight at its owner's. Facing is whom it fights at this moment, if that is somebody else.
uint32_t StoryService::VictimOf(const entt::entity aEntity, Actor* apActor, const bool aPaused, const uint64_t aNow, uint32_t& aFacing) noexcept
{
    const bool ready = !apActor->IsDead() && !apActor->IsDeleted() && !apActor->IsDisabled() && !apActor->IsStillLoading() && !apActor->IsDragon();
    const auto* pTarget = ready && apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr;
    const auto target = pTarget ? OwnershipSystem::FindUniqueActor(m_world, pTarget->formID) : std::nullopt;
    if (auto* pCopy = m_world.try_get<RemoteComponent>(aEntity))
    {
        const auto* pPlayer = PlayerCharacter::Get();
        const auto& form = m_world.get<FormIdComponent>(aEntity);
        const bool hunts = target && pTarget == pPlayer && !pPlayer->IsDead() && !pPlayer->actorState.IsBleedingOut() &&
                           !m_world.GetCharacterService().IsRecovering(m_transport.GetLocalPlayerId(), aNow) &&
                           (form.Hunts || (Gardner::Fights(form.Want.Kind) && !Gardner::GuardMember(apActor->GetFactions())));
        if (!pCopy->Leftover.Unanswered(hunts, aPaused, aNow))
            return 0;
        // To this player it looks like an attacker who only shouts. The server's log says who gets it.
        if (aNow >= pCopy->Watch.NextClaim)
        {
            pCopy->Watch.NextClaim = aNow + 20000;
            spdlog::info("The copy of actor {:X} goes for this player at epoch {}, for a crime {}, weapon there {}", form.Id, pCopy->OwnershipEpoch, form.Hunts, pCopy->WeaponDrawn);
        }
        return target->ServerId;
    }
    auto& aim = m_world.get<LocalComponent>(aEntity).Aim;
    // A guard who has stopped for this player's fine is on the way to them.
    const bool calm = ready && !apActor->IsInCombat() && !apActor->actorState.IsWeaponDrawn() && !m_world.get<FormIdComponent>(aEntity).Collects;
    const uint32_t victim = aPaused ? aim.Wait(aNow) : aim.See(target ? target->ServerId : 0, aNow, calm);
    aFacing = target && target->ServerId != victim ? target->ServerId : 0;
    if (victim && victim != Gardner::Aim::kSomebody)
        return victim;
    // Whoever it is, the server has to know that this one is not idle here. Many creatures never draw anything.
    return ready && apActor->IsInCombat() ? Gardner::Aim::kSomebody : 0;
}

// Tells the server whom this save can't leave to others. The list is always complete.
void StoryService::ReviewNeeds(const uint64_t aNow) noexcept
{
    const auto* pPlayer = PlayerCharacter::Get();
    auto* pUI = UI::Get();
    if (!pPlayer || !pPlayer->parentCell || pPlayer->IsStillLoading() || !pUI || pUI->GetMenuOpen(BSFixedString("Loading Menu")) ||
        pUI->GetMenuOpen(BSFixedString("Main Menu")))
        return;

    RequestNpcNeeds request;
    Set<uint32_t> ownFights;
    const auto view = m_world.view<FormIdComponent>(entt::exclude<ObjectComponent, PlayerComponent, WaitingFor3D>);
    const Vector<entt::entity> actors(view.begin(), view.end());
    for (auto entity : actors)
    {
        if (!m_world.valid(entity) || !m_world.all_of<FormIdComponent>(entity))
            continue;
        const auto id = m_world.get<FormIdComponent>(entity).Id;
        auto* pActor = id != 0x14 ? Cast<Actor>(TESForm::GetById(id)) : nullptr;
        // A mannequin is nobody whom a blow could hurt for good, see AnimationSystem::SomebodyInReach.
        if (!pActor || pActor->GetExtension()->IsPlayer() || Gardner::IsMannequin(pActor))
            continue;
        const auto before = m_world.get<FormIdComponent>(entity).Want.Kind;
        auto need = pUI->numPausesGame ? before : NeedOf(entity, pActor);
        auto& form = m_world.get<FormIdComponent>(entity);
        // Nothing moves here while a menu pauses the game, so nobody's need ends.
        if (pUI->numPausesGame)
            form.Want.SeenAt = aNow;
        if (need != before)
            spdlog::info("This save's need of actor {:X} changes from {} to {}", id, static_cast<uint8_t>(before), static_cast<uint8_t>(need));

        const auto* pOwn = m_world.try_get<LocalComponent>(entity);
        const auto* pCopy = m_world.try_get<RemoteComponent>(entity);
        // Their fight begins now, and the party has already won it.
        if (pOwn && !pUI->numPausesGame && aNow < form.FellUntil && FallsLate(pActor, form))
        {
            form.FellUntil = 0;
            FallNow(entity, pActor, form.FellTo);
            continue;
        }
        // No blow is the last one for somebody whom this game only runs for a talk. If it has come to a fight, they go back, and
        // nothing here asks for them any more.
        if (pOwn && pActor->GetExtension()->IsLent() && !pUI->numPausesGame &&
            (Gardner::Fights(need) || (pActor->IsInCombat() && pActor->GetCombatTarget() == pPlayer)))
        {
            RequestOwnershipTransfer back{};
            back.ServerId = pOwn->Id;
            back.OwnershipEpoch = pOwn->OwnershipEpoch;
            back.Reason = OwnershipReleaseReason::DeclineGrant;
            m_transport.Send(back);
            form.Want = {};
            need = Gardner::Need::None;
        }
        const bool shared = pOwn || pCopy;
        if (shared && need != Gardner::Need::None && request.Needs.size() < 512)
        {
            const uint32_t number = pOwn ? pOwn->Id : pCopy->Id;
            request.Needs[number] = need;
            if (form.Want.What.Task != Gardner::Errand::kNoTask)
                request.Errands[number] = form.Want.What;
        }
        if (pOwn && form.Along && request.Along.size() < 512)
            request.Along.insert(pOwn->Id);
        uint32_t facing{};
        if (const uint32_t victim = shared ? VictimOf(entity, pActor, pUI->numPausesGame != 0, aNow, facing) : 0; victim && request.Attacks.size() < 512)
        {
            request.Attacks[pOwn ? pOwn->Id : pCopy->Id] = victim;
            if (pOwn)
                ownFights.insert(pOwn->Id);
            if (facing)
                request.Facing[pOwn->Id] = facing;
        }
        // What kept the two apart may be over. A partner can't see a fight with an enemy whom only this game has, so it asks more often.
        if (!shared && form.Apart && (need != before || (Gardner::Fights(need) && pActor->IsInCombat())))
            form.NextLifeCheck = std::min(form.NextLifeCheck, std::chrono::steady_clock::now() + (need != before ? 1s : 3s));
        // This player talks to a partner's companion or has just done so. For that long this save's own one stands in for them. If it asked
        // now, the partner's one would come beside it. It asks at once when the need ends or this player has hired them.
        if (!shared && form.Apart && !form.Along && need == Gardner::Need::Story &&
            (pUI->numPausesGame || MenuTopicManager::IsPlayerDialogueSpeaker(pActor) || aNow > form.Want.SeenAt))
            form.NextLifeCheck = std::chrono::steady_clock::now() + 2s;
        if (!shared && pActor->IsDead() && m_world.GetCharacterService().Outlives(id))
            m_world.GetCharacterService().OutlivesNoMore(id);
        pActor->GetExtension()->SetPrivate(!shared);
        HoldBack(entity, pActor, shared);
        SettlePrivate(entity, pActor, aNow);
    }

    if (!m_world.GetPartyService().IsInParty())
    {
        m_told.clear();
        m_toldErrands.clear();
        m_toldAttacks.clear();
        m_toldFacing.clear();
        m_toldAlong.clear();
        m_toldFights.clear();
        return;
    }
    // Whom a copy goes for is only a wish. Once this game runs that NPC, the same words are news to the server.
    if (request.Needs == m_told && request.Errands == m_toldErrands && request.Attacks == m_toldAttacks && request.Facing == m_toldFacing && request.Along == m_toldAlong && ownFights == m_toldFights && aNow < m_nextReport)
        return;
    m_transport.Send(request);
    m_told = std::move(request.Needs);
    m_toldErrands = std::move(request.Errands);
    m_toldAttacks = std::move(request.Attacks);
    m_toldFacing = std::move(request.Facing);
    m_toldAlong = std::move(request.Along);
    m_toldFights = std::move(ownFights);
    m_nextReport = aNow + 5000;
}

void StoryService::SettlePrivate(const entt::entity aEntity, Actor* apActor, const uint64_t aNow) noexcept
{
    if (!CanBeRoused(apActor))
        return;
    // A partner can't see this NPC, and an enemy who waits can't be hurt. A fight between the two would never end.
    if (auto* pTarget = apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr;
        pTarget && (pTarget->GetExtension()->IsHeldBack() || (apActor->GetExtension()->IsPrivate() && pTarget->GetExtension()->IsRemotePlayer())))
    {
        apActor->StopCombat();
        spdlog::info("Ended a fight of actor {:X} with {:X} that nobody could win", apActor->formID, pTarget->formID);
    }

    auto& form = m_world.get<FormIdComponent>(aEntity);
    // The engine puts a weapon away when a fight ends. The one that brought out this weapon was in a partner's game, so here it
    // would stay out, and a guard with a weapon in hand only stands about. Enemies of this player and people in a scene keep it
    // for as long as they are that. A guard who only wants a fine is no enemy.
    const auto want = form.Want.Kind;
    // The victim of this player's contract is needed like an enemy and is none.
    const auto bond = form.ArmedAt && want == Gardner::Need::Fight ? ReadBond(m_world, aEntity, apActor) : Gardner::Bond{};
    if (form.ArmedAt && (apActor->IsInCombat() || !apActor->actorState.IsWeaponDrawn() || apActor->IsDragon()))
        form.ArmedAt = 0;
    else if (form.ArmedAt && aNow >= form.ArmedAt + 1500 && !apActor->actorState.IsBleedingOut() &&
             (want == Gardner::Need::None || want == Gardner::Need::Company || (bond.Wanted && !bond.Enemy) ||
              (want == Gardner::Need::Grudge && !form.Hunts && Gardner::GuardMember(apActor->GetFactions()))))
    {
        form.ArmedAt = 0;
        apActor->SetWeaponDrawnEx(false);
        form.RouseAt = aNow + 500;
        spdlog::info("Actor {:X} puts away the weapon from a fight in another game", form.Id);
    }
    if (!form.RouseAt || aNow < form.RouseAt)
        return;
    // An enemy in ambush sits in a coffin. Townspeople keep their seats, and somebody with a quest gets a moment to stand up without help.
    if (Rouse(m_world, apActor, Gardner::Fights(form.Want.Kind) || (form.Want.Kind == Gardner::Need::Story && aNow >= form.RouseAt + 5000)))
        form.RouseAt = 0;
}

// This player could only kill such an enemy for nothing, and then their quest would wait forever. So the enemy neither
// fights nor falls until the quest is ready. Nothing of this is in the save, and leaving the place ends it as well.
void StoryService::HoldBack(const entt::entity aEntity, Actor* apActor, const bool aShared) noexcept
{
    auto& form = m_world.get<FormIdComponent>(aEntity);
    const bool alone = !aShared && !apActor->IsDead() && m_world.GetCharacterService().Outlives(form.Id);
    const bool early = alone && TooEarly(apActor);
    const bool waits = early && !StaysAwake(apActor);
    // Somebody who has only waited for a talk with this player is ready for the whole party now. So is whoever fights on here after
    // they fell in a partner's game. The partner sees them beside the body and can help, instead of watching this player hit the air.
    if (alone && !early && !form.Waits &&
        ((StaysAwake(apActor) && !form.Waited) || (Gardner::Fights(form.Want.Kind) && apActor->IsInCombat())))
        return m_world.GetCharacterService().ShareAgain(aEntity);
    // A blow of this player may start the fight again.
    if (waits && apActor->IsInCombat())
        apActor->StopCombat();
    if (waits == form.Waits)
        return;
    form.Waits = waits;
    spdlog::info("Actor {:X} waits for this save's quest: {}", form.Id, waits);
    if (aShared)
    {
        // Skyrim has held them still until now. If this game runs them for the others, they need something to do.
        if (!apActor->GetExtension()->IsRemote())
            form.RouseAt = m_world.GetTick();
        return;
    }
    apActor->GetExtension()->SetRemote(waits);
    apActor->GetExtension()->SetPrivate(true);
    if (!waits && !apActor->IsDead())
    {
        Recover(apActor);
        form.RouseAt = m_world.GetTick();
        // The fight has waited for this player. Now the party can have it together.
        m_world.GetCharacterService().ShareAgain(aEntity);
    }
}

// A partner's game needs this NPC as well and goes on with the shared one. Here the player's own carries on.
void StoryService::OnNpcApart(const NotifyNpcApart& acMessage) noexcept
{
    const auto entity = Utils::FindEntityByServerId(acMessage.ServerId);
    if (!entity || !m_world.all_of<RemoteComponent, FormIdComponent>(*entity) ||
        m_world.any_of<LocalComponent, PlayerComponent, WaitingFor3D>(*entity))
        return;
    const auto form = m_world.get<FormIdComponent>(*entity);
    auto* pActor = Cast<Actor>(TESForm::GetById(form.Id));
    if (!pActor || pActor->IsDead() || pActor->IsTemporary() || form.Want.Kind == Gardner::Need::None)
        return;
    if (!Gardner::Fights(form.Want.Kind) && !ReadBond(m_world, *entity, pActor).Enemy)
        Recover(pActor);
    m_world.GetCharacterService().KeepOwn(*entity, pActor, Gardner::Encounter::Apart);
    auto& kept = m_world.get<FormIdComponent>(*entity);
    kept.ApartFrom = acMessage.ServerId;
    // Partners see a companion as soon as the server has a number for them.
    if (kept.Along)
        kept.NextLifeCheck = std::chrono::steady_clock::now() + 1s;
}

// A scene or script of this save may let somebody die whose AI a partner's game runs. Their next news would raise them.
void StoryService::FindOwnDeaths(const uint64_t aNow) noexcept
{
    auto view = m_world.view<RemoteComponent, FormIdComponent>(entt::exclude<LocalComponent, PlayerComponent, WaitingFor3D>);
    Vector<entt::entity> dead;
    for (auto entity : view)
    {
        auto& copy = view.get<RemoteComponent>(entity);
        auto* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id));
        if (!pActor || pActor->IsDeleted() || !pActor->IsDead() || pActor->GetExtension()->IsRemoteCorpse() || copy.KilledAt)
            copy.DiedAt = 0;
        else if (!copy.DiedAt)
            copy.DiedAt = aNow;
        // The same death may be on its way from the partner.
        else if (aNow - copy.DiedAt >= 2000)
            dead.push_back(entity);
    }
    for (auto entity : dead)
        PartWays(entity, Cast<Actor>(TESForm::GetById(m_world.get<FormIdComponent>(entity).Id)), false);
}

void StoryService::Tell(Actor* apActor, const char* apNews) const noexcept
{
    const char* pName = apActor->baseForm ? apActor->baseForm->GetName() : nullptr;
    NotifyChatMessageBroadcast local;
    local.MessageType = kLocalChat;
    local.PlayerName = "Gardner (private)";
    local.ChatMessage = fmt::format("{} {}", pName && *pName ? pName : "Somebody", apNews);
    m_dispatcher.trigger(local);
}
