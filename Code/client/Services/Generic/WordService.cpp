#include <Services/WordService.h>

#include <Services/OverlayService.h>
#include <Services/PartyService.h>
#include <Services/StepService.h>
#include <Services/StoryService.h>
#include <Services/TransportService.h>

#include <Events/PlayerDialogueEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyOwnWords.h>
#include <Messages/RequestOwnWords.h>

#include <Gardner/GeneratedWords.h>
#include <Forms/TESQuest.h>
#include <Games/Misc/MenuTopicManager.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <World.h>

using namespace Gardner::OwnTalk;

namespace
{
constexpr uint64_t kLook = 500;
constexpr uint32_t kPatience = 12; // This many looks a friend has time to say it without being told.

const char* NameOf(const Actor* apActor) noexcept
{
    const char* pName = apActor && apActor->baseForm ? apActor->baseForm->GetName() : nullptr;
    return pName && *pName ? pName : nullptr;
}
}

WordService::WordService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&WordService::OnUpdate>(this);
    m_dialogueConnection = aDispatcher.sink<PlayerDialogueEvent>().connect<&WordService::OnPlayerDialogue>(this);
    m_wordsConnection = aDispatcher.sink<NotifyOwnWords>().connect<&WordService::OnOwnWords>(this);
}

void WordService::Forget() noexcept
{
    m_known = false;
    m_done.clear();
    m_stages.clear();
    m_heard.clear();
    m_said = {};
    m_saidTo = 0;
    m_saidAt = 0;
}

void WordService::OnPlayerDialogue(const PlayerDialogueEvent& acEvent) noexcept
{
    m_said = acEvent.Text;
    m_saidAt = m_world.GetTick();
    m_saidTo = m_world.GetStoryService().SpokeWith(m_saidAt, kLook);
}

void WordService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto session = Gardner::g_boundary.Capture();
    if (std::exchange(m_session, session) != session)
        Forget();
    if (!m_transport.IsOnline() || !m_world.GetPartyService().IsInParty())
    {
        Forget();
        m_told.clear();
        return;
    }
    const auto& party = m_world.GetPartyService();
    const auto membership = party.GetMembershipId();
    if (std::exchange(m_wordMembership, membership) != membership)
        m_told.clear();
    // The delay can span a menu or a change of party. Cancel before the next look.
    std::erase_if(m_heard, [&](const Heard& acHeard)
    {
        // Whoever comes back after a break has another number.
        const auto& players = party.GetPlayers();
        const auto it = players.find(acHeard.Sender);
        return acHeard.Membership != membership || (it != players.end() && it->second != acHeard.Player);
    });
    const uint64_t now = m_world.GetTick();
    if (now < m_nextLook)
        return;
    m_nextLook = now + kLook;
    const auto* pPlayer = PlayerCharacter::Get();
    const auto* pUI = UI::Get();
    if (!pPlayer || !pPlayer->parentCell || pPlayer->IsStillLoading() || !pUI)
        return;
    Tell(now);
    const auto* pTopics = MenuTopicManager::Get();
    if (!pUI->numPausesGame && !(pTopics && pTopics->menuOpen) && !pPlayer->IsDead())
        Listen();
}

void WordService::Tell(const uint64_t aNow) noexcept
{
    const auto& stories = m_world.GetStoryService();
    const auto spoken = stories.Spoken(aNow, kRecent);
    uint32_t last{};
    TESQuest* pQuest = nullptr;
    uint16_t before{};
    for (uint32_t i = 0; i < std::size(Tables::Talks); ++i)
    {
        const Talk& talk = Tables::Talks[i];
        if (talk.Quest != last)
        {
            last = talk.Quest;
            pQuest = Cast<TESQuest>(TESForm::GetById(last));
            if (pQuest)
                before = std::exchange(m_stages[last], pQuest->currentStage);
        }
        // A quest that begins anew has none of its steps any more.
        if (!pQuest || !pQuest->IsStageDone(talk.Stage))
        {
            m_done.erase(i);
            continue;
        }
        if (!m_done.insert(i).second || !m_known)
            continue;
        const auto checks = std::span{Tables::Checks}.subspan(talk.First, talk.Count);
        const auto who = std::find_if(spoken.begin(), spoken.end(), [&](const uint32_t aWho)
        { return aWho && aWho < StoryService::kSomebody && Gardner::Story::Holds(checks, [&](const auto& acCheck) { return stories.Answer(acCheck, aWho); }); });
        RequestOwnWords request;
        if (who == spoken.end() || !m_world.GetModSystem().GetServerModId(last, request.Talk.Quest) || !m_world.GetModSystem().GetServerModId(*who, request.Talk.Speaker))
            continue;
        request.Talk.Stage = talk.Stage;
        request.Talk.Before = before;
        if (*who == m_saidTo && *who == spoken.front() && LedThere(talk, aNow - m_saidAt) && IsSpeech({m_said.c_str(), m_said.size()}))
            request.Talk.Said = m_said;
        m_transport.Send(request);
        spdlog::info("Quest {:X} went on here to stage {} in a talk with {:X} that counts for nobody else", last, talk.Stage, *who);
    }
    m_known = true;
}

