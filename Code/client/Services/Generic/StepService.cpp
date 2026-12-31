#include <TiltedOnlinePCH.h>

#include <Services/StepService.h>
#include <Services/MissionService.h>
#include <Services/CharacterService.h>
#include <Services/OverlayService.h>
#include <Services/PapyrusService.h>
#include <Services/PartyService.h>
#include <Services/StoryService.h>
#include <Services/TransportService.h>

#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyQuestStep.h>
#include <Messages/RequestQuestStep.h>
#include <Messages/RequestEarlierSteps.h>

#include <Gardner/GeneratedStory.h>
#include <Gardner/PartyDrop.h>
#include <Gardner/SessionBoundary.h>
#include <Gardner/StepLog.h>
#include <AI/Movement/PlayerControls.h>
#include <Games/References.h>
#include <Games/Misc/MenuTopicManager.h>
#include <Forms/TESGlobal.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESQuest.h>
#include <Forms/TESWorldSpace.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>

using namespace Gardner::Story;

namespace
{
constexpr uint64_t kLook = 500;
// Two minutes for a step, one minute to say yes to one and twenty seconds to accept a quest in a talk. Time in a menu or in
// a talk does not count.
constexpr uint32_t kPatience = 240, kPatienceToAgree = 120, kPatienceToAccept = 40;
// Every load of a save takes a companion out of the party for a moment. For ten minutes the party keeps their place.
constexpr uint32_t kReturns = 1200;
constexpr size_t kMostOffers = 256;
constexpr uint32_t kSaysWhy = 10; // looks until the log says what a step waits for
// A question that ended before its time comes again earlier, because whoever it was about may walk on.
constexpr uint64_t kTellAgain = 600000, kAskAgain = 120000, kAskOnce = 30000;
// Whoever leaves a question about earlier talks alone would rather have them themselves.
constexpr uint64_t kLeaveAlone = 1800000;
// For so long a goal in the journal may come from what a companion has said. Whatever writes one later is this player's own doing.
constexpr uint64_t kWrites = 60000;
// A step may take the game a moment, and until then the quest does not show it. Another member may tell of the same step.
constexpr std::chrono::seconds kSettles{60};
// The menu may close before the last words of a talk are over, and many steps come with the end of them.
constexpr uint64_t kLastWords = 40000;
// What this player has just said themselves takes effect first.
constexpr uint64_t kOwnWords = 5000;
// Whoever has just said yes may press the key once more to be sure. That must not answer the next question before they have read it.
constexpr uint64_t kReads = 1000;
// For so long a talk without a yes counts as a no. Somebody whom no save has a place for may have been anybody.
constexpr uint64_t kRefusal = 600000, kSomebodys = 120000;
constexpr uint32_t kCoins = 0xF;
// Two cells. Whoever is further away may not be loaded.
constexpr float kReach = 8192.f;
// Words from before count beside whoever has said them.
constexpr float kBeside = 1024.f;
// For so long after a loading screen the server may not know yet where this player is.
constexpr uint64_t kArrives = 1000;

void Tidy(Vector<uint16_t>& aStages) noexcept
{
    std::sort(aStages.begin(), aStages.end());
    aStages.erase(std::unique(aStages.begin(), aStages.end()), aStages.end());
}

// The completed ones among the stages that matter
Vector<uint16_t> DoneStages(TESQuest* apQuest) noexcept
{
    Vector<uint16_t> done;
    for (const Mark& mark : Of(Tables::Marks, apQuest->formID))
        if (apQuest->IsStageDone(mark.Stage))
            done.push_back(mark.Stage);
    for (const Step& step : Of(Tables::Steps, apQuest->formID))
        if (apQuest->IsStageDone(step.Stage))
            done.push_back(step.Stage);
    Tidy(done);
    return done;
}

// What the journal calls a quest, or nothing if it has no name or one that depends on who has which role
const char* NameOf(TESQuest* apQuest) noexcept
{
    const char* pName = apQuest->fullName.value.AsAscii();
    return pName && *pName && !std::strchr(pName, '<') ? pName : nullptr;
}

const Step* FindStep(const uint32_t aQuest, const uint16_t aStage) noexcept
{
    for (const Step& step : Of(Tables::Steps, aQuest))
        if (step.Stage == aStage)
            return &step;
    return nullptr;
}

Known KnownOf(const uint32_t aQuest) noexcept
{
    return {Of(Tables::Marks, aQuest), Of(Tables::Brings, aQuest), Of(Tables::Besides, aQuest)};
}

// Whether this is one of the steps before a quest is in the journal
bool Accepting(const uint32_t aQuest, const uint16_t aStage) noexcept
{
    const Step* pStep = aStage ? FindStep(aQuest, aStage) : nullptr;
    return pStep && pStep->Accepts;
}

// Whether somebody is there and alive in this player's own game. The voice of a shrine has no body.
bool IsHere(TESObjectREFR* apReference) noexcept
{
    const auto* pPlayer = PlayerCharacter::Get();
    const auto* pSpace = pPlayer->GetWorldSpace();
    if (!apReference || apReference->IsDeleted() || apReference->IsDisabled() || apReference->IsStillLoading() || !apReference->parentCell ||
        apReference->GetWorldSpace() != pSpace)
        return false;
    if (auto* pActor = Cast<Actor>(apReference); pActor && (pActor->IsDead() || !pActor->GetNiNode()))
        return false;
    return pSpace ? Gardner::WithinReach(apReference->position, pPlayer->position, kReach) : apReference->parentCell == pPlayer->parentCell;
}

// The building or cave somebody is in, or the land
uint32_t PlaceOf(const TESObjectREFR* apReference) noexcept
{
    const auto* pSpace = apReference->GetWorldSpace();
    return pSpace ? pSpace->formID : apReference->parentCell->formID;
}

// Whether somebody is dead in this player's own game. Then they can't have said anything here, wherever this player is.
bool IsGone(TESObjectREFR* apReference) noexcept
{
    const auto* pActor = Cast<Actor>(apReference);
    return pActor && pActor->IsDead();
}

// The game's own script function for what a line gives
const void* NativeFor(const PapyrusService& acFunctions, const Gives aWhat) noexcept
{
    switch (aWhat)
    {
    case Gives::Item:
    case Gives::RoleItem: return acFunctions.Get("ObjectReference", "AddItem");
    case Gives::Price:
    case Gives::RolePrice: return acFunctions.Get("ObjectReference", "RemoveItem");
    case Gives::Friend: return acFunctions.Get("Actor", "GetRelationshipRank") ? acFunctions.Get("Actor", "SetRelationshipRank") : nullptr;
    case Gives::Goal: return acFunctions.Get("Quest", "SetObjectiveDisplayed");
    case Gives::GoalDone: return acFunctions.Get("Quest", "SetObjectiveCompleted");
    case Gives::Counter: return acFunctions.Get("GlobalVariable", "SetValue");
    }
    return nullptr;
}

std::span<const Gain> GainsOf(const Way& acWay) noexcept
{
    return std::span{Tables::Gains}.subspan(acWay.Gain, acWay.Gains);
}

// Who or what has the roles of a line's gains right now, in their order
Vector<uint32_t> RolesOf(const Way& acWay) noexcept
{
    Vector<uint32_t> roles;
    for (const Gain& gain : GainsOf(acWay))
    {
        const bool named = gain.What == Gives::RoleItem || gain.What == Gives::RolePrice || (gain.What == Gives::Friend && gain.About);
        auto* pQuest = named ? Cast<TESQuest>(TESForm::GetById(gain.About)) : nullptr;
        const auto* pReference = pQuest ? pQuest->GetAliasedRef(gain.Role) : nullptr;
        roles.push_back(pReference ? pReference->formID : 0);
    }
    return roles;
}

// One of the game's own script functions on something of the game
template <class Self, class... Args> void Run(const void* apNative, Self* apSelf, Args... aArgs) noexcept
{
    const PapyrusFunction<void, Self, Args...> function(apNative);
    function(apSelf, aArgs...);
}

// How much this player carries of what a line gives or takes, in the order of its gains
Vector<int64_t> CarriedOf(const Way& acWay, const Vector<uint32_t>& acRoles) noexcept
{
    const auto* pPlayer = PlayerCharacter::Get();
    Vector<int64_t> counts;
    for (const Gain& gain : GainsOf(acWay))
    {
        TESForm* pItem = nullptr;
        if (gain.What == Gives::Item || gain.What == Gives::Price)
            pItem = TESForm::GetById(gain.About);
        else if (gain.What == Gives::RoleItem || gain.What == Gives::RolePrice)
            if (const auto* pReference = Cast<TESObjectREFR>(TESForm::GetById(acRoles[counts.size()])))
                pItem = pReference->baseForm;
        counts.push_back(pItem && pPlayer ? pPlayer->GetItemCountInInventory(pItem) : 0);
    }
    return counts;
}

constexpr bool IsGift(const Gives aWhat) noexcept
{
    return aWhat == Gives::Item || aWhat == Gives::RoleItem;
}

constexpr bool IsPrice(const Gives aWhat) noexcept
{
    return aWhat == Gives::Price || aWhat == Gives::RolePrice;
}

// What a question is about: one choice, taking on the quest, however many steps that has, or everything that was said in it without
// this player
uint64_t KeyOf(const Step& acStep) noexcept
{
    return uint64_t{acStep.Quest} << 16 | (acStep.Asks ? acStep.Stage : acStep.Accepts ? 0 : 0xFFFF);
}

const char* LabelOf(const Step& acStep) noexcept
{
    for (const Label& label : Of(Tables::Labels, acStep.Quest))
        if (label.Stage == acStep.Stage)
            return label.Text;
    return nullptr;
}

// The newest goal in the journal that is still open, or nothing if its words depend on who has which role
const char* OpenGoal(const PapyrusService& acFunctions, TESQuest* apQuest) noexcept
{
    const void* pDisplayed = acFunctions.Get("Quest", "IsObjectiveDisplayed");
    const void* pDone = acFunctions.Get("Quest", "IsObjectiveCompleted");
    const void* pFailed = acFunctions.Get("Quest", "IsObjectiveFailed");
    if (!pDisplayed || !pDone || !pFailed)
        return nullptr;
    const PapyrusFunction<bool, TESQuest, int32_t> displayed(pDisplayed), done(pDone), failed(pFailed);
    const TESQuest::Objective* pNewest = nullptr;
    for (const auto* pGoal : apQuest->objectives)
        if (pGoal && (!pNewest || pGoal->stageId > pNewest->stageId) && displayed(apQuest, pGoal->stageId) && !done(apQuest, pGoal->stageId) &&
            !failed(apQuest, pGoal->stageId))
            pNewest = pGoal;
    const char* pText = pNewest ? pNewest->nameRef.AsAscii() : nullptr;
    return pText && *pText && !std::strchr(pText, '<') ? pText : nullptr;
}

// Whether something in a scene turns out differently once the quest has taken a stage
bool DependsOn(const TESCondition& acConditions, const TESQuest* apQuest, const uint16_t aStage) noexcept
{
    static_assert(static_cast<uint8_t>(Relation::AtMost) == static_cast<uint8_t>(TESConditionItem::OpCode::kLessThanOrEqualTo));
    for (const auto* pItem = acConditions.pHead; pItem; pItem = pItem->pNext)
    {
        if (pItem->UsesGlobal() || pItem->params[0] != apQuest)
            continue;
        const auto holds = [pItem](const int32_t aLeft)
        { return Compare(aLeft, static_cast<Relation>(pItem->GetOpCode()), static_cast<int32_t>(pItem->comparisonValue)); };
        if (pItem->function == TESConditionItem::kGetStage && holds(apQuest->currentStage) != holds(std::max(apQuest->currentStage, aStage)))
            return true;
        if (pItem->function == TESConditionItem::kGetStageDone && static_cast<uint16_t>(reinterpret_cast<uintptr_t>(pItem->params[1])) == aStage &&
            holds(0) != holds(1))
            return true;
    }
    return false;
}

// Whether a playing scene of the quest still comes to a stage. One that waits for it right now goes on with it, as after a
// talk of this player. The same goes for one that only comes to a wait for it that it leaves out if the stage is done by then,
// because the game's makers reckoned with a player who says it earlier. The jarl of Whiterun hands out his reward at any time.
bool SceneFirst(const TESQuest* apQuest, const uint16_t aStage) noexcept
{
    for (uint32_t i = 0; apQuest->scenes.data && i < apQuest->scenes.length; ++i)
    {
        const auto* pScene = apQuest->scenes.data[i];
        if (!pScene || !pScene->isPlaying)
            continue;
        const uint32_t now = pScene->GetNextPhaseIndex();
        bool waits = false, comes = false, optional = false;
        for (uint32_t phase = now; phase < pScene->phases.length; ++phase)
        {
            const auto* pPhase = pScene->phases[phase];
            const bool ends = pPhase && DependsOn(pPhase->completionConditions, apQuest, aStage);
            const bool begins = pPhase && DependsOn(pPhase->startConditions, apQuest, aStage);
            waits |= ends && phase == now;
            // If a phase of another kind depends on the stage, more than the wait would be left out.
            if (begins)
                optional = ends && (optional || !comes);
            comes |= ends || begins;
        }
        if (comes && !waits && !optional)
            return true;
    }
    return false;
}

// Whether a playing scene has come to its wait for a stage, and nothing speaks against it any more
bool SceneWaits(const TESQuest* apQuest, const uint16_t aStage) noexcept
{
    if (!apQuest || SceneFirst(apQuest, aStage))
        return false;
    for (uint32_t i = 0; apQuest->scenes.data && i < apQuest->scenes.length; ++i)
    {
        const auto* pScene = apQuest->scenes.data[i];
        const uint32_t now = pScene && pScene->isPlaying ? pScene->GetNextPhaseIndex() : UINT32_MAX;
        if (now == UINT32_MAX || now >= pScene->phases.length)
            continue;
        const auto* pPhase = pScene->phases[now];
        if (pPhase && DependsOn(pPhase->completionConditions, apQuest, aStage))
            return true;
    }
    return false;
}
}

