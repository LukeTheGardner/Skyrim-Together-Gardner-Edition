#include <Services/HelpService.h>

#include <Services/CharacterService.h>
#include <Services/OverlayService.h>
#include <Services/PapyrusService.h>
#include <Services/StepService.h>
#include <Services/MissionService.h>
#include <Services/StoryService.h>

#include <Events/UpdateEvent.h>

#include <Gardner/GeneratedPeople.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESQuest.h>
#include <Interface/UI.h>
#include <Games/Misc/MenuTopicManager.h>
#include <AI/AIProcess.h>
#include <Forms/TESPackage.h>
#include <Games/ActorExtension.h>
#include <PlayerCharacter.h>
#include <Components.h>
#include <World.h>

using namespace Gardner::Stuck;
using namespace std::chrono_literals;

namespace
{
constexpr size_t kLines = 3; // Nobody reads more than that in the middle of a game.
constexpr float kBeside = 512.f;
constexpr auto kQuiet = 10s;        // This long nothing else may go on before a quest ends here.
constexpr auto kSceneEnds = 120s;   // Its own scene may play to the end. One that never ends must not keep the quest open for good.

const char* NameOf(const Actor* apActor) noexcept
{
    const char* pName = apActor && apActor->baseForm ? apActor->baseForm->GetName() : nullptr;
    return pName && *pName ? pName : "Somebody";
}

uint32_t PackageOf(const Actor* apActor) noexcept
{
    const auto* pPackage = apActor->currentProcess ? apActor->currentProcess->package : nullptr;
    return pPackage ? pPackage->formID : 0;
}

const char* TitleOf(const uint32_t aQuest) noexcept
{
    const auto* pQuest = Cast<TESQuest>(TESForm::GetById(aQuest));
    const char* pName = pQuest ? pQuest->fullName.value.AsAscii() : nullptr;
    return pName && *pName ? pName : nullptr;
}

// What the phase of a scene that plays right now waits for, if the player can do it
Wish WishOf(const BGSScene* apScene, const Actor* apActor) noexcept
{
    using Code = TESConditionItem::OpCode;
    const auto* pPlayer = PlayerCharacter::Get();
    const uint32_t now = apScene->GetNextPhaseIndex();
    const auto* pPhase = now < apScene->phases.length ? apScene->phases[now] : nullptr;
    auto wish = Wish::Nothing;
    for (const auto* pItem = pPhase ? pPhase->completionConditions.pHead : nullptr; pItem; pItem = pItem->pNext)
    {
        if (pItem->UsesGlobal())
            continue;
        const auto code = pItem->GetOpCode();
        // The game counts an open door as 1 and a shut one as 3.
        if (pItem->function == TESConditionItem::kGetOpenState && code == Code::kEqualTo && (pItem->comparisonValue == 1.f || pItem->comparisonValue == 3.f))
            return pItem->comparisonValue == 1.f ? Wish::OpenDoor : Wish::ShutDoor;
        if (pItem->function == TESConditionItem::kGetDistance && pItem->params[0] == pPlayer && (code == Code::kLessThan || code == Code::kLessThanOrEqualTo) &&
            glm::distance(glm::vec3(apActor->position), glm::vec3(pPlayer->position)) >= pItem->comparisonValue)
            wish = Wish::Closer;
    }
    return wish;
}

// The name of the house where somebody is. The open land is too large to help anybody.
std::string HouseOf(const Actor* apActor) noexcept
{
    const auto* pCell = Cast<TESObjectCELL>(TESForm::GetById(apActor->GetPlace()));
    const char* pName = pCell ? pCell->GetName() : nullptr;
    return pName && *pName ? fmt::format("in {}", pName) : std::string("somewhere else");
}
}

HelpService::HelpService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&HelpService::OnUpdate>(this);
}