void WordService::OnOwnWords(const NotifyOwnWords& acMessage) noexcept
{
    const auto& party = m_world.GetPartyService();
    const auto& words = acMessage.Talk;
    Heard heard{m_world.GetModSystem().GetGameId(words.Quest), words.Stage, words.Before, m_world.GetModSystem().GetGameId(words.Speaker)};
    const auto player = party.GetPlayers().find(acMessage.PlayerId);
    if (!words.Valid() || !heard.Quest || !heard.Speaker || !party.IsMember(acMessage.PlayerId) || player == party.GetPlayers().end())
        return;
    heard.Player = player->second;
    heard.Sender = acMessage.PlayerId;
    heard.Membership = party.GetMembershipId();
    heard.Said = words.Said;
    heard.Looks = kPatience;
    m_heard.push_back(std::move(heard));
}

void WordService::Listen() noexcept
{
    const auto& stories = m_world.GetStoryService();
    Vector<Heard> due;
    std::erase_if(m_heard, [&](Heard& aHeard)
    {
        if (--aHeard.Looks)
            return false;
        due.push_back(std::move(aHeard));
        return true;
    });
    const Heard* pLast = nullptr;
    for (const Heard& heard : due)
    {
        // Whoever has left the party for good is nobody to follow any more.
        const auto& party = m_world.GetPartyService();
        if (std::none_of(party.GetPlayers().begin(), party.GetPlayers().end(), [&](const auto& acPlayer) { return acPlayer.second == heard.Player && party.IsMember(acPlayer.first); }))
            continue;
        // One talk can move two quests on. One word about it is enough.
        if (pLast && pLast->Player == heard.Player && pLast->Speaker == heard.Speaker)
            continue;
        auto* pQuest = Cast<TESQuest>(TESForm::GetById(heard.Quest));
        const auto* pActor = Cast<Actor>(TESForm::GetById(heard.Speaker));
        const char* pName = NameOf(pActor);
        const char* pTitle = pQuest ? pQuest->fullName.value.AsAscii() : nullptr;
        // Whoever has every talk themselves needs nobody to tell them.
        if (!pName || !pTitle || !*pTitle || pActor->IsDead() || pActor->IsDisabled() || m_world.ctx().at<StepService>().IsOff())
            continue;
        // Some jobs send every player to somebody else.
        const auto* pTalk = std::find_if(std::begin(Tables::Talks), std::end(Tables::Talks), [&](const Talk& acTalk) { return acTalk.Quest == heard.Quest && acTalk.Stage == heard.Stage; });
        if (pTalk == std::end(Tables::Talks))
            continue;
        const auto checks = std::span{Tables::Checks}.subspan(pTalk->First, pTalk->Count);
        const auto role = [](const auto& acCheck) { return acCheck.Asks == Gardner::Story::Fact::Speaker; };
        if (std::any_of(checks.begin(), checks.end(), role) &&
            std::none_of(checks.begin(), checks.end(), [&](const auto& acCheck) { return role(acCheck) && stories.Answer(acCheck, heard.Speaker); }))
            continue;
        const bool runs = stories.Answer({heard.Quest, 0, 0, Gardner::Story::Fact::Running, Gardner::Story::Relation::Equal, false}) != 0;
        if (!CanFollow(runs, pQuest->IsStageDone(heard.Stage), pQuest->currentStage, heard.Before) || !m_told.insert(uint64_t{heard.Quest} << 16 | heard.Stage).second)
            continue;
        pLast = &heard;
        m_world.ctx().at<StepService>().Invited(heard.Quest, heard.Speaker, heard.Player);
        const std::string text = heard.Said.empty() ? fmt::format("{0} went on in \"{1}\" by talking to {2}. That counts only for {0}, so talk to {2} yourself.", heard.Player.c_str(), pTitle, pName)
                                                    : fmt::format("{} went on in \"{}\" with \"{}\" {} needs to hear that from you too.", heard.Player.c_str(), pTitle, heard.Said.c_str(), pName);
        spdlog::info("Player is told of stage {} of quest {:X} and of actor {:X}", heard.Stage, heard.Quest, heard.Speaker);
        Utils::ShowHudMessage(text.c_str());
        m_world.GetOverlayService().SendSystemMessage(text);
    }
}