StepService::StepService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&StepService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&StepService::OnDisconnected>(this);
    m_stepConnection = aDispatcher.sink<NotifyQuestStep>().connect<&StepService::OnQuestStep>(this);
}

void StepService::Toggle() noexcept
{
    m_off = !m_off;
    spdlog::info("Steps of others count here {}", !m_off);
    m_offers.clear();
    m_world.GetOverlayService().SendSystemMessage(
        m_off ? "What others in your party say no longer takes your quests further. Type /queststeps to change that."
              : "When somebody in your party talks a quest further, yours goes on too if you are there and have come as far.");
    m_agreed.clear();
    m_catchingUp.clear();
    m_question = 0;
    m_caughtUp = 0;
}

void StepService::ToggleAnywhere() noexcept
{
    m_anywhere = m_off || !m_anywhere;
    m_caughtUp = 0;
    if (m_off)
        Toggle();
    // Whatever has waited for this player from afar counts only beside whoever has said it. What was said beside them still does as ever.
    if (!m_anywhere)
        std::erase_if(m_offers, [&](const Offer& acOffer) { return acOffer.Far && !Keeps(acOffer.Quest, acOffer.Round); });
    for (Offer& offer : m_offers)
    {
        offer.Kept = !m_anywhere && offer.Far;
        offer.Anywhere = m_anywhere || offer.Kept;
    }
    spdlog::info("Steps of others count here from any distance {}", m_anywhere);
    m_world.GetOverlayService().SendSystemMessage(
        m_anywhere ? "What others in your party say in a talk now counts for you wherever you are, and so does what they have said since you came together. A step waits until your own quest has come as far. Type /questsanywhere to change that."
                   : "What others in your party say in a talk counts for you if you are near them, or once you stand beside the same person.");
}

bool StepService::Accept() noexcept
{
    if (!m_question)
        return false;
    if (m_world.GetTick() < m_questionAt + kReads)
    {
        spdlog::info("Quest input ignored during reading window, decision {}", m_question);
        return true;
    }
    // The yes is for what the question has named and for nothing else that was said in the same talk.
    const auto any = [&](const auto& acIs) { return std::any_of(m_offers.begin(), m_offers.end(), [&](const Offer& acOffer) { return DecisionOf(acOffer) == m_question && acIs(acOffer); }); };
    if (!any([&](const Offer& acOffer) { return Weigh(acOffer, Cast<TESQuest>(TESForm::GetById(acOffer.Quest))) == Verdict::Take; }))
    {
        spdlog::info("Player says yes, and the step is not ready");
        Utils::ShowHudMessage(any([&](const Offer& acOffer) { return IsThere(acOffer); }) ? "You can't do the same right now." : "Stay with the person they talked to and press G again.");
        return true;
    }
    spdlog::info("Quest consent accepted, decision {}", m_question);
    spdlog::info("Player says yes");
    m_agreed.insert(m_question);
    // It may have taken more than one talk to accept the quest. That is one decision all the same.
    if (const auto asks = std::find_if(m_offers.begin(), m_offers.end(), [&](const Offer& acOffer) { return DecisionOf(acOffer) == m_question; }); asks != m_offers.end())
    {
        m_refused.erase(asks->Quest);
        if (const Step* pStep = FindStep(asks->Quest, asks->Stage); !asks->RecallUntil && asks->Kept && pStep && !pStep->Asks && !(pStep->Accepts && !Accepted(Cast<TESQuest>(TESForm::GetById(asks->Quest)))))
            m_catchingUp.insert(asks->Quest);
        const auto takesOn = [&](const Offer& acOffer) { const Step* pStep = FindStep(acOffer.Quest, acOffer.Stage); return pStep && pStep->Accepts && !pStep->Asks; };
        if (takesOn(*asks))
            for (const Offer& offer : m_offers)
                if (offer.Quest == asks->Quest && takesOn(offer))
                    m_agreed.insert(DecisionOf(offer));
        for (const Offer& offer : m_offers)
            if (const Step* pStep = FindStep(offer.Quest, offer.Stage); pStep && m_agreed.contains(DecisionOf(offer)) && m_asked.contains(KeyOf(*pStep)))
                m_asked[KeyOf(*pStep)].Got = Reply::kYes;
    }
    m_question = 0;
    m_nextLook = 0;
    return true;
}

// The quest is over here. If it starts anew, everything about it is news again. A companion beside this player may have taken it on once
// more by now, and that still counts.
void StepService::Close(const uint32_t aQuest) noexcept
{
    std::erase_if(m_offers, [aQuest](const Offer& acOffer) { return acOffer.Quest == aQuest && !acOffer.Next; });
    if (std::none_of(m_offers.begin(), m_offers.end(), [aQuest](const Offer& acOffer) { return acOffer.Quest == aQuest; }))
        m_theirs.erase(aQuest);
    m_joining.erase(aQuest);
    m_joined.erase(aQuest);
    m_invited.erase(aQuest);
    m_behind.erase(aQuest);
    m_refused.erase(aQuest);
    m_catchingUp.erase(aQuest);
    for (auto it = m_asked.begin(); it != m_asked.end();)
        it = it->first >> 16 == aQuest ? m_asked.erase(it) : std::next(it);
}

// Whoever has left may come back with an older save, even before the next look. Their words still wait, but no longer count without a question.
void StepService::Roster(std::span<const uint32_t> aMembers) noexcept
{
    for (Offer& offer : m_offers)
        if (std::find(aMembers.begin(), aMembers.end(), offer.Id) == aMembers.end())
            offer.SyncToken = 0;
}

// Who has waited long for a step keeps it when the connection breaks or a save is loaded. Every look asks everything anew.
void StepService::Forget() noexcept
{
    m_seen.clear();
    std::erase_if(m_offers, [](const Offer& acOffer) { return !acOffer.Anywhere || acOffer.RecallUntil; });
    const auto theirs = std::exchange(m_theirs, {});
    for (Offer& offer : m_offers)
    {
        offer.Id = 0; // A server that has started anew gives the numbers to others.
        offer.SyncToken = 0;
        if (theirs.contains(offer.Quest))
            m_theirs.insert(offer.Quest);
    }
    for (Taken& taken : m_taken)
        taken.Step.Id = 0; // It may have to wait once more.
    m_joining.clear();
    m_joined.clear();
    m_agreed.clear();
    m_catchingUp.clear();
    m_question = 0;
}

// What was done before the party came together is nobody's news. Somebody may speak before this game has looked at its new party.
void StepService::Join(const uint64_t aMembership) noexcept
{
    if (std::exchange(m_offered, aMembership) != aMembership)
        Forget();
}

// Whether a step was told by this member. Two can have the same name, and whoever has come back has another number.
bool StepService::IsFrom(const Offer& acOffer, const uint32_t aMember, const String& acName) const noexcept
{
    return acOffer.Id == aMember || (acOffer.Player == acName && !m_world.GetPartyService().IsMember(acOffer.Id));
}

// Steps of somebody who is not in this party right now do not count.
bool StepService::InParty(const Offer& acOffer) const noexcept
{
    return TellerOf(acOffer) != 0;
}

// The number that whoever told of a step has right now, or 0
uint32_t StepService::TellerOf(const Offer& acOffer) const noexcept
{
    const auto& party = m_world.GetPartyService();
    const auto& players = party.GetPlayers();
    const auto teller = std::find_if(players.begin(), players.end(), [&](const auto& acPlayer) { return party.IsMember(acPlayer.first) && IsFrom(acOffer, acPlayer.first, acPlayer.second); });
    return teller == players.end() ? 0 : teller->first;
}

// Whether words that this player has not heard may wait until they stand beside the same person. A job that begins anew, or one that leads
// every player somewhere else, would mix them up with those for the next one.
bool StepService::Keeps(const uint32_t aQuest, const uint32_t aRound) const noexcept
{
    const auto* pQuest = Cast<TESQuest>(TESForm::GetById(aQuest));
    const auto own = m_rounds.find(aQuest);
    return pQuest && !aRound && (own == m_rounds.end() || !own->second) && !(pQuest->flags & TESQuest::Flags::AllowRepeatStages) && Of(Tables::Seeks, aQuest).empty();
}

// Whether whoever they talked to is there for this player as well. If a member has gone, their words wait for them to come back.
// Nobody is offered a quest from before in front of somebody who may have it, unless the companion who has taken it on is there.
bool StepService::IsThere(const Offer& acOffer) const noexcept
{
    auto* pSpeaker = Cast<TESObjectREFR>(TESForm::GetById(acOffer.Speaker));
    const uint32_t teller = TellerOf(acOffer);
    if (!teller)
        return false;
    if (!acOffer.Kept)
        return acOffer.Anywhere ? !IsGone(pSpeaker) : IsHere(pSpeaker);
    return IsHere(pSpeaker) && Gardner::WithinReach(pSpeaker->position, PlayerCharacter::Get()->position, kBeside) &&
           (!Accepting(acOffer.Quest, acOffer.Stage) || IsHere(m_world.GetCharacterService().ResolveRemotePlayer(teller)));
}