Sight HelpService::Look(Actor* apActor, const uint32_t aQuest, const Set<uint32_t>& acDoubles) const noexcept
{
    Sight sight{};
    sight.Quest = aQuest;
    sight.Double = acDoubles.contains(apActor->formID);
    sight.Off = apActor->IsDisabled() || apActor->IsDeleted();
    // Asking about somebody whose record is not complete yet would reach into nothing.
    sight.Loading = !sight.Off && (apActor->IsStillLoading() || !apActor->race);
    if (sight.Off || sight.Loading)
        return sight;
    const auto& stories = m_world.GetStoryService();
    const auto* pExtension = apActor->GetExtension();
    sight.Dead = apActor->IsDead();
    sight.Here = apActor->GetNiNode() && apActor->GetPlace() == PlayerCharacter::Get()->GetPlace();
    sight.Held = pExtension->IsHeldBack();
    sight.Copy = pExtension->IsRemote() && !sight.Held;
    const auto bindings = m_world.view<FormIdComponent>();
    const auto binding = std::find_if(bindings.begin(), bindings.end(), [&](auto entity) { return bindings.get<FormIdComponent>(entity).Id == apActor->formID; });
    sight.Angry = !sight.Dead && binding != bindings.end() && bindings.get<FormIdComponent>(*binding).Friend && stories.IsFoe(apActor);
    const auto* pScene = apActor->GetCurrentScene();
    const bool plays = pScene && pScene->isPlaying;
    const bool acts = apActor->IsInCombat() || apActor->actorState.IsBleedingOut() || MenuTopicManager::IsPlayerDialogueSpeaker(apActor);
    sight.Busy = plays || acts;
    if (plays && !acts)
        sight.Waits = WishOf(pScene, apActor);
    const Word word = stories.TalkOf(apActor, aQuest);
    sight.Talk = word.Quest;
    sight.Refusal = word.Refusal;
    sight.Plan = stories.PlanOf(apActor);
    return sight;
}

Vector<HelpService::Found> HelpService::Find() const noexcept
{
    Vector<Found> found;
    const auto* pPlayer = PlayerCharacter::Get();
    const auto& papyrus = m_world.ctx().at<PapyrusService>();
    const void* pDisplayed = papyrus.Get("Quest", "IsObjectiveDisplayed");
    const void* pDone = papyrus.Get("Quest", "IsObjectiveCompleted");
    const void* pFailed = papyrus.Get("Quest", "IsObjectiveFailed");
    if (!pPlayer || !pPlayer->parentCell || pPlayer->IsStillLoading() || !pDisplayed || !pDone || !pFailed)
        return found;
    const PapyrusFunction<bool, TESQuest, int32_t> displayed(pDisplayed), done(pDone), failed(pFailed);

    Set<uint32_t> doubles;
    for (auto entity : m_world.view<RemoteComponent, FormIdComponent>())
        if (const uint32_t own = m_world.GetCharacterService().StandsFor(entity))
            doubles.insert(own);

    const auto& stories = m_world.GetStoryService();
    TESQuest* pQuest = nullptr;
    uint32_t last{};
    bool over{};
    for (const Lead& lead : Tables::Leads)
    {
        if (lead.Quest != last)
        {
            last = lead.Quest;
            pQuest = Cast<TESQuest>(TESForm::GetById(last));
            if (pQuest && !stories.Answer({last, 0, 0, Gardner::Story::Fact::Running, Gardner::Story::Relation::Equal, false}))
                pQuest = nullptr;
            over = pQuest && std::any_of(std::begin(Tables::Over), std::end(Tables::Over), [&](const Ended& acEnded) { return acEnded.Quest == last && IsOver(acEnded); });
        }
        if (!pQuest || !displayed(pQuest, lead.Goal) || done(pQuest, lead.Goal) || failed(pQuest, lead.Goal))
            continue;
        auto* pActor = Cast<Actor>(pQuest->GetAliasedRef(lead.Role));
        if (!pActor || pActor == pPlayer || pActor->GetExtension()->IsPlayer() ||
            !Gardner::Story::Holds(std::span(Tables::Checks).subspan(lead.First, lead.Count), [&](const auto& acCheck) { return stories.Answer(acCheck, pActor->formID); }))
            continue;
        Found one{pActor->formID, lead.Goal, pQuest->IsActive()};
        one.Sight = Look(pActor, last, doubles);
        one.Sight.Over = over;
        one.Distance = one.Sight.Here ? glm::distance(glm::vec3(pActor->position), glm::vec3(pPlayer->position)) : FLT_MAX;
        // The marker may be off for a reason that nobody can read here. A body can be just what the quest looks for, so it takes one to stand
        // beside it and ask. An enemy across the hall has nothing to say either.
        one.Sight.Body = lead.Body;
        if ((lead.Loose && !one.Sight.Here) || (one.Sight.Dead && lead.Body && !one.Sight.Double && one.Distance >= kBeside))
            continue;
        if (one.Sight.Here && !one.Sight.Dead && !one.Sight.Held && !one.Sight.Angry)
        {
            one.Sight.Enemy = stories.IsFoe(pActor);
            if (pActor->IsMount() || (one.Sight.Enemy && one.Distance >= kBeside))
                continue;
        }
        one.Cause = Judge(one.Sight);
        one.Free = MayNudge(one.Cause, one.Sight.Refusal);
        const auto known = std::find_if(found.begin(), found.end(), [&](const Found& acFound) { return acFound.Person == pActor->formID; });
        if (known == found.end())
        {
            found.push_back(one);
            continue;
        }
        const bool free = known->Free || one.Free;
        const bool followed = known->Followed || one.Followed;
        if (SaysMore(one.Cause, one.Followed, known->Cause, known->Followed))
            *known = one;
        known->Free = free;
        known->Followed = followed;
    }
    std::stable_sort(found.begin(), found.end(), [](const Found& acLeft, const Found& acRight) { return std::tie(acLeft.Cause, acLeft.Distance) < std::tie(acRight.Cause, acRight.Distance); });
    return found;
}