// What a yes is about: a choice or a price by itself, or taking on a quest with all steps of that talk that belong to it. Talks are
// counted from 1, so only what is no step has 0.
uint64_t StepService::DecisionOf(const Offer& acOffer) noexcept
{
    return DecisionOf(acOffer.Talk, FindStep(acOffer.Quest, acOffer.Stage));
}

uint64_t StepService::DecisionOf(const uint32_t aTalk, const Step* apStep) noexcept
{
    return apStep ? uint64_t{aTalk} << 16 | (apStep->Asks ? apStep->Stage : 0) : 0;
}

// The yes has done its work, unless something else still waits that belongs to it.
void StepService::Decided(const uint64_t aDecision) noexcept
{
    if (std::none_of(m_offers.begin(), m_offers.end(), [aDecision](const Offer& acOffer) { return DecisionOf(acOffer) == aDecision; }))
        m_agreed.erase(aDecision);
}

// Whoever only talked to a stand-in may have talked to anybody.
bool StepService::SpokeTo(const uint32_t aSpeaker, const uint64_t aNow, const uint64_t aWithin) const noexcept
{
    const auto& story = m_world.GetStoryService();
    return story.SpokeTo(aSpeaker, aNow, aWithin) || story.SpokeTo(StoryService::kSomebody, aNow, std::min(aWithin, kSomebodys));
}

// An answer that a check is content with
constexpr int32_t TrueFor(const Check& acCheck) noexcept
{
    return acCheck.Value + (acCheck.Is == Relation::Not || acCheck.Is == Relation::Above) - (acCheck.Is == Relation::Below);
}

// Whoever has the roles that the lines of a quest ask for
Vector<std::pair<uint16_t, uint32_t>> StepService::SpeakersOf(TESQuest* apQuest) const noexcept
{
    Vector<std::pair<uint16_t, uint32_t>> result;
    for (const Step& step : Of(Tables::Steps, apQuest->formID))
        for (const Way& way : std::span{Tables::Ways}.subspan(step.First, step.Count))
            for (const Check& check : std::span{Tables::Checks}.subspan(way.First, way.Count))
                if (check.Asks == Fact::Speaker && check.About == apQuest->formID && std::none_of(result.begin(), result.end(), [&](const auto& acOther) { return acOther.first == check.Stage; }))
                    if (const auto* pRole = apQuest->GetAliasedRef(check.Stage))
                        result.emplace_back(check.Stage, pRole->formID);
    return result;
}

// Whose words have taken a quest on. Many steps come with the end of a line, and by then this player may talk to the next one
// already. Every line says who can speak it. If it was none of them, nobody is named, and the others have the talk themselves.
// Whoever is dead by now has fallen after the talk. Then their death has taken the quest on and not what they said.
uint32_t StepService::SpeakerOf(const uint32_t aQuest, const Vector<uint16_t>& acStages, const Vector<uint32_t>& acSpoken, const Seen* apBefore, const bool aSure) const noexcept
{
    const auto fell = [](const uint32_t aWho) { return IsGone(Cast<TESObjectREFR>(TESForm::GetById(aWho))); };
    if (!aSure && acSpoken.size() < 2)
        return acSpoken.empty() || fell(acSpoken.front()) ? 0 : acSpoken.front();
    Vector<std::span<const Check>> lines;
    for (const uint16_t stage : acStages)
        if (const Step* pStep = FindStep(aQuest, stage))
            for (const Way& way : std::span{Tables::Ways}.subspan(pStep->First, pStep->Count))
                if (const auto asks = std::span{Tables::Checks}.subspan(way.First, way.Count); std::any_of(asks.begin(), asks.end(), Names))
                    lines.push_back(asks);
    // Only who speaks matters here. The rest was true when they said it. The last words of a quest often end it, and nobody has a role
    // in it any more.
    const auto& story = m_world.GetStoryService();
    const auto had = [&](const Check& acCheck, const uint32_t aWho)
    {
        return apBefore && acCheck.Asks == Fact::Speaker && acCheck.About == aQuest &&
               std::find(apBefore->Speakers.begin(), apBefore->Speakers.end(), std::pair{acCheck.Stage, aWho}) != apBefore->Speakers.end();
    };
    for (const uint32_t who : acSpoken)
        for (const auto& line : lines)
            if (!fell(who) && Holds(line, [&](const Check& acCheck) { return !Names(acCheck) ? TrueFor(acCheck) : had(acCheck, who) ? 1 : story.Answer(acCheck, who); }))
                return who;
    return 0;
}

// Whether this player's own words have brought what comes with a step. Each part counts from the moment it is seen, wherever it is now.
// What came out of a list looks like anything else, and somebody whom the quest can't name here has nothing to give. If nothing but
// those could tell, it rather comes once than twice.
bool StepService::Came(Taken& aTaken) const noexcept
{
    const auto now = CarriedOf(*aTaken.pWay, aTaken.Roles);
    const auto gains = GainsOf(*aTaken.pWay);
    bool all = true;
    for (size_t i = 0; i < gains.size(); ++i)
    {
        const bool gives = IsGift(gains[i].What);
        const auto* pItem = gains[i].What == Gives::Item ? TESForm::GetById(gains[i].About) : nullptr;
        const bool role = gains[i].What == Gives::RoleItem || gains[i].What == Gives::RolePrice;
        if ((!gives && !IsPrice(gains[i].What)) || (pItem && pItem->formType == FormType::LeveledItem) || (role && !aTaken.Roles[i]))
            continue;
        // Gold comes and goes all the time. One change of just this amount is the line's own, more or less of it is something else.
        const int64_t change = now[i] - std::exchange(aTaken.Last[i], now[i]);
        if (gains[i].About != kCoins || change == (gives ? gains[i].Number : -gains[i].Number))
            aTaken.Alone |= 1u << i;
        // Other things of the same kind may come and go during the talk.
        aTaken.Carried[i] = gives ? std::min(aTaken.Carried[i], now[i]) : std::max(aTaken.Carried[i], now[i]);
        if (std::abs(now[i] - aTaken.Carried[i]) >= gains[i].Number)
            aTaken.Shown |= 1u << i;
        all &= (aTaken.Shown >> i & 1) != 0;
    }
    return all;
}

bool StepService::Runs(const uint32_t aQuest) const noexcept
{
    return m_world.GetStoryService().Answer({aQuest, 0, 0, Fact::Running, Relation::Equal, false}) != 0;
}

// Everybody accepts a quest themselves. That has happened once the journal shows one of its goals.
bool StepService::Accepted(TESQuest* apQuest) const noexcept
{
    const auto* pNative = m_world.ctx().at<PapyrusService>().Get("Quest", "IsObjectiveDisplayed");
    if (!pNative)
        return false;
    const PapyrusFunction<bool, TESQuest, int32_t> displayed(pNative);
    for (const auto* pObjective : apQuest->objectives)
        if (pObjective && displayed(apQuest, pObjective->stageId))
            return true;
    return false;
}

const char* StepService::NameInJournal(const uint32_t aQuest) const noexcept
{
    auto* pQuest = Cast<TESQuest>(TESForm::GetById(aQuest));
    return pQuest && Runs(aQuest) && Accepted(pQuest) ? NameOf(pQuest) : nullptr;
}

const char* StepService::GoalInJournal(const uint32_t aQuest) const noexcept
{
    auto* pQuest = Cast<TESQuest>(TESForm::GetById(aQuest));
    return pQuest && Runs(aQuest) ? OpenGoal(m_world.ctx().at<PapyrusService>(), pQuest) : nullptr;
}

Vector<std::pair<uint32_t, uint16_t>> StepService::Current() const noexcept
{
    Vector<std::pair<uint32_t, uint16_t>> result;
    uint32_t last{};
    for (const Step& step : Tables::Steps)
    {
        if (step.Quest == std::exchange(last, step.Quest))
            continue;
        auto* pQuest = Cast<TESQuest>(TESForm::GetById(last));
        if (pQuest && Runs(last) && Accepted(pQuest))
            result.emplace_back(last, pQuest->currentStage);
    }
    return result;
}

Vector<std::pair<uint32_t, uint16_t>> StepService::Waiting() const noexcept
{
    Vector<std::pair<uint32_t, uint16_t>> result;
    for (const Offer& offer : m_offers)
        if (offer.Stage)
            result.emplace_back(offer.Quest, offer.Stage);
    return result;
}

// Tells the party how this player's quests have gone on since the last look
void StepService::Tell(const uint64_t aNow, const bool aFresh) noexcept
{
    // Only a talk counts for others. Whatever else moves a quest on does that in every game by itself.
    const auto spoken = m_world.GetStoryService().Spoken(aNow, kLastWords);
    // Where the quests of a loaded save stand has to reach the others, so it waits for somebody to hear it. Said on arrival as well, it
    // already puts right what the server remembers from before the load.
    const bool company = m_world.GetPartyService().GetPartyMembers().size() > 1;
    const bool loaded = m_loaded && (company || aFresh);
    m_loaded &= !company;
    uint32_t last{};
    for (const Step& step : Tables::Steps)
    {
        if (step.Quest == last)
            continue;
        last = step.Quest;
        auto* pQuest = Cast<TESQuest>(TESForm::GetById(last));
        // Nobody hears what this player does between a load and the way back to the party. Something of it may have taken the place of
        // a step that others still wait for.
        if (loaded && pQuest)
        {
            RequestQuestStep stands;
            stands.Step.Loaded = true;
            stands.Step.Round = m_rounds[last];
            stands.Step.Before = DoneStages(pQuest);
            if (!stands.Step.Before.empty() && m_world.GetModSystem().GetServerModId(last, stands.Step.Quest) && stands.Step.Valid())
                m_loaded |= !m_transport.Send(stands);
        }
        const bool runs = pQuest && Runs(last);
        auto before = m_seen.find(last);
        // The last step may end the quest, so one that ran at the last look is looked at once more.
        if (!pQuest || (!runs && before == m_seen.end()))
            continue;

        auto done = DoneStages(pQuest);
        // Some jobs begin anew before the next look. Within one save nothing else makes a quest forget what it has done.
        if (runs && before != m_seen.end() && !std::includes(done.begin(), done.end(), before->second.Done.begin(), before->second.Done.end()))
        {
            // Words for the last job may have come since the last look.
            const auto& shared = m_shared[last];
            const uint32_t own = m_rounds[last];
            m_rounds[last] += before->second.Accepted;
            std::erase_if(m_offers, [&](const Offer& acOffer)
            {
                const auto job = shared.find(acOffer.Player);
                return acOffer.Quest == last && acOffer.Stage && !acOffer.Next && !Accepting(last, acOffer.Stage) && job != shared.end() && job->second.Own == own &&
                       acOffer.Round <= job->second.Round;
            });
            m_joined.erase(last);
            m_seen.erase(before);
            before = m_seen.end();
        }
        const bool ran = before != m_seen.end();
        // Now this player can take on the next job as well, and what was said for the last one is of no use any more.
        if (runs && !ran)
        {
            std::erase_if(m_offers, [last](const Offer& acOffer) { return acOffer.Quest == last && acOffer.Past; });
            for (Offer& offer : m_offers)
                offer.Next &= offer.Quest != last;
        }
        Seen now{std::move(done), (ran && before->second.Accepted) || Accepted(pQuest)};
        if (now.Accepted)
            m_asked.erase(uint64_t{last} << 16); // A question about taking it on has done its work. The next job is another one.
        if (runs && now.Accepted && !spoken.empty())
            now.Speakers = SpeakersOf(pQuest);
        RequestQuestStep request;
        request.Step.Round = m_rounds[last];
        if (ran)
            request.Step.Before = before->second.Done;
        // Many quests begin with the words that accept them. They did not run at the last look, so all of it is new.
        if (ran || !aFresh)
        {
            std::set_difference(now.Done.begin(), now.Done.end(), request.Step.Before.begin(), request.Step.Before.end(),
                                std::back_inserter(request.Step.Since));
            // These are observations, before echo filtering. A retry can report the same delta.
            // A poll is a set, never a causal order or a receipt for the fragment's side effects.
            for (const auto observed : request.Step.Since)
                spdlog::info("Quest poll {:X} saw stage {}, current {}, running {}, round {}, tick {}", last, observed, pQuest->currentStage, runs, request.Step.Round, aNow);
            std::erase_if(request.Step.Since, [&](const uint16_t aStage)
            { return std::any_of(m_taken.begin(), m_taken.end(), [&](const Taken& acTaken) { return acTaken.Step.Quest == last && acTaken.Step.Stage == aStage; }); });
        }
        // Whoever got only the beginning from a companion and then came to the rest without them has taken the quest on themselves.
        if (std::any_of(request.Step.Since.begin(), request.Step.Since.end(), [&](const uint16_t aStage)
            {
                return Accepting(last, aStage) && (std::find(spoken.begin(), spoken.end(), StoryService::kSomebody) != spoken.end() ||
                                                   SpeakerOf(last, {aStage}, spoken, ran ? &before->second : nullptr, true));
            }))
        {
            m_joined.erase(last);
            m_joining.erase(last);
        }
        // Nobody passes on a quest that somebody else has taken on for them.
        request.Step.Accepted = !aFresh && now.Accepted && !(ran && before->second.Accepted) && !m_joined.contains(last);
        // Everybody who is there hears of it. One may have it already while another one lacks it.
        const auto& since = request.Step.Since;
        const uint32_t who = SpeakerOf(last, since, spoken, ran ? &before->second : nullptr);
        GameId speaker{};
        if (who && who < StoryService::kSomebody)
            m_world.GetModSystem().GetServerModId(who, speaker);
        const bool news = speaker && std::any_of(since.begin(), since.end(), [&](uint16_t aStage) { return FindStep(last, aStage) != nullptr; });
        if (news || request.Step.Accepted)
        {
            request.Step.Speaker = speaker;
            request.Step.Late = m_late;
            request.Step.Goals = GoalsOf(pQuest);
            if (m_world.GetModSystem().GetServerModId(last, request.Step.Quest) && request.Step.Valid())
            {
                // What did not get out is still news at the next look.
                if (!m_transport.Send(request))
                    continue;
                spdlog::info("Quest {:X} went on here by {} stages, accepted {}", last, request.Step.Since.size(), request.Step.Accepted);
            }
        }
        if (runs)
            m_seen[last] = std::move(now);
        else
        {
            // Some offers come and go with every visit. Only a job that somebody had can be over.
            m_rounds[last] += now.Accepted;
            m_seen.erase(last);
            Close(last);
        }
    }
}

// Where a quest leads this player, in numbers that two players can compare. Only what the game's makers placed is the same in every
// game. Two players may also have found only a part of it by now.
Vector<uint32_t> StepService::GoalsOf(TESQuest* apQuest) const noexcept
{
    Vector<uint32_t> goals;
    for (const Seek& seek : Of(Tables::Seeks, apQuest->formID))
    {
        const auto* pReference = apQuest->GetAliasedRef(seek.Role);
        GameId id{};
        const bool known = pReference && pReference->formID < 0xFF000000 && m_world.GetModSystem().GetServerModId(pReference->formID, id);
        goals.push_back(known ? std::max(((2166136261u ^ id.ModId) * 16777619u ^ id.BaseId) * 16777619u, 1u) : 0);
    }
    return goals;
}

bool StepService::CanReceive(const Way& acWay) const noexcept
{
    const auto& functions = m_world.ctx().at<PapyrusService>();
    const auto gains = GainsOf(acWay);
    return std::all_of(gains.begin(), gains.end(), [&](const Gain& acGain)
    {
        auto* pForm = acGain.About ? TESForm::GetById(acGain.About) : nullptr;
        if (!NativeFor(functions, acGain.What) || (acGain.About && !pForm))
            return false;
        if (acGain.What != Gives::RolePrice)
            return true;
        auto* pQuest = Cast<TESQuest>(pForm);
        const auto* pItem = pQuest ? pQuest->GetAliasedRef(acGain.Role) : nullptr;
        const auto* pPlayer = PlayerCharacter::Get();
        return pItem && pItem->baseForm && pPlayer && pPlayer->GetItemCountInInventory(pItem->baseForm) >= acGain.Number;
    });
}

// What the line gave the companion, by the same script functions. Goals, counters and friends can't come twice, things can, so what has
// come already is left out. Whoever has lost the price since the step was taken gets the rest all the same. The quest may need it, and
// it can't come any more in another way.
void StepService::Receive(const Taken& acTaken, const uint32_t aCame) const noexcept
{
    const auto gains = GainsOf(*acTaken.pWay);
    const auto& functions = m_world.ctx().at<PapyrusService>();
    auto* pPlayer = PlayerCharacter::Get();
    for (size_t i = 0; i < gains.size(); ++i)
    {
        const Gain& gain = gains[i];
        const uint32_t role = i < acTaken.Roles.size() ? acTaken.Roles[i] : 0;
        const void* pNative = NativeFor(functions, gain.What);
        auto* pForm = gain.About ? TESForm::GetById(gain.About) : nullptr;
        auto* pQuest = Cast<TESQuest>(pForm);
        if (!pPlayer || !pNative || (gain.About && !pForm) || ((aCame >> i & 1) && (IsGift(gain.What) || IsPrice(gain.What))))
            continue;
        spdlog::info("It also brings kind {} of {:X}, role {}, number {}", static_cast<int>(gain.What), gain.About, gain.Role, gain.Number);
        switch (gain.What)
        {
        case Gives::Item: Run<TESObjectREFR, TESForm*, int32_t, bool>(pNative, pPlayer, pForm, gain.Number, false); break;
        case Gives::RoleItem:
            if (TESForm* pItem = role ? TESForm::GetById(role) : nullptr)
                Run<TESObjectREFR, TESForm*, int32_t, bool>(pNative, pPlayer, pItem, gain.Number, false);
            break;
        case Gives::RolePrice:
            // Whoever it was meant for has it afterwards, as if this player had given it to them.
            if (auto* pItem = role ? Cast<TESObjectREFR>(TESForm::GetById(role)) : nullptr; pItem && pItem->baseForm && pPlayer->GetItemCountInInventory(pItem->baseForm) >= gain.Number)
                Run<TESObjectREFR, TESForm*, int32_t, bool, TESObjectREFR*>(pNative, pPlayer, pItem, gain.Number, false, Cast<TESObjectREFR>(TESForm::GetById(acTaken.Step.Speaker)));
            break;
        case Gives::Price:
            if (pPlayer->GetItemCountInInventory(pForm) >= gain.Number)
                Run<TESObjectREFR, TESForm*, int32_t, bool, TESObjectREFR*>(pNative, pPlayer, pForm, gain.Number, false, nullptr);
            break;
        case Gives::Friend:
        {
            TESForm* pPerson = TESForm::GetById(gain.About ? role : acTaken.Step.Speaker);
            auto* pActor = Cast<Actor>(pPerson);
            if (!pActor || !pActor->baseForm)
                break;
            // Nobody becomes a lesser friend, and an enemy stays one.
            const PapyrusFunction<int32_t, Actor, Actor*> likes(functions.Get("Actor", "GetRelationshipRank"));
            const int32_t rank = likes(pActor, pPlayer);
            if (rank >= 0 && rank < gain.Number)
                Run<Actor, Actor*, int32_t>(pNative, pActor, pPlayer, gain.Number);
            break;
        }
        case Gives::Goal:
            if (pQuest)
                Run<TESQuest, int32_t, bool, bool>(pNative, pQuest, gain.Role, gain.Number != 0, false);
            break;
        case Gives::GoalDone:
            if (pQuest)
                Run<TESQuest, int32_t, bool>(pNative, pQuest, gain.Role, gain.Number != 0);
            break;
        case Gives::Counter:
            if (auto* pGlobal = Cast<TESGlobal>(pForm))
                Run<TESGlobal, float>(pNative, pGlobal, gain.Number);
            break;
        }
    }
}

int32_t StepService::Answer(const Offer& acOffer, const Check& acCheck) const noexcept
{
    if (acCheck.Asks != Fact::Along)
        return m_world.GetStoryService().Answer(acCheck, acOffer.Speaker);
    // With the stone in the bag the same line goes one step further. If the companion had no stone, they can't have said that one.
    return std::any_of(m_offers.begin(), m_offers.end(), [&](const Offer& acOther)
    { return acOther.Player == acOffer.Player && acOther.Quest == acCheck.About && std::binary_search(acOther.Since.begin(), acOther.Since.end(), acCheck.Stage); });
}

Verdict StepService::Weigh(const Offer& acOffer, TESQuest* apQuest, const Way** apWay) const noexcept
{
    const auto& story = m_world.GetStoryService();
    if (!apQuest)
        return Verdict::Never;
    const bool runs = Runs(acOffer.Quest), accepted = runs && Accepted(apQuest);
    // Some quests go on after the stage that completes them, for example if the wrong person was accused of the murders in Windhelm.
    // Whoever completed it in another way than the companion has had an ending, and nobody gets a second one.
    if (story.Answer({acOffer.Quest, 0, 0, Fact::Completed, Relation::Equal, false}))
    {
        const auto done = DoneStages(apQuest);
        const auto marks = Of(Tables::Marks, acOffer.Quest);
        if (!accepted || std::any_of(marks.begin(), marks.end(), [&](const Mark& acMark)
            { return Has(done, acMark.Stage) && !Has(acOffer.Before, acMark.Stage) && !Has(acOffer.Since, acMark.Stage); }))
            return Verdict::Never;
    }
    // Whoever is through with a quest can't accept it any more, even if it ended without being completed.
    if (!acOffer.Stage)
        return accepted || (!runs && !DoneStages(apQuest).empty()) ? Verdict::Never : Verdict::Wait;
    const Step* pStep = FindStep(acOffer.Quest, acOffer.Stage);
    // Somebody may choose one side after the other. Almost anything else that accepts a quest is over then.
    if (accepted && pStep->Accepts && !pStep->Asks && !pStep->Later)
        return Verdict::Never;
    // Some quests begin with a talk. The step itself starts them, unless they are over already.
    const bool ready = runs || (pStep->Begins && DoneStages(apQuest).empty());
    if (!ready || (!accepted && !pStep->Accepts && !pStep->Asks) || !IsThere(acOffer))
        return Verdict::Wait;
    const Way* pWay = nullptr;
    const auto verdict = Judge(acOffer.Stage, std::span{Tables::Ways}.subspan(pStep->First, pStep->Count), Tables::Checks, KnownOf(acOffer.Quest),
                               {acOffer.Before, acOffer.Since}, DoneStages(apQuest), [&](const Check& acCheck) { return Answer(acOffer, acCheck); }, &pWay);
    // Whoever can't get all of it had better talk for themselves.
    if (verdict == Verdict::Take && !CanReceive(*pWay))
        return Verdict::Wait;
    if (apWay)
        *apWay = pWay;
    return verdict;
}