// Somebody with a part in several quests may have to be somewhere for one of them. That keeps nobody from talking, but it can say where to go on.
std::string HelpService::PartIn(const Sight& acSight) const noexcept
{
    const auto& steps = m_world.ctx().at<StepService>();
    const char* pOther = acSight.Plan && acSight.Plan != acSight.Quest ? steps.NameInJournal(acSight.Plan) : nullptr;
    const char* pGoal = pOther ? steps.GoalInJournal(acSight.Plan) : nullptr;
    return !pOther ? std::string() : pGoal ? fmt::format(" They also have a part in \"{}\". Your goal there: {}.", pOther, pGoal) : fmt::format(" They also have a part in \"{}\".", pOther);
}

std::string HelpService::Explain(const Found& acFound) const noexcept
{
    const auto* pActor = Cast<Actor>(TESForm::GetById(acFound.Person));
    if (!pActor)
        return {};
    const auto& steps = m_world.ctx().at<StepService>();
    const char* pName = NameOf(pActor);
    const char* pQuest = steps.NameInJournal(acFound.Sight.Quest);
    const std::string own = pQuest ? fmt::format("\"{}\"", pQuest) : "your quest";
    switch (acFound.Cause)
    {
    case Cause::Held: return fmt::format("{} waits here until your own quest gets to them.", pName);
    case Cause::Double: return WordsAbout(pActor);
    case Cause::Talk:
    {
        // Many quests have no name for the player, for example the one that runs a feast.
        const char* pOther = steps.NameInJournal(acFound.Sight.Talk);
        if (!pOther)
            return acFound.Sight.Refusal ? fmt::format("{} does not want to talk about anything else right now.", pName) : fmt::format("{} has something else to say first. Talk to them.", pName);
        const char* pGoal = steps.GoalInJournal(acFound.Sight.Talk);
        const std::string goal = pGoal ? fmt::format(" Your goal there: {}.", pGoal) : std::string();
        return acFound.Sight.Refusal ? fmt::format("{} does not want to talk about anything else because of \"{}\".{}", pName, pOther, goal)
                                     : fmt::format("{} wants to talk about \"{}\" first. Talk to them.{}", pName, pOther, goal);
    }
    case Cause::Copy: return fmt::format("{} follows your friend's story at the moment. Talk to them, and yours takes over.", pName);
    case Cause::Angry:
        return acFound.Sight.Angry ? fmt::format("{} is angry with you. A crime or a stray blow can be the reason.", pName)
                                   : fmt::format("{} is your enemy right now. If that was not always so, a crime or a stray blow can be the reason.", pName);
    case Cause::Dead:
        if (acFound.Sight.Body)
            return fmt::format("{} is dead in your game. Your goal may be about just that.", pName);
        return fmt::format("{} has died in your game, and {} still leads to them.", pName, own);
    case Cause::Idle: return fmt::format("Nothing seems to hold {} back.{}", pName, PartIn(acFound.Sight));
    case Cause::Busy: return fmt::format("{} is in the middle of something. Wait until that is over.", pName);
    case Cause::Waits:
        return fmt::format("{} is waiting for you. {}.", pName, acFound.Sight.Waits == Wish::ShutDoor ? "Go to them and close the door behind you" :
                                                                acFound.Sight.Waits == Wish::OpenDoor ? "Open the door for them" : "Go closer to them");
    case Cause::Off: return fmt::format("{} is not in your world right now. Your own story has sent them away or brings them later. If your goal names a place, go there.", pName);
    case Cause::Away: return fmt::format("{} is {}.{}", pName, HouseOf(pActor), PartIn(acFound.Sight));
    case Cause::Over:
    {
        const auto* pEnded = std::find_if(std::begin(Tables::Over), std::end(Tables::Over), [&](const Ended& acEnded) { return acEnded.Quest == acFound.Sight.Quest; });
        const char* pPassed = pEnded != std::end(Tables::Over) ? TitleOf(pEnded->Passed) : nullptr;
        const auto tried = m_endings.find(acFound.Sight.Quest);
        const bool waits = pPassed && m_world.GetStoryService().Answer({pEnded->Passed, 0, 0, Gardner::Story::Fact::Running, Gardner::Story::Relation::Equal, false});
        const std::string end = tried != m_endings.end() && tried->second.Tried ? "" : waits ? fmt::format(" It ends by itself once \"{}\" is over.", pPassed) : " It ends by itself soon.";
        return fmt::format("{} can't go on any more, because {} came first in your game.{} Go on with your other quests.", pQuest ? own : "This quest",
                           pPassed ? fmt::format("\"{}\"", pPassed) : "a later quest", end);
    }
    default: return {};
    }
}