// What a step still waits for, in words for the log
std::string StepService::Reason(const Offer& acOffer, TESQuest* apQuest) const noexcept
{
    const Step* pStep = FindStep(acOffer.Quest, acOffer.Stage);
    auto* pSpeaker = Cast<TESObjectREFR>(TESForm::GetById(acOffer.Speaker));
    if (apQuest && apQuest->IsStageDone(acOffer.Stage))
        return "nothing, as it is done here";
    if (acOffer.Next)
        return "this player's last job to end";
    if (acOffer.Past)
        return "an older save, as it is over here";
    if (!Runs(acOffer.Quest) && !pStep->Begins)
        return "the quest to begin";
    if (!Accepted(apQuest) && !pStep->Accepts && !pStep->Asks)
        return "this player to accept the quest";
    if (!InParty(acOffer))
        return "whoever took it to come back";
    if (acOffer.Kept ? !IsThere(acOffer) : acOffer.Anywhere ? IsGone(pSpeaker) : !IsHere(pSpeaker))
        return fmt::format("{:X}, who is not here", acOffer.Speaker);
    const auto ways = std::span{Tables::Ways}.subspan(pStep->First, pStep->Count);
    const auto done = DoneStages(apQuest);
    const Known known = KnownOf(acOffer.Quest);
    std::string reasons;
    for (const Way& way : ways)
    {
        std::string lacks;
        const auto add = [&](const std::string& acWhat) { lacks += (lacks.empty() ? "" : " and ") + acWhat; };
        auto rest = std::span{Tables::Checks}.subspan(way.First, way.Count);
        for (const Mark& mark : known.Marks)
            if (Lacks(acOffer.Stage, way.From, rest, {{&mark, 1}, known.Brings, known.Besides}, {acOffer.Before, acOffer.Since}, done))
                add(fmt::format("stage {}", mark.Stage));
        while (!rest.empty())
        {
            // One of several is enough.
            const auto last = std::find_if(rest.begin(), rest.end() - 1, [](const Check& acCheck) { return !acCheck.Or; });
            const auto group = rest.first(last - rest.begin() + 1);
            rest = rest.subspan(group.size());
            if (Holds(group, [&](const Check& acCheck) { return Answer(acOffer, acCheck); }))
                continue;
            for (const Check& check : group)
            {
                const int32_t mine = Answer(acOffer, check);
                add(check.Asks == Fact::Done ? fmt::format("stage {} of {:X} to be {}", check.Stage, check.About, mine ? "open" : "done")
                                             : fmt::format("fact {} of {:X} {}, which is {}", static_cast<int>(check.Asks), check.About, check.Stage, mine));
            }
        }
        reasons += (reasons.empty() ? "" : ", or ") + lacks;
        if (reasons.size() > 300)
            break;
    }
    return reasons.empty() ? "what comes with it" : reasons;
}

// The step of a talk that needs this player's own yes: a choice or a price, or a job that leads this player somewhere else than their
// companion. Whatever came with a choice or after it waits until that is done here too. What was said before it does not, because it
// often arrives alone. Two choices of one talk are two questions, as if each had come by itself.
const Step* StepService::NeedsYes(const Offer& acOffer, TESQuest* apQuest) const noexcept
{
    const Step* pStep = FindStep(acOffer.Quest, acOffer.Stage);
    if (!pStep)
        return nullptr;
    const auto brings = Of(Tables::Brings, acOffer.Quest);
    for (const uint16_t stage : acOffer.Since)
        if (const Step* pOther = FindStep(acOffer.Quest, stage); pOther && pOther->Asks && pOther != pStep && !apQuest->IsStageDone(stage) &&
            (ComesWith(brings, stage, acOffer.Stage) || (stage < acOffer.Stage && !pStep->Asks)))
            return pOther;
    if (pStep->Asks)
        return apQuest->IsStageDone(acOffer.Stage) ? nullptr : pStep;
    if (acOffer.RecallUntil)
        return pStep;
    // Whoever comes later may want to have a talk themselves. One yes is enough for all of them in the same quest.
    if (acOffer.Kept)
        return m_catchingUp.contains(acOffer.Quest) ? nullptr : pStep;
    // If taking on the quest is a choice itself that comes later, that one question is enough.
    const auto steps = Of(Tables::Steps, acOffer.Quest);
    if (!pStep->Accepts || Accepted(apQuest) || std::any_of(steps.begin(), steps.end(), [&](const Step& acStep) { return acStep.Accepts && acStep.Asks && acStep.Stage > pStep->Stage; }))
        return nullptr;
    const bool elsewhere = LeadsElsewhere(acOffer, apQuest);
    if (!acOffer.Met && !elsewhere)
        return nullptr;
    // It may take one more talk to accept it, or another companion says the same. Whoever has just said yes is not asked again.
    const auto asked = m_asked.find(KeyOf(*pStep));
    return asked != m_asked.end() && asked->second.Got == Reply::kYes && m_world.GetTick() < asked->second.At + kAskAgain && (asked->second.Elsewhere || !elsewhere) ? nullptr : pStep;
}

bool StepService::LeadsElsewhere(const Offer& acOffer, TESQuest* apQuest) const noexcept
{
    return Gardner::Story::LeadsElsewhere(GoalsOf(apQuest), acOffer.Goals);
}

// The last question about a step, as long as it may not come again. What counts wherever this player is can wait as long as it takes.
const StepService::Asked* StepService::Rests(const Offer& acOffer, const Step& acStep, const uint64_t aNow) const noexcept
{
    const auto it = m_asked.find(KeyOf(acStep));
    // A yes to the quest that does not cover this one was for something else.
    if (it != m_asked.end() && it->second.Got == Reply::kYes && !acStep.Asks)
        return nullptr;
    const bool open = it != m_asked.end() && it->second.Got == Reply::kNone;
    return it != m_asked.end() && aNow < it->second.At + (acOffer.Kept ? open ? kAskAgain : kLeaveAlone : open && !acOffer.Anywhere ? kAskOnce : kAskAgain) ? &it->second : nullptr;
}

// Nobody chooses for somebody else. Asks about one decision at a time, and only when this player could take that very step.
bool StepService::Agreed(const Offer& acOffer, TESQuest* apQuest, const uint64_t aNow) noexcept
{
    const Step* pStep = NeedsYes(acOffer, apQuest);
    const uint64_t decision = DecisionOf(acOffer);
    // A yes to the quest is none to a choice that comes before this step.
    if (!pStep || (pStep->Stage == acOffer.Stage && m_agreed.contains(decision)))
        return true;
    // Whoever has chosen otherwise does not get the rest of it either.
    if (m_question || pStep->Stage != acOffer.Stage || acOffer.Player.empty() || Rests(acOffer, *pStep, aNow))
        return false;
    m_question = decision;
    m_questionAt = aNow;
    // Once shown, a prompt cannot turn into a silent decision when proof arrives.
    for (auto& queued : m_offers)
        if (!queued.RecallUntil && queued.Quest == acOffer.Quest)
            queued.SyncToken = 0;
    spdlog::info("Quest prompt requested, decision {}, quest {:X}, stage {}, round {}, kept {}", decision, acOffer.Quest, acOffer.Stage, acOffer.Round, acOffer.Kept);
    auto& asked = m_asked[KeyOf(*pStep)];
    const bool second = acOffer.RecallUntil && asked.RetryToken && asked.RetryStage == acOffer.Stage;
    asked = {aNow, Reply::kNone, !pStep->Asks && LeadsElsewhere(acOffer, apQuest), asked.Passed};
    asked.Retried = second;
    // What was said without them is a question of its own. Letting that one pass is no answer to whoever asks them in person.
    if (pStep->Accepts && !acOffer.Kept)
        m_refused.insert(acOffer.Quest);
    const char* pName = acOffer.Player.c_str();
    const char* pLabel = pStep->Asks ? LabelOf(*pStep) : nullptr;
    const char* pQuest = NameOf(apQuest);
    const std::string what = pQuest ? fmt::format("\"{}\"", pQuest) : "a quest here";
    spdlog::info("Asks about stage {} of quest {:X}", pStep->Stage, pStep->Quest);
    Utils::ShowHudMessage((pLabel          ? fmt::format("{} has {}. Press G to do the same.", pName, pLabel)
                           : acOffer.RecallUntil ? fmt::format("Recovered one missed talk from {} in {}. Press G to count just this step.", pName, what)
                           : acOffer.Kept && Accepted(apQuest) ? fmt::format("{} is ahead of you in {}. Press G to let their talks count for you too.", pName, what)
                           : asked.Elsewhere
                               ? fmt::format("{} has taken on {}. Yours leads somewhere else. Press G to take it on.", pName, what)
                               : fmt::format("{} has taken on {}. Press G to take it on too.", pName, what))
                              .c_str());
    return false;
}

// Keeps the newest ones
void StepService::Wait(Offer aOffer) noexcept
{
    if (m_offers.size() >= kMostOffers)
        m_offers.erase(m_offers.begin());
    m_offers.push_back(std::move(aOffer));
}

// A step counts once the quest shows it. Only then does this player get what comes with it, and never twice.
void StepService::Settle(const uint64_t aNow) noexcept
{
    const auto time = std::chrono::steady_clock::now();
    const auto* pTopics = MenuTopicManager::Get();
    // Without a server nobody notes whom this player talks to, so any talk may be the one.
    const bool talks = !m_transport.IsOnline() && pTopics && pTopics->menuOpen;
    for (size_t i = 0; i < m_taken.size();)
    {
        Taken& waits = m_taken[i];
        auto* pQuest = Cast<TESQuest>(TESForm::GetById(waits.Step.Quest));
        if (talks || SpokeTo(waits.Step.Speaker, aNow, 2 * kLook))
            waits.Own = time;
        else if (!waits.Own) // Only what comes or goes from now on can be the work of their own words.
            waits.Carried = waits.Last = CarriedOf(*waits.pWay, waits.Roles);
        const bool done = pQuest && pQuest->IsStageDone(waits.Step.Stage);
        const bool came = waits.Own && Came(waits);
        // An own talk that is not over yet may still bring what comes with it.
        const bool brings = waits.Own && !came && time < *waits.Own + std::chrono::milliseconds(kLastWords);
        if (pQuest && (done ? brings : time < waits.At + kSettles))
        {
            ++i;
            continue;
        }
        Taken taken = std::move(m_taken[i]);
        m_taken.erase(m_taken.begin() + i);
        Offer& offer = taken.Step;
        // Whoever has switched this off since gets no second try. Whether the companion is still in the party is asked before it, as ever.
        offer.Anywhere &= m_anywhere || offer.Kept;
        const bool again = !done && pQuest && !offer.RecallUntil && !offer.Matched && !offer.Tries && !m_off && (m_anywhere || offer.Kept || !offer.Far);
        // The yes counts for one more try if there is one.
        if (!again)
            Decided(DecisionOf(offer));
        if (!done)
        {
            // Its code has not run, so another try can't do anything twice.
            spdlog::warn("Stage {} of quest {:X} did not come here, try {}", offer.Stage, offer.Quest, offer.Tries + 1);
            if (again)
            {
                ++offer.Tries;
                offer.Looks = kPatience;
                Wait(std::move(offer));
            }
            continue;
        }
        // Nobody passes on what they were told.
        auto& seen = m_seen[offer.Quest].Done;
        seen.push_back(offer.Stage);
        Tidy(seen);
        // A line may stop halfway, for example if the person it needs is not here. What it did bring does not come again, and what it took is
        // not taken again.
        const uint32_t part = taken.Shown & taken.Alone;
        if (!came && part)
            spdlog::info("This player's own words brought a part of stage {} of quest {:X}, {:b}", offer.Stage, offer.Quest, part);
        Receive(taken, came ? ~0u : part);
        if (Accepting(offer.Quest, offer.Stage) && !taken.Had)
        {
            m_joined.insert(offer.Quest);
            m_joining[offer.Quest] = {offer.Player, offer.Goals, aNow};
        }
        else
            Announce(offer.Player, pQuest, aNow);
    }
}