// What nobody could tell after the evening on which Delphine sat in her cellar
void HelpService::Note(const Found& acFound) const noexcept
{
    const auto* pActor = Cast<Actor>(TESForm::GetById(acFound.Person));
    if (!pActor)
        return;
    const auto& sight = acFound.Sight;
    spdlog::info("Goal {} of quest {:X} leads to actor {:X}: cause {}, here {} at {} {} {} in {:X}, package {:X}, first talk {:X}, plan {:X}, copy {}, held {}, double {}, busy {}, off {}, dead {}",
                 acFound.Goal, sight.Quest, acFound.Person, static_cast<uint8_t>(acFound.Cause), sight.Here, pActor->position.x, pActor->position.y, pActor->position.z, pActor->GetPlace(),
                 sight.Here ? PackageOf(pActor) : 0u, sight.Talk, sight.Plan, sight.Copy, sight.Held, sight.Double, sight.Busy, sight.Off, sight.Dead);
}

// About a partner's one who stands here instead of this player's own one
std::string HelpService::WordsAbout(const Actor* apOwn) const noexcept
{
    return fmt::format("The {} here belongs to your friend's story. {}", NameOf(apOwn),
                       apOwn->IsDead() ? "Yours has died in your game." : apOwn->IsDisabled() || apOwn->IsDeleted() ? "Yours is not in your world right now." : fmt::format("Yours is {}.", HouseOf(apOwn)));
}

// The player has tried to talk to such a one, and nothing happens.
void HelpService::Meet(const Actor* apShown) const noexcept
{
    const auto shown = m_world.view<RemoteComponent, FormIdComponent>();
    const auto it = std::find_if(shown.begin(), shown.end(), [&](auto entity) { return shown.get<FormIdComponent>(entity).Id == apShown->formID; });
    const auto* pOwn = it != shown.end() ? Cast<Actor>(TESForm::GetById(m_world.GetCharacterService().StandsFor(*it))) : nullptr;
    if (!pOwn)
        return;
    spdlog::info("Player asks actor {:X}, who stands for {:X}. That one is in {:X}, off {}, dead {}", apShown->formID, pOwn->formID, pOwn->GetPlace(), pOwn->IsDisabled(), pOwn->IsDead());
    Utils::ShowHudMessage(WordsAbout(pOwn).c_str());
}

void HelpService::Answer() noexcept
{
    auto& overlay = m_world.GetOverlayService();
    const auto& stories = m_world.GetStoryService();
    const auto* pTopics = MenuTopicManager::Get();
    auto* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || pPlayer->IsStillLoading())
        return;
    Forget();
    if (pPlayer->IsInCombat() || (pTopics && pTopics->menuOpen))
        return overlay.SendSystemMessage("Finish your fight or your talk first, then type /stuck again.");
    size_t lines{};
    // A quest that has not begun has no goal that could lead to anybody.
    for (const Barred& bar : Tables::Bars)
    {
        using enum Gardner::Story::Fact;
        const auto asks = [&](const Gardner::Story::Fact aFact, const uint32_t aQuest, const uint16_t aStage = 0) { return stories.Answer({aQuest, aStage, 0, aFact, Gardner::Story::Relation::Equal, false}); };
        const auto* pActor = Cast<Actor>(TESForm::GetById(bar.Person));
        const auto* pQuest = Cast<TESQuest>(TESForm::GetById(bar.Quest));
        if (lines == kLines || !pActor || !pQuest || !asks(Done, bar.Before, bar.Stage) || asks(Stage, bar.Quest) || asks(Running, bar.Quest) || asks(Completed, bar.Quest) || !pActor->IsDead())
            continue;
        const char* pName = pQuest->fullName.value.AsAscii();
        overlay.SendSystemMessage(fmt::format("\"{}\" has not begun in your game. It needs {}, who is dead.", pName ? pName : "", NameOf(pActor)));
        ++lines;
    }
    auto found = Find();
    // Whoever the player stands beside comes first, and the living before the dead.
    const auto order = [](const Found& acFound) { return std::make_tuple(acFound.Distance >= kBeside, acFound.Sight.Dead, acFound.Distance); };
    const auto nearest = std::min_element(found.begin(), found.end(), [&](const Found& acLeft, const Found& acRight) { return order(acLeft) < order(acRight); });
    const uint32_t beside = nearest != found.end() && nearest->Distance < kBeside ? nearest->Person : 0;
    if (beside)
        std::rotate(found.begin(), nearest, nearest + 1);
    for (const Found& one : found)
    {
        Note(one);
        std::string text = lines < kLines && (one.Person == beside || Matters(one.Cause, one.Followed)) ? Explain(one) : std::string();
        if (text.empty())
            continue;
        auto* pActor = Cast<Actor>(TESForm::GetById(one.Person));
        if (one.Person == beside && one.Free)
        {
            const auto now = Clock::now();
            const auto it = m_nudged.find(one.Person);
            const uint32_t package = PackageOf(pActor);
            if ((it == m_nudged.end() || now >= it->second + 60s) && stories.LookAgain(pActor))
            {
                m_nudged[one.Person] = now;
                m_nudge = {one.Person, one.Sight.Quest, package, pActor->position, now + 10s};
                spdlog::info("Actor {:X} looks at their plans once more because the player asks, package {:X}", one.Person, m_nudge.Package);
                text += " They look at their plans once more now. Wait ten seconds.";
            }
            else
                text += " If they still do nothing, leave this place and come back later.";
        }
        overlay.SendSystemMessage(text);
        ++lines;
    }
    if (!lines && !m_world.ctx().at<MissionService>().Hint())
        overlay.SendSystemMessage("Nobody your journal leads to is near you. Stand beside the person and type /stuck again.");
}

bool HelpService::IsOver(const Ended& acEnded) const noexcept
{
    return Gardner::Story::Holds(std::span(Tables::Checks).subspan(acEnded.First, acEnded.Count), [&](const auto& acCheck) { return m_world.GetStoryService().Answer(acCheck); });
}