// The first steps of a talk do not show yet. It is time to tell once a goal is in the journal.
void StepService::Welcome(const uint64_t aNow) noexcept
{
    for (auto it = m_joining.begin(); it != m_joining.end();)
    {
        const auto& [player, goals, at] = it->second;
        if (aNow >= at + kWrites)
        {
            m_joined.erase(it->first);
            it = m_joining.erase(it);
            continue;
        }
        auto* pQuest = Cast<TESQuest>(TESForm::GetById(it->first));
        if (pQuest && !Accepted(pQuest))
        {
            ++it;
            continue;
        }
        const char* pName = pQuest ? NameOf(pQuest) : nullptr;
        // A quest that begins with these words has only now chosen where it leads.
        if (pQuest && !player.empty())
            Utils::ShowHudMessage(((pName ? fmt::format("{} took on \"{}\" for you too.", player.c_str(), pName) : fmt::format("{} took on a quest for you too.", player.c_str())) +
                                   (Gardner::Story::LeadsElsewhere(GoalsOf(pQuest), goals) ? " Yours leads somewhere else." : "")).c_str());
        it = m_joining.erase(it);
    }
}

// Takes over at most one step at a time, because its own code may take the next one. Returns whether it did.
bool StepService::Follow(const uint64_t aNow) noexcept
{
    // Words for which nobody can be named never count here, so there is nothing to wait for. What is only remembered may wait for days.
    const auto open = [&](const uint32_t aQuest)
    { return std::any_of(m_offers.begin(), m_offers.end(), [&](const Offer& acOffer) { return acOffer.Quest == aQuest && acOffer.Speaker && !acOffer.Kept && Accepting(acOffer.Quest, acOffer.Stage); }); };
    const auto asked = [&](const uint32_t aQuest)
    { return std::any_of(m_asked.begin(), m_asked.end(), [&](const auto& acAsked) { return acAsked.first >> 16 == aQuest && aNow < acAsked.second.At + kAskAgain; }); };
    // The question ends with the step it is about. Whoever has asked it may only be loading a save, and then it comes again.
    if (m_question && std::none_of(m_offers.begin(), m_offers.end(), [&](const Offer& acOffer)
    {
        auto* pQuest = DecisionOf(acOffer) == m_question && InParty(acOffer) ? Cast<TESQuest>(TESForm::GetById(acOffer.Quest)) : nullptr;
        const Step* pStep = pQuest ? NeedsYes(acOffer, pQuest) : nullptr;
        return pStep && pStep->Stage == acOffer.Stage;
    }))
        m_question = 0;
    Set<uint32_t> held;
    m_heard.clear();
    for (size_t i = 0; i < m_offers.size();)
    {
        const uint32_t quest = m_offers[i].Quest;
        const uint16_t stage = m_offers[i].Stage;
        const uint32_t speaker = m_offers[i].Speaker;
        // Recovered offers cannot survive movement, a new quest state, an expiry or a changed sender.
        // The authority to ask is checked again even after G and before the ordinary local eligibility tests.
        const auto& recalled = m_offers[i];
        if (recalled.RecallUntil && (aNow >= recalled.RecallUntil || m_anywhere || m_off ||
            !recalled.Id || !IsThere(recalled) || SpokeTo(speaker, aNow, kRefusal) ||
            !m_world.ctx().at<MissionService>().StillMissing(recalled.Id, recalled.SyncToken, quest, stage, aNow)))
        {
            const auto stale = DecisionOf(recalled);
            if (m_question == stale)
            {
                // Preserve the question history. Only an unanswered prompt interrupted
                // at the same speaker may be requested once more, after the cooldown.
                if (aNow < recalled.RecallUntil && !m_anywhere && !m_off && !m_agreed.contains(stale) &&
                    !m_refused.contains(quest) && !SpokeTo(speaker, aNow, kRefusal) && IsThere(recalled) &&
                    m_world.ctx().at<MissionService>().CanMatch(recalled.Id, recalled.SyncToken))
                {
                    const auto* pRule = FindStep(quest, stage);
                    auto it = pRule ? m_asked.find(KeyOf(*pRule)) : m_asked.end();
                    if (it != m_asked.end() && it->second.Got == Reply::kNone && !it->second.Passed && !it->second.Retried)
                    {
                        auto& interrupted = m_asked[KeyOf(*pRule)];
                        interrupted.RetryToken = recalled.SyncToken;
                        interrupted.RetrySpeaker = speaker;
                        interrupted.RetryStage = stage;
                    }
                }
                m_question = 0;
            }
            m_offers.erase(m_offers.begin() + i);
            Decided(stale);
            continue;
        }
        // Whoever has talked to the same person and does not have the quest may have said no.
        m_offers[i].Met |= m_refused.contains(quest) || SpokeTo(speaker, aNow, kRefusal);
        auto* pQuest = Cast<TESQuest>(TESForm::GetById(quest));
        const bool taken = std::any_of(m_taken.begin(), m_taken.end(), [&](const Taken& acTaken) { return acTaken.Step.Quest == quest && acTaken.Step.Stage == stage; });
        const Way* pWay = nullptr;
        auto verdict = taken ? Verdict::Never : m_offers[i].Next ? Verdict::Wait : Weigh(m_offers[i], pQuest, &pWay);
        if (m_offers[i].Past && verdict == Verdict::Take)
            verdict = Verdict::Wait;
        // Some quests would run the code of a step twice if this player's own words brought it once more.
        const bool repeats = pQuest && pQuest->flags & TESQuest::Flags::AllowRepeatStages;
        // The same goes for what a line gives or costs.
        const bool speaks = m_world.GetStoryService().SpokeWith(aNow, repeats ? kLastWords : kOwnWords) != 0 || (pWay && pWay->Gains && SpokeTo(speaker, aNow, kLastWords));
        // What comes after a step that has to wait for a scene waits as well.
        const bool scene = verdict == Verdict::Take && !FindStep(quest, stage)->Cuts && SceneFirst(pQuest, stage);
        if (scene)
        {
            held.insert(quest);
            m_heard.emplace_back(quest, stage);
        }
        // Some talks come to a step or two before the companion has made up their mind about the quest.
        const bool early = Accepting(quest, stage) && !m_theirs.contains(quest);
        // The yes was for what this player had then. If they come by the same things again, they are asked again.
        const uint64_t decision = DecisionOf(m_offers[i]);
        if (verdict == Verdict::Wait && uint16_t(decision) && IsThere(m_offers[i]) && m_agreed.erase(decision))
            m_asked.erase(KeyOf(*FindStep(quest, stage)));
        if (m_offers[i].Kept && stage && verdict == Verdict::Wait && !m_question && !m_behind.contains(quest) && IsThere(m_offers[i]) && Behind(m_offers[i], pQuest))
            Remind(m_offers[i], pQuest);
        const bool silent = !m_question;
        const bool eligible = verdict == Verdict::Take && !speaks && !early && !held.contains(quest);
        auto& pending = m_offers[i];
        bool waitForProof = false;
        // Only the consent for a single, already eligible, missed line can be inferred.
        // Never grant the quest-wide catching-up permission that pressing G would set.
        if (eligible && pending.SyncToken && !pending.RecallUntil && pending.Kept && pending.Far && !pending.Met && !pending.Again &&
            !pending.Next && !pending.Past && !pending.Round && !pending.Tries && !pending.OnTheWay &&
            pending.Since.size() == 1 && pending.Since[0] == stage && !m_anywhere && !m_off && silent &&
            !repeats && pWay && !pWay->Gains && m_taken.empty() && !m_agreed.contains(decision) &&
            !m_catchingUp.contains(quest) && !m_refused.contains(quest) && !asked(quest) &&
            pending.Id && pending.Id == TellerOf(pending) && Keeps(quest, pending.Round))
        {
            const auto& sync = m_world.ctx().at<MissionService>();
            const auto* pStep = FindStep(quest, stage);
            const auto* pRef = Cast<TESObjectREFR>(TESForm::GetById(speaker));
            if (pStep && !pStep->Asks && !pStep->Accepts && !pStep->Begins && !pStep->Cuts && !pStep->Later &&
                pStep->Count == 1 && !m_asked.contains(KeyOf(*pStep)) && pRef && pRef->baseForm &&
                !LeadsElsewhere(pending, pQuest) && pending.Before == DoneStages(pQuest) &&
                sync.CanMatch(pending.Id, pending.SyncToken))
            {
                if (!pending.SyncWait)
                    pending.SyncWait = aNow;
                pending.Matched = sync.MatchesOffer(pending.Id, pending.SyncToken, quest, stage,
                                                    pRef->baseForm->formID, pending.Before, aNow);
                waitForProof = !pending.Matched && aNow >= pending.SyncWait && aNow - pending.SyncWait < 2500;
            }
        }
        const bool take = eligible && (pending.Matched || (!waitForProof && Agreed(pending, pQuest, aNow)));
        // The time to answer begins with the question, and it is the same for every question. What comes after it may wait longer.
        if (silent && m_question)
            for (Offer& offer : m_offers)
                if (offer.Talk == m_offers[i].Talk)
                    offer.Looks = DecisionOf(offer) == m_question ? kPatienceToAgree : std::max(offer.Looks, kPatienceToAgree);
        // Nobody is told to accept a quest in a talk as long as it may still come this way, and a question waits for the one before it.
        // It ends some time, wherever this player is, unless nobody could answer it yet. What only waits for the end of an own talk, or
        // has its yes, is not given up.
        // Whoever only walks past is asked once more when they come back. The second time is an answer as well.
        if (m_offers[i].Kept && m_question == decision && !IsThere(m_offers[i]))
        {
            auto& passed = m_asked[KeyOf(*FindStep(quest, stage))];
            passed.Got = passed.Passed ? Reply::kNo : Reply::kNone;
            passed.Passed = true;
            m_question = 0;
        }
        const Step* pAsks = stage && verdict != Verdict::Never ? NeedsYes(m_offers[i], pQuest) : nullptr;
        const uint64_t needed = pAsks ? DecisionOf(m_offers[i].Talk, pAsks) : decision;
        const bool asksNow = pAsks && m_question == needed, agreed = m_agreed.contains(needed);
        const Asked* pAsked = pAsks && !asksNow ? Rests(m_offers[i], *pAsks, aNow) : nullptr;
        const bool waits = !stage ? open(quest)
                                  : (!InParty(m_offers[i]) && ++m_offers[i].Gone <= kReturns) || early || (pAsks && m_question && !asksNow) || (verdict == Verdict::Take && (speaks || agreed)) ||
                                        (pAsked && pAsked->Got == Reply::kNone) || (m_offers[i].Anywhere && !asksNow && (!pAsked || m_offers[i].Kept));
        // What it waited for at first often passes at once. The log says it after some seconds and once more at the end.
        const bool last = !waits && m_offers[i].Looks <= 1;
        // What it lacked at first may be there by now while something else holds it up.
        if (const bool ready = verdict == Verdict::Take; std::exchange(m_offers[i].Ready, ready) != ready)
            m_offers[i].Seen = 0;
        if (stage && !take && verdict != Verdict::Never && (last || ++m_offers[i].Seen == kSaysWhy))
            spdlog::info("Stage {} of quest {:X} {} for {}", stage, quest, last ? "waited in vain" : "waits",
                         scene ? "a scene to end" : verdict == Verdict::Wait ? Reason(m_offers[i], pQuest) : pAsks ? "a yes" : speaks ? "this player's own talk" : "the step before it");
        if (!take && verdict != Verdict::Never && (waits || --m_offers[i].Looks))
        {
            ++i;
            continue;
        }
        // Whoever lets the time pass has said no.
        if (!take && asksNow && pAsks->Stage == stage)
        {
            spdlog::info("Quest offer closed without acceptance, decision {}, quest {:X}, stage {}", decision, quest, stage);
            m_asked[KeyOf(*pAsks)].Got = Reply::kNo;
        }
        if (!take && verdict != Verdict::Never && m_offers[i].Kept)
        {
            m_question = 0;
            m_offers[i++].Looks = kPatienceToAgree;
            continue;
        }
        Offer offer = std::move(m_offers[i]);
        m_offers.erase(m_offers.begin() + i);
        if (take)
        {
            auto roles = RolesOf(*pWay);
            auto carried = CarriedOf(*pWay, roles);
            m_taken.push_back({std::move(offer), pWay, std::chrono::steady_clock::now(), std::move(roles), carried, carried});
            m_taken.back().Had = Accepted(pQuest);
            const auto& sent = m_taken.back().Step;
            if (sent.Matched || sent.RecallUntil)
                m_world.ctx().at<MissionService>().Expect(sent.Id, sent.SyncToken, quest, stage, aNow);
            if (sent.Matched)
                spdlog::info("Mission sync matched one missed line, quest {:X} stage {} player {} tick {}", quest, stage, m_taken.back().Step.Id, aNow);
            const bool done = pQuest->ScriptSetStage(stage);
            spdlog::info("Stage {} of quest {:X} counts here too, {}", stage, quest, done);
            Settle(aNow);
            Welcome(aNow);
            return true;
        }
        Decided(decision);
        if (verdict != Verdict::Wait)
            continue;
        if (!offer.Anywhere && InParty(offer) && (!offer.OnTheWay || IsThere(offer)) && (stage ? Behind(offer, pQuest) : !asked(quest)))
            Remind(offer, pQuest);
        // Their own quest may still come as far.
        if (stage && speaker && !offer.Anywhere && !offer.Next && !offer.Past && pQuest && InParty(offer) && Keeps(quest, offer.Round))
        {
            offer.Anywhere = offer.Kept = offer.Far = true;
            offer.Looks = kPatienceToAgree;
            Wait(std::move(offer));
        }
    }
    return false;
}

// Whether this player has accepted the quest too but still lacks something that the companion had done before
bool StepService::Behind(const Offer& acOffer, TESQuest* apQuest) const noexcept
{
    const Step* pStep = FindStep(acOffer.Quest, acOffer.Stage);
    const auto ways = std::span{Tables::Ways}.subspan(pStep->First, pStep->Count);
    const auto done = DoneStages(apQuest);
    return Runs(acOffer.Quest) && Accepted(apQuest) && std::all_of(ways.begin(), ways.end(), [&](const Way& acWay)
    { return Lacks(acOffer.Stage, 0, std::span{Tables::Checks}.subspan(acWay.First, acWay.Count), KnownOf(acOffer.Quest), {acOffer.Before, acOffer.Since}, done); });
}

void StepService::Invited(const uint32_t aQuest, const uint32_t aSpeaker, const String& acPlayer) noexcept
{
    m_invited.insert(aQuest);
    m_invitation = {aSpeaker, acPlayer, m_world.GetTick()};
}

// Says once for each quest why a companion's steps do not count here
void StepService::Remind(const Offer& acOffer, TESQuest* apQuest) noexcept
{
    const char* pQuest = NameOf(apQuest);
    if (!acOffer.Stage && acOffer.Speaker && acOffer.Speaker == m_invitation.Speaker && acOffer.Player == m_invitation.Player && m_world.GetTick() < m_invitation.At + kAskAgain)
        return;
    if (acOffer.Player.empty() || !pQuest || !(acOffer.Stage ? m_behind : m_invited).insert(acOffer.Quest).second)
        return;
    const char* pName = acOffer.Player.c_str();
    spdlog::info("Player is told that somebody {} quest {:X}", acOffer.Stage ? "is ahead of them in" : "is on", acOffer.Quest);
    if (!acOffer.Stage)
        Utils::ShowHudMessage(fmt::format("{} is on \"{}\". Accept it yourself to go on together.", pName, pQuest).c_str());
    else if (const char* pGoal = OpenGoal(m_world.ctx().at<PapyrusService>(), apQuest))
        Utils::ShowHudMessage(fmt::format("{} is ahead of you in \"{}\". Your goal is still: {}", pName, pQuest, pGoal).c_str());
    else
        Utils::ShowHudMessage(fmt::format("{} is ahead of you in \"{}\".", pName, pQuest).c_str());
}

void StepService::Announce(const String& acName, TESQuest* apQuest, const uint64_t aNow) noexcept
{
    const char* pQuest = NameOf(apQuest);
    if (acName.empty() || !pQuest)
        return;
    if (const auto told = m_told.find(apQuest->formID); told != m_told.end() && aNow < told->second + kTellAgain)
        return;
    m_told[apQuest->formID] = aNow;
    Utils::ShowHudMessage(fmt::format("{} spoke for you too: {}", acName.c_str(), pQuest).c_str());
}

bool StepService::IsReady() const noexcept
{
    const auto* pPlayer = PlayerCharacter::Get();
    auto* pUI = UI::Get();
    return pPlayer && pPlayer->parentCell && !pPlayer->IsStillLoading() && pUI && !pUI->GetMenuOpen(BSFixedString("Loading Menu")) &&
           !pUI->GetMenuOpen(BSFixedString("Main Menu"));
}

// Whether this player is on the way through a door or a journey, or has just come out of it. The server hears of the new place a little
// later, so for that long nobody can say that they were too far away for the words of whoever went ahead.
bool StepService::IsArriving() const noexcept
{
    return !IsReady() || m_late || (m_place && PlaceOf(PlayerCharacter::Get()) != m_place) || (m_arrivedAt && m_world.GetTick() < m_arrivedAt + kArrives);
}

void StepService::OnUpdate(const UpdateEvent&) noexcept
{
    // Another save has other quests.
    if (const uint64_t load = Gardner::g_boundary.Load(); std::exchange(m_load, load) != load)
    {
        Forget();
        // A yes is undone. Whoever has said no, or has not answered yet, is not asked again right away.
        for (auto it = m_asked.begin(); it != m_asked.end();)
            it = it->second.Got == Reply::kYes ? m_asked.erase(it) : std::next(it);
        m_taken.clear();
        m_rounds.clear();
        m_shared.clear();
        for (Offer& offer : m_offers)
            offer.Past = false;
        m_loaded = m_hasLoaded = true;
        m_membership = m_caughtUp = 0;
    }
    const auto* pPlayer = PlayerCharacter::Get();
    auto* pUI = UI::Get();
    const auto now = m_world.GetTick();
    // Neither the last words of a talk nor the code of a step goes on while a menu stops the game. That time counts for nobody who waits
    // for them, or both this player's own words and those of a companion would pay.
    const auto time = std::chrono::steady_clock::now();
    const auto still = time - std::exchange(m_time, time);
    const uint64_t last = std::exchange(m_tick, now);
    if (pUI && pUI->numPausesGame)
    {
        m_world.GetStoryService().StandStill(last && now > last ? now - last : 0);
        for (Taken& taken : m_taken)
        {
            taken.At += still;
            if (taken.Own)
                *taken.Own += still;
        }
    }
    // What was taken over is due as soon as the quest shows it, whether the party is still together or not. A save from before that
    // would never get it.
    if (!m_taken.empty() && IsReady())
        Settle(now);

    const auto& party = m_world.GetPartyService();
    if (!m_transport.IsOnline() || !party.IsInParty())
    {
        Join(0);
        // A server that has started anew counts its parties from the beginning.
        m_membership = m_caughtUp = 0;
        m_place = 0;
        m_late = false;
        return;
    }
    // In many scenes somebody walks up to the player as soon as the scene waits for the step, and asks for the talk that a companion has
    // had already. So a step that has let a scene speak first is taken in the same moment. What was taken just now still gets its time.
    const bool comes = now + kLook >= m_nextLook && std::any_of(m_heard.begin(), m_heard.end(), [](const auto& acStep)
    { return SceneWaits(Cast<TESQuest>(TESForm::GetById(acStep.first)), acStep.second); });
    if (now < m_nextLook && !comes)
        return;
    m_nextLook = now + kLook;
    m_heard.clear();

    if (!IsReady())
    {
        m_late = true;
        return;
    }
    const uint32_t place = PlaceOf(pPlayer);
    if (const uint32_t before = std::exchange(m_place, place); before && before != place)
        m_late = true;
    if (m_late)
        m_arrivedAt = now;

    Join(party.GetMembershipId());
    Settle(now);
    const bool fresh = std::exchange(m_membership, party.GetMembershipId()) != party.GetMembershipId();
    Tell(now, fresh);
    Welcome(now);
    m_late = false;
    // The server leaves out what somebody has told who is not there right now. It counts again once they are back.
    const auto& members = party.GetPartyMembers();
    const bool back = std::any_of(members.begin(), members.end(), [&](const uint32_t aMember) { return std::find(m_around.begin(), m_around.end(), aMember) == m_around.end(); });
    // Whoever was away while the others heard where a loaded save stands may still wait for words from before it.
    m_loaded |= back && m_hasLoaded && m_around.size() > 1;
    if (m_around != members)
        m_around = members;
    if (back)
        m_backAt = now;
    if (!m_off && (m_caughtUp != m_membership || back))
        m_caughtUp = m_transport.Send(RequestEarlierSteps{}) ? m_membership : 0;

    const auto* pTopics = MenuTopicManager::Get();
    // While the game leads the player, somebody may be about to say something that this player needs to hear.
    const bool busy = pUI->numPausesGame || (pTopics && pTopics->menuOpen) || pPlayer->IsDead() || pPlayer->actorState.IsBleedingOut() ||
                      !BSInputEnableManager::IsMovementControlsEnabled() ||
                      m_world.GetCharacterService().IsRecovering(m_transport.GetLocalPlayerId(), now);
    // Whoever comes back may have loaded another save. Their word about where its quests stand takes a moment, and it can undo what
    // still waits here.
    if (!busy && now >= m_backAt + 4 * kLook && Follow(now))
        m_nextLook = now + 4 * kLook;
}

void StepService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    Join(0);
    m_told.clear();
    m_asked.clear();
    m_invited.clear();
    m_invitation = {};
    m_behind.clear();
    m_membership = 0;
    m_nextLook = 0;
    m_place = 0;
    m_late = false;
    m_arrivedAt = m_backAt = 0;
}