// Two friends who go through the story together can come to a later quest first. If only that one could have ended the quest before it, the
// goal stays in the journal for good, and whoever has a part in it is kept from the rest of the story. So it gets the last step that it
// should have had, in this player's own game only.
void HelpService::EndWhatIsOver(const Clock::time_point aNow) noexcept
{
    const auto runs = [&](const uint32_t aQuest) { return m_world.GetStoryService().Answer({aQuest, 0, 0, Gardner::Story::Fact::Running, Gardner::Story::Relation::Equal, false}) != 0; };
    const auto* pPlayer = PlayerCharacter::Get();
    const auto* pTopics = MenuTopicManager::Get();
    const auto* pUI = UI::Get();
    const bool busy = !pUI || pUI->numPausesGame || (pTopics && pTopics->menuOpen) || pPlayer->IsInCombat() || pPlayer->IsDead();
    for (const Ended& ended : Tables::Over)
    {
        auto* pQuest = Cast<TESQuest>(TESForm::GetById(ended.Quest));
        if (!pQuest || !runs(ended.Quest) || !IsOver(ended) || (ended.Passed && runs(ended.Passed)))
        {
            if (m_endings.contains(ended.Quest))
                m_endings[ended.Quest].Since = {};
            continue;
        }
        Ending& ending = m_endings[ended.Quest];
        if (ending.Tried)
            continue;
        if (ending.Since == Clock::time_point{})
            ending.Since = ending.Quiet = aNow;
        bool scene = false;
        for (uint32_t i = 0; pQuest->scenes.data && i < pQuest->scenes.length; ++i)
            scene |= pQuest->scenes.data[i] && pQuest->scenes.data[i]->isPlaying;
        if (busy || (scene && aNow < ending.Since + kSceneEnds))
            ending.Quiet = aNow;
        if (aNow < ending.Quiet + kQuiet)
            continue;
        ending.Tried = true;
        const bool came = pQuest->ScriptSetStage(ended.Stage) || !runs(ended.Quest);
        spdlog::info("Quest {:X} can't end any more in this save and gets its last step {}: {}, scene {}", ended.Quest, ended.Stage, came, scene);
        const char* pName = TitleOf(ended.Quest);
        const char* pPassed = TitleOf(ended.Passed);
        if (came && pName && pPassed)
            Utils::ShowHudMessage(fmt::format("\"{}\" ends here, because \"{}\" came first in your game.", pName, pPassed).c_str());
    }
}

void HelpService::WaitAnew() noexcept
{
    for (const Ended& ended : Tables::Over)
        if (m_endings.contains(ended.Quest))
            m_endings[ended.Quest].Since = {};
}

void HelpService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto now = Clock::now();
    if (now < m_nextLook)
        return;
    m_nextLook = now + 500ms;
    const auto* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || pPlayer->IsStillLoading())
    {
        WaitAnew();
        return;
    }
    Forget();
    const uint32_t place = pPlayer->GetPlace();
    if (place != m_place)
    {
        m_place = place;
        m_noteAt = now + 8s;
        WaitAnew();
    }
    EndWhatIsOver(now);
    if (m_noteAt != Clock::time_point{} && now >= m_noteAt)
    {
        m_noteAt = {};
        for (const Found& found : Find())
            if (found.Sight.Here || found.Sight.Double)
                Note(found);
    }
    if (!m_nudge.Person || now < m_nudge.Until)
        return;
    const auto nudge = std::exchange(m_nudge, {});
    auto* pActor = Cast<Actor>(TESForm::GetById(nudge.Person));
    if (!pActor || pActor->IsDead() || !pActor->GetNiNode() || pActor->GetPlace() != place || MenuTopicManager::IsPlayerDialogueSpeaker(pActor))
        return; // The player may talk to them already.
    const auto* pScene = pActor->GetCurrentScene();
    const bool goesOn = PackageOf(pActor) != nudge.Package || glm::distance(glm::vec3(pActor->position), glm::vec3(nudge.At)) > 64.f || (pScene && pScene->isPlaying);
    spdlog::info("Actor {:X} goes on after that: {}, package {:X}", pActor->formID, goesOn, PackageOf(pActor));
    m_world.GetOverlayService().SendSystemMessage(goesOn ? fmt::format("{} goes on.", NameOf(pActor))
                                                         : fmt::format("{} has no other plans right now. If they don't talk either, leave this place and come back later.", NameOf(pActor)));
}

void HelpService::Forget() noexcept
{
    const auto session = Gardner::g_boundary.Capture();
    if (std::exchange(m_session, session) == session)
        return;
    m_place = 0;
    m_noteAt = {};
    m_nudge = {};
    m_nudged.clear();
    m_endings.clear();
}