bool StepService::CanRecall(uint32_t aPlayer, uint32_t aQuest, uint16_t aStage) const noexcept
{
    const auto* pEntry = Gardner::Missions::Find(aQuest);
    const auto* pStep = FindStep(aQuest, aStage);
    const auto& party = m_world.GetPartyService();
    if (!Gardner::Missions::Manual(aQuest, aStage) || !pEntry || !pEntry->Once || pEntry->Repeats ||
        !aStage || !pStep || pStep->Count != 1 ||
        pStep->Asks || pStep->Accepts || pStep->Begins || pStep->Cuts || pStep->Later ||
        Tables::Ways[pStep->First].Gains || !Keeps(aQuest, 0) || !m_transport.IsOnline() ||
        !party.IsMember(aPlayer) || party.GetMembershipId() != m_offered || aPlayer == m_transport.GetLocalPlayerId() ||
        m_off || m_anywhere || m_question || !m_taken.empty() || m_offers.size() >= kMostOffers ||
        m_refused.contains(aQuest) || m_catchingUp.contains(aQuest) ||
        std::any_of(m_asked.begin(), m_asked.end(), [&](const auto& acAsked)
        {
            if (acAsked.first >> 16 != aQuest)
                return false;
            const auto& prior = acAsked.second;
            const auto now = m_world.GetTick();
            return acAsked.first != KeyOf(*pStep) || prior.RetryStage != aStage || !prior.RetryToken || prior.Retried ||
                   prior.Passed || prior.Got != Reply::kNone || now < prior.At + kAskAgain ||
                   now >= prior.At + kAskAgain + kAskOnce || SpokeTo(prior.RetrySpeaker, now, kRefusal) ||
                   !m_world.ctx().at<MissionService>().CanMatch(aPlayer, prior.RetryToken);
        }))
        return false;
    return std::none_of(m_offers.begin(), m_offers.end(), [&](const Offer& acOffer) { return acOffer.Quest == aQuest; });
}

bool StepService::Recall(const NotifyQuestStep& acMessage, uint64_t aToken) noexcept
{
    const auto& step = acMessage.Step;
    if (!aToken || !acMessage.Again || !acMessage.Far || acMessage.Old || !step.Valid() || step.Accepted ||
        step.Loaded || step.Late || step.Round || step.Since.size() != 1 || !step.Speaker)
        return false;
    const uint32_t quest = m_world.GetModSystem().GetGameId(step.Quest);
    const uint16_t stage = step.Since.front();
    const uint32_t id = acMessage.PlayerId;
    const uint64_t now = m_world.GetTick();
    if (!CanRecall(id, quest, stage) || !m_world.ctx().at<MissionService>().StillMissing(id, aToken, quest, stage, now))
        return false;
    const auto& players = m_world.GetPartyService().GetPlayers();
    const auto who = players.find(id);
    const auto speaker = m_world.GetModSystem().GetGameId(step.Speaker);
    auto* pQuest = Cast<TESQuest>(TESForm::GetById(quest));
    const auto* pSpeaker = Cast<TESObjectREFR>(TESForm::GetById(speaker));
    const auto* pRule = Gardner::Missions::Manual(quest, stage);
    // CanRecall has verified the original question's player, exact step and cooldown.
    if (const auto it = m_asked.find(KeyOf(*FindStep(quest, stage))); it != m_asked.end() &&
        (it->second.RetrySpeaker != speaker || it->second.RetryToken != aToken))
        return false;
    if (!pRule || !speaker || !pSpeaker || !pSpeaker->baseForm || pSpeaker->baseForm->formID != pRule->Speaker ||
        who == players.end() || who->second.empty() || !pQuest || SpokeTo(speaker, now, kRefusal) ||
        !Accepted(pQuest) || pQuest->IsStageDone(stage) || step.Before != DoneStages(pQuest))
        return false;
    Offer offer{quest, stage, speaker, who->second, kPatienceToAgree, m_talks + 1, step.Goals, true, 0, 0,
                step.Before, step.Since, false, true, id};
    offer.Again = offer.Kept = true;
    offer.SyncToken = aToken;
    offer.RecallUntil = now + 30000;
    const Way* pWay = nullptr;
    if (TellerOf(offer) != id || !IsThere(offer) || LeadsElsewhere(offer, pQuest) ||
        Weigh(offer, pQuest, &pWay) != Verdict::Take || !pWay || pWay->Gains || SceneFirst(pQuest, stage))
        return false;
    ++m_talks;
    Wait(std::move(offer));
    spdlog::info("Mission recovered original offer, manual only, quest {:X} stage {} player {} tick {}", quest, stage, id, now);
    return true;
}

void StepService::OnQuestStep(const NotifyQuestStep& acMessage) noexcept
{
    const auto& step = acMessage.Step;
    const uint32_t quest = m_world.GetModSystem().GetGameId(step.Quest);
    if (!quest || !step.Valid() || !m_world.GetPartyService().IsMember(acMessage.PlayerId) || Of(Tables::Steps, quest).empty())
        return;

    Join(m_world.GetPartyService().GetMembershipId());
    const auto& players = m_world.GetPartyService().GetPlayers();
    const auto player = players.find(acMessage.PlayerId);
    const String name = player == players.end() ? String{} : player->second;
    // The server forgets the same way, so whoever has waited here all the time knows what somebody hears who asks only now. Only what
    // was said for a job before the friend took on the next one goes on waiting here, as this player was at the same one.
    // A yes to words that are not true any more ends with them. If they are said again, the question comes again. If this player has only
    // just read it and not answered yet, it goes on with the new words.
    std::optional<Offer> asks;
    const auto anew = [&](const Offer& acOffer)
    {
        const uint64_t decision = DecisionOf(acOffer);
        if (const Step* pStep = FindStep(acOffer.Quest, acOffer.Stage); pStep && m_agreed.contains(decision))
            m_asked.erase(KeyOf(*pStep));
        else if (!asks && decision && m_question == decision)
            asks = acOffer;
    };
    if (!acMessage.Old)
        std::erase_if(m_offers, [&](const Offer& acOffer)
        {
            const bool gone = acOffer.Quest == quest && IsFrom(acOffer, acMessage.PlayerId, name) && Gardner::Replaces(step, acOffer) &&
                              (acOffer.Before != step.Before || acOffer.Since != step.Since);
            if (gone)
                anew(acOffer);
            return gone;
        });
    // What was said while this player followed through the door counts as heard. Whoever said it has to be here for them, as ever.
    const bool away = acMessage.Far && (acMessage.Again || !IsArriving());
    const bool kept = away && !m_anywhere && Keeps(quest, step.Round);
    if (step.Loaded || m_off || (away && !m_anywhere && !kept))
    {
        if (away && !m_anywhere && !m_off && !step.Loaded && !acMessage.Again)
            spdlog::info("Player {:X} took quest {:X} further too far away from here", acMessage.PlayerId, quest);
        return;
    }

    // What somebody has said for a job that is over here says nothing about the next one. What they say now still counts for that if this
    // player has it already, because then one talk is enough for both. Whoever takes a job on now means the next one, but what the server
    // only repeats may be older. Rounds of two players can't be compared, as each counts from their own last load. As long as the quest has
    // not begun anew it may be over for good, and then an older save can still need these words.
    auto* pQuest = Cast<TESQuest>(TESForm::GetById(quest));
    const bool has = pQuest && Runs(quest) && Accepted(pQuest);
    const uint32_t own = m_rounds[quest];
    auto& shared = m_shared[quest];
    const auto job = shared.find(name);
    const bool known = job != shared.end();
    const bool over = known && job->second.Own != own;
    const bool accepts = step.Accepted || std::any_of(step.Since.begin(), step.Since.end(), [&](uint16_t aStage) { return Accepting(quest, aStage); });
    const bool past = known ? over && step.Round <= job->second.Round && (acMessage.Again || !accepts) : own && !has && !accepts;
    if (!past)
        shared[name] = {over || !known ? step.Round : std::min(step.Round, job->second.Round), own};

    spdlog::info("Player {:X} took quest {:X} further by {} stages, accepted {}, far {}", acMessage.PlayerId, quest, step.Since.size(), step.Accepted, away);
    const uint32_t talk = ++m_talks;
    const uint32_t speaker = step.Speaker ? m_world.GetModSystem().GetGameId(step.Speaker) : 0;
    // Some talks come to a few steps before the quest is accepted.
    if (step.Accepted || std::any_of(step.Since.begin(), step.Since.end(), [&](uint16_t aStage) { const Step* pStep = FindStep(quest, aStage); return pStep && !pStep->Accepts; }))
    {
        m_theirs.insert(quest);
        if (!m_anywhere && !acMessage.Far)
            Wait({quest, 0, speaker, name, kPatienceToAccept, talk});
    }
    // Without a name of whoever spoke nobody can say whether they are there, or alive.
    const bool late = past && (acMessage.Again || !has);
    if (((m_anywhere || kept) && !speaker) || (late && Runs(quest)))
        return;
    // Some jobs begin anew as soon as they are handed in. If the last one still waits here when a companion beside this player takes on the
    // next one, that one comes first. What the server tells once more later may have counted here already, so nothing waits for that.
    const bool next = !away && has && std::any_of(m_offers.begin(), m_offers.end(), [&](const Offer& acOffer)
    { return acOffer.Stage && acOffer.Quest == quest && !acOffer.Again && acOffer.Round < step.Round && IsFrom(acOffer, acMessage.PlayerId, name); });
    for (const uint16_t stage : step.Since)
    {
        const Step* pStep = FindStep(quest, stage);
        if (!pStep)
            continue;
        Offer offer{quest, stage, speaker, name, pStep->Asks ? kPatienceToAgree : kPatience, talk, step.Goals, m_anywhere || kept, 0, 0, step.Before, step.Since, false, away, acMessage.PlayerId, step.Round, next && pStep->Accepts && !pStep->Asks, late, acMessage.Again};
        offer.OnTheWay = acMessage.Far && !away;
        offer.Kept = kept;
        if (kept && !acMessage.Again && !acMessage.Old && !late && !step.Accepted && !step.Late &&
            !step.Round && step.Goals.empty() && step.Since.size() == 1 &&
            Gardner::Missions::Reviewed(quest, stage))
            offer.SyncToken = m_world.ctx().at<MissionService>().Token(acMessage.PlayerId);
        // Whoever asks what they have missed hears of some steps twice, also of one that they were near enough for. Whoever tells of one has loaded an older save if it is another one now.
        const auto waits = std::find_if(m_offers.begin(), m_offers.end(), [&](const Offer& acOffer)
        { return (acOffer.Anywhere || kept) && acOffer.Quest == quest && acOffer.Stage == stage && IsFrom(acOffer, acMessage.PlayerId, name); });
        if (waits == m_offers.end())
            Wait(std::move(offer));
        else if ((waits->Kept && !kept) || waits->Speaker != speaker || waits->Goals != step.Goals || waits->Before != step.Before || waits->Since != step.Since)
        {
            anew(*waits);
            *waits = std::move(offer);
        }
        else
        {
            waits->Round = step.Round;
            waits->Past = late;
            waits->Again &= acMessage.Again;
        }
    }
    if (!asks || !pQuest)
        return;
    const auto again = std::find_if(m_offers.begin(), m_offers.end(), [&](const Offer& acOffer) { return acOffer.Talk == talk && acOffer.Stage == asks->Stage; });
    if (again == m_offers.end())
        return;
    again->Met |= asks->Met;
    const Step* pStep = NeedsYes(*again, pQuest);
    if (!pStep || pStep->Stage != again->Stage || LeadsElsewhere(*again, pQuest) != LeadsElsewhere(*asks, pQuest) || m_world.GetTick() >= m_questionAt + kAskOnce)
    {
        m_asked.erase(KeyOf(*FindStep(quest, asks->Stage)));
        return;
    }
    m_question = DecisionOf(*again);
}
