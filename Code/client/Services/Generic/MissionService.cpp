#include <TiltedOnlinePCH.h>
#include <Services/MissionService.h>
#include <Services/StepService.h>
#include <Services/PartyService.h>
#include <Services/OverlayService.h>
#include <Services/TransportService.h>
#include <Services/PapyrusService.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyMissionSync.h>
#include <Messages/RequestMissionSync.h>
#include <Messages/RequestMissionRecall.h>
#include <Messages/NotifyMissionRecall.h>
#include <Messages/NotifyQuestStep.h>
#include <Forms/TESQuest.h>
#include <Forms/TESObjectCELL.h>
#include <Games/Misc/MenuTopicManager.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>
#include <chrono>

using namespace Gardner::Missions;

namespace
{
constexpr uint64_t kSample = 500;
constexpr size_t kPages = 4;
constexpr uint64_t kSecondClick = 30000, kSameHint = 1800000;
constexpr uint64_t kTogether = 45000;    // Two who come together are seldom there in the same second.
constexpr uint64_t kSeldomSent = 35000;  // A quest that is open for nobody is told every half minute.

// The profile is per Windows user. Changing this setting never writes a save or the game folder.
std::wstring PreferenceFile() noexcept
{
    wchar_t folder[MAX_PATH]{};
    const DWORD count = GetEnvironmentVariableW(L"LOCALAPPDATA", folder, MAX_PATH);
    if (!count || count >= MAX_PATH)
        return {};
    return std::wstring(folder) + L"\\GardnerMissionSync.ini";
}

bool WriteMode(uint32_t aMode) noexcept
{
    const auto file = PreferenceFile();
    const auto text = std::to_wstring(aMode);
    return !file.empty() && WritePrivateProfileStringW(L"Missions", L"Mode", text.c_str(), file.c_str()) &&
           GetPrivateProfileIntW(L"Missions", L"Mode", -1, file.c_str()) == aMode;
}

uint32_t ReadMode() noexcept
{
    const auto file = PreferenceFile();
    if (file.empty())
        return 1;
    const uint32_t value = GetPrivateProfileIntW(L"Missions", L"Mode", 2, file.c_str());
    return value <= 2 ? value : 1;
}

bool Ready() noexcept
{
    const auto* pPlayer = PlayerCharacter::Get();
    auto* pUI = UI::Get();
    return pPlayer && pPlayer->parentCell && !pPlayer->IsStillLoading() && pUI &&
           !pUI->GetMenuOpen(BSFixedString("Loading Menu")) && !pUI->GetMenuOpen(BSFixedString("Main Menu"));
}

bool Occupied() noexcept
{
    auto* pPlayer = PlayerCharacter::Get();
    const auto* pTopics = MenuTopicManager::Get();
    return UI::Get()->numPausesGame || (pTopics && pTopics->menuOpen) || pPlayer->IsInCombat() || pPlayer->IsDead() ||
           pPlayer->actorState.IsBleedingOut();
}

void Ordered(std::vector<uint16_t>& aValues) noexcept
{
    std::sort(aValues.begin(), aValues.end());
    aValues.erase(std::unique(aValues.begin(), aValues.end()), aValues.end());
}

std::string Numbers(std::span<const uint16_t> aValues) noexcept
{
    std::string result;
    for (uint16_t value : aValues)
    {
        if (!result.empty())
            result += ",";
        result += std::to_string(value);
    }
    return result.empty() ? "-" : result;
}

bool Special(Difference aKind) noexcept
{
    using D = Difference;
    return aKind == D::VisitVillage || aKind == D::WaitInVillage || aKind == D::MoundFirst ||
           aKind == D::PastFight || aKind == D::Cellar || aKind == D::Entrance || aKind == D::UseExit;
}

bool SameId(std::string_view a, std::string_view b) noexcept
{
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : int(c); };
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [&](char x, char y) { return lower(x) == lower(y); });
}
}

MissionService::MissionService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
    , m_mode(static_cast<Mode>(ReadMode()))
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&MissionService::OnUpdate>(this);
    m_syncConnection = aDispatcher.sink<NotifyMissionSync>().connect<&MissionService::OnPeer>(this);
    m_recallConnection = aDispatcher.sink<NotifyMissionRecall>().connect<&MissionService::OnRecall>(this);
}

void MissionService::Reset() noexcept
{
    m_mine.clear();
    m_peers.clear();
    m_gaps.clear();
    m_receipts.clear();
    m_journey = {};
    m_schedule = {};
    m_runs = {};
    m_lastMetrics = m_totalMicros = m_sweeps = m_peakMicros = 0;
    m_request = {};
    m_nextRequest = m_bedroomSince = m_jobSince = 0;
    m_bedroomTold = m_jobTold = false;
    m_member = m_next = m_sequence = m_previous = m_lastNotice = 0;
    ++m_epoch;
}

bool MissionService::Active() const noexcept
{
    const auto& party = m_world.GetPartyService();
    return m_mode != Mode::Off && m_transport.IsOnline() && party.IsInParty() && m_member && party.GetMembershipId() == m_member &&
           Gardner::g_boundary.Current(m_session) && !m_world.ctx().at<StepService>().IsOff();
}

MissionService::Readers MissionService::Functions() const noexcept
{
    const auto& papyrus = m_world.ctx().at<PapyrusService>();
    return {papyrus.Get("Quest", "IsRunning"), papyrus.Get("Quest", "IsObjectiveDisplayed"),
            papyrus.Get("Quest", "IsObjectiveCompleted"), papyrus.Get("Quest", "IsObjectiveFailed")};
}

bool MissionService::Observe(TESQuest* apQuest, State& aState, bool aBusy, const Readers& acReaders) const noexcept
{
    const auto& [pRuns, pDisplayed, pDone, pFailed] = acReaders;
    if (!apQuest || !pRuns || !pDisplayed || !pDone || !pFailed)
        return false;
    const PapyrusFunction<bool, TESQuest> runs(pRuns);
    aState.Current = apQuest->currentStage;
    if (runs(apQuest))
        aState.Flags |= Running;
    if (apQuest->flags & TESQuest::Flags::Completed)
        aState.Flags |= Completed;
    if (apQuest->flags & TESQuest::Flags::Failed)
        aState.Flags |= Failed;
    if (apQuest->IsActive())
        aState.Flags |= Tracked;
    for (auto* pStage : apQuest->stages)
        if (pStage && apQuest->IsStageDone(pStage->stageIndex))
            aState.Done.push_back(pStage->stageIndex);
    Ordered(aState.Done);
    if (aState.Flags & Running)
    {
        if (aBusy)
            aState.Flags |= Busy;
        for (uint32_t i = 0; apQuest->scenes.data && i < apQuest->scenes.length; ++i)
            if (apQuest->scenes.data[i] && apQuest->scenes.data[i]->isPlaying)
                aState.Flags |= Scene;
        const PapyrusFunction<bool, TESQuest, int32_t> displayed(pDisplayed), done(pDone), failed(pFailed);
        for (const auto* pObjective : apQuest->objectives)
        {
            if (!pObjective || !displayed(apQuest, pObjective->stageId))
                continue;
            aState.Flags |= Accepted;
            if (pObjective->stageId >= kFailedGoal)
                return false;
            if (failed(apQuest, pObjective->stageId))
                aState.FailedGoals.push_back(pObjective->stageId);
            else if (!done(apQuest, pObjective->stageId))
                aState.Goals.push_back(pObjective->stageId);
        }
        Ordered(aState.Goals);
        Ordered(aState.FailedGoals);
    }
    return aState.Done.size() <= Gardner::MissionRow::kMaxDone &&
           aState.Goals.size() + aState.FailedGoals.size() <= Gardner::MissionRow::kMaxGoals;
}

// A departure and a return can both occur before the next half-second sample.
// Invalidate the departing player's evidence immediately, including any pending reply.
void MissionService::Roster(std::span<const uint32_t> aMembers) noexcept
{
    const auto gone = [&](uint32_t id) { return std::find(aMembers.begin(), aMembers.end(), id) == aMembers.end(); };
    std::erase_if(m_peers, [&](const auto& entry) { return gone(entry.first); });
    std::erase_if(m_gaps, [&](const auto& entry) { return gone(entry.first.first); });
    if (m_request.Player && gone(m_request.Player))
        m_request = {};
    if (m_journey.Player && gone(m_journey.Player))
        m_journey = {};
}

void MissionService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto& party = m_world.GetPartyService();
    const uint64_t membership = party.GetMembershipId();
    if (m_mode == Mode::Off || !m_transport.IsOnline() || !party.IsInParty() || !membership ||
        party.GetPartyMembers().size() < 2 || m_world.ctx().at<StepService>().IsOff())
    {
        if (m_member)
            Reset();
        return;
    }
    const auto stamp = Gardner::g_boundary.Capture();
    const uint64_t now = m_world.GetTick();
    if (m_member != membership || m_session != stamp || now < m_previous)
    {
        Reset();
        m_member = membership;
        m_session = stamp;
        spdlog::info("Mission scope load {} link {} epoch {} mode {} tick {}", stamp.Load, stamp.Link, m_epoch,
                     static_cast<uint32_t>(m_mode), now);
    }
    m_previous = now;
    if (now < m_next)
        return;
    m_next = now + kSample;
    std::erase_if(m_peers, [&](const auto& acPair) { return !party.IsMember(acPair.first); });
    if (!Ready())
        return;
    const auto started = std::chrono::steady_clock::now();
    const auto functions = Functions();
    const bool busy = Occupied();
    for (size_t i = 0; i < kCount; ++i)
    {
        const uint32_t quest = Catalog[i].Quest;
        auto* pQuest = Cast<TESQuest>(TESForm::GetById(quest));
        State state;
        if (!Observe(pQuest, state, busy, functions))
        {
            m_mine.erase(quest);
            continue;
        }
        auto& last = m_mine[quest];
        // A stage bit may appear before IsRunning on the first start. A stopped
        // stage zero alone cannot prove that the player has completed an earlier run.
        auto& run = m_runs[i];
        if (state.Open())
        {
            const auto& prior = last.Value.Done;
            if (run.Ended || (last.Looks && !std::includes(state.Done.begin(), state.Done.end(), prior.begin(), prior.end())))
                run = {run.Number + 1, false, false};
            run.Accepted |= state.Started();
        }
        else if (run.Accepted || (state.Flags & (Completed | Failed)))
            run.Ended = true;
        state.Round = run.Number;
        if (!last.Looks || last.Value != state)
        {
            const bool changed = last.Looks && !last.Value.SameStory(state);
            if (changed || state.Relevant())
                m_schedule.Slots[i].Dirty = true;
            if (changed)
                spdlog::info("Mission local {} current {} done [{}] open [{}] round {} tick {}", Catalog[i].Id, state.Current,
                             Numbers(state.Done), Numbers(state.Goals), state.Round, now);
        }
        last.Observe(std::move(state), now);
    }
    if (!Active())
        return;
    CheckReceipts(now);
    Publish(now);
    const bool quiet = busy || m_world.ctx().at<StepService>().Asks();
    CheckLocal(now, quiet);
    CompareAll(now, quiet);
    const auto elapsed = std::chrono::steady_clock::now() - started;
    const auto micros = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count());
    m_peakMicros = std::max(m_peakMicros, micros);
    m_totalMicros += micros;
    ++m_sweeps;
    if (!m_lastMetrics || now >= m_lastMetrics + 30000)
    {
        spdlog::info("Mission sweep quests {} peers {} differences {} samples {} mean-us {} peak-us {} tick {}",
                     m_mine.size(), m_peers.size(), m_gaps.size(), m_sweeps, m_totalMicros / m_sweeps, m_peakMicros, now);
        m_lastMetrics = now;
        m_sweeps = m_totalMicros = m_peakMicros = 0;
    }
}

void MissionService::Publish(uint64_t aNow) noexcept
{
    using Frame = Gardner::MissionFrame;
    const auto period = [&](size_t i) -> uint64_t
    {
        const uint32_t quest = Catalog[i].Quest;
        const auto it = m_mine.find(quest);
        if (it == m_mine.end())
            return 0;
        const auto& state = it->second.Value;
        if (state.Open())
        {
            if (quest == Blade || quest == Meadery || quest == Wall || quest == Barrow)
                return kSample;
            for (const auto& rule : Recoverable)
                if (rule.Quest == quest && (state.Current == rule.Before || state.Current == rule.Stage))
                    return kSample;
        }
        // Empty saves respond to a running peer. Never infer no progress from silence.
        if (state.Open() && ((state.Flags & Tracked) || m_schedule.Slots[i].Dirty))
            return 1000;
        for (const auto& [player, peer] : m_peers)
        {
            const auto other = peer.View.Quests.find(quest);
            if (other != peer.View.Quests.end() && other->second.Fresh(aNow) &&
                (state.Open() || other->second.Value.Open()) && !state.SameStory(other->second.Value))
                return 1500;
        }
        if (state.Open())
            return 3500;
        return state.Relevant() || m_schedule.Slots[i].Dirty ? 30000 : 0;
    };
    const auto selected = m_schedule.Due(aNow, kPages * Frame::kMaxRows, period);
    for (size_t first = 0; first < selected.size(); first += Frame::kMaxRows)
    {
        RequestMissionSync request;
        auto& frame = request.Frame;
        frame.Membership = m_member;
        frame.Observed = aNow;
        frame.Epoch = m_epoch;
        frame.Sequence = m_sequence + 1;
        std::array<size_t, Frame::kMaxRows> queued{};
        for (size_t j = first; j < selected.size() && j - first < Frame::kMaxRows; ++j)
        {
            const size_t i = selected[j];
            const auto& state = m_mine.at(Catalog[i].Quest).Value;
            Gardner::MissionRow row;
            if (!m_world.GetModSystem().GetServerModId(Catalog[i].Quest, row.Quest))
                continue;
            row.Current = state.Current;
            row.Round = state.Round;
            row.Flags = state.Flags;
            row.Done.assign(state.Done.begin(), state.Done.end());
            row.Goals.assign(state.Goals.begin(), state.Goals.end());
            for (const auto goal : state.FailedGoals)
                row.Goals.push_back(static_cast<uint16_t>(goal | kFailedGoal));
            queued[frame.Rows.size()] = i;
            frame.Rows.push_back(std::move(row));
        }
        if (frame.Rows.empty())
            continue;
        if (!frame.Valid() || !Active() || !m_transport.Send(request))
            break;
        ++m_sequence;
        for (size_t r = 0; r < frame.Rows.size(); ++r)
            m_schedule.Slots[queued[r]] = {aNow, false, true};
    }
}

void MissionService::OnPeer(const NotifyMissionSync& acMessage) noexcept
{
    const auto& party = m_world.GetPartyService();
    const auto& frame = acMessage.Frame;
    if (!Active() || acMessage.Recipient != m_member || !frame.Valid() || !acMessage.PlayerId ||
        acMessage.PlayerId == m_transport.GetLocalPlayerId() || !party.IsMember(acMessage.PlayerId))
        return;
    const uint64_t now = m_world.GetTick();
    if (!frame.Timely(now))
        return;
    auto& peer = m_peers[acMessage.PlayerId];
    const bool changed = peer.View.Membership != frame.Membership || peer.View.Epoch != frame.Epoch;
    const bool fresh = changed || peer.View.Sequence + 1 != frame.Sequence;
    if (!peer.View.Begin(frame.Membership, frame.Epoch, frame.Sequence))
        return;
    if (fresh)
    {
        peer.Token = ++m_tokens;
        std::erase_if(m_gaps, [&](const auto& acGap) { return acGap.first.first == acMessage.PlayerId; });
    }
    for (const auto& row : frame.Rows)
    {
        const uint32_t quest = m_world.GetModSystem().GetGameId(row.Quest);
        const auto* pEntry = Find(quest);
        if (!pEntry)
            continue;
        State state{};
        state.Current = row.Current;
        state.Flags = row.Flags;
        state.Round = row.Round;
        state.Done.assign(row.Done.begin(), row.Done.end());
        for (const uint16_t goal : row.Goals)
            if (goal & kFailedGoal)
                state.FailedGoals.push_back(static_cast<uint16_t>(goal ^ kFailedGoal));
            else
                state.Goals.push_back(goal);
        peer.View.Quests[quest].Observe(std::move(state), std::min(now, frame.Observed));
    }
}

uint64_t MissionService::Token(uint32_t aPlayer) const noexcept
{
    const auto it = m_peers.find(aPlayer);
    return Active() && m_world.GetPartyService().IsMember(aPlayer) && it != m_peers.end() ? it->second.Token : 0;
}

bool MissionService::MatchesOffer(uint32_t aPlayer, uint64_t aToken, uint32_t aQuest, uint16_t aStage,
                                  uint32_t aBase, std::span<const uint16_t> aBefore, uint64_t aNow) const noexcept
{
    if (m_receipts.contains({aQuest, aStage}) || !CanMatch(aPlayer, aToken) || !Ready() || Occupied())
        return false;
    const auto* pRule = Reviewed(aQuest, aStage);
    const auto mine = m_mine.find(aQuest);
    const auto& other = m_peers.at(aPlayer).View.Quests;
    const auto their = other.find(aQuest);
    if (!pRule || mine == m_mine.end() || their == other.end() ||
        !Matches(*pRule, aBase, aBefore, mine->second, their->second, aNow))
        return false;
    // The cached local observation is a prerequisite only. Read the actual game one last time.
    State live;
    auto* pQuest = Cast<TESQuest>(TESForm::GetById(aQuest));
    return pQuest && (pQuest->flags & TESQuest::Flags::RunOnce) && !(pQuest->flags & TESQuest::Flags::AllowRepeatStages) &&
           Observe(pQuest, live, false, Functions()) && live == mine->second.Value && Active();
}

bool MissionService::StillMissing(uint32_t aPlayer, uint64_t aToken, uint32_t aQuest,
                                  uint16_t aStage, uint64_t aNow) const noexcept
{
    if (!aStage || m_receipts.contains({aQuest, aStage}) || !CanMatch(aPlayer, aToken) || !Ready() || Occupied())
        return false;
    const auto ours = m_mine.find(aQuest);
    const auto& theirs = m_peers.at(aPlayer).View.Quests;
    const auto other = theirs.find(aQuest);
    if (ours == m_mine.end() || other == theirs.end() || SingleGap(aQuest, ours->second, other->second, aNow) != aStage)
        return false;
    State live;
    auto* pQuest = Cast<TESQuest>(TESForm::GetById(aQuest));
    return pQuest && (pQuest->flags & TESQuest::Flags::RunOnce) && !(pQuest->flags & TESQuest::Flags::AllowRepeatStages) &&
           Observe(pQuest, live, false, Functions()) && live == ours->second.Value && Active();
}

void MissionService::AskForRecord(Gap& aGap, uint32_t aPlayer, uint32_t aQuest, uint16_t aStage, uint64_t aNow) noexcept
{
    const auto cell = PlayerCharacter::Get()->parentCell->formID;
    if (m_receipts.contains({aQuest, aStage}) ||
        (aNow < aGap.NextRequest && aGap.Requested == aStage && aGap.LastCell == cell) ||
        !m_world.ctx().at<StepService>().CanRecall(aPlayer, aQuest, aStage))
        return;
    const auto& partner = m_peers.at(aPlayer);
    RequestMissionRecall query;
    if (!m_world.GetModSystem().GetServerModId(aQuest, query.Quest))
        return;
    query.Membership = m_member;
    query.Epoch = m_epoch;
    query.Observed = aNow;
    query.PlayerId = aPlayer;
    query.PeerMembership = partner.View.Membership;
    query.PeerEpoch = partner.View.Epoch;
    query.Nonce = ++m_nonce;
    query.Stage = aStage;
    if (!query.Valid() || !Active() || !m_transport.Send(query))
        return;
    m_request = {partner.Token, query.Nonce, aNow, aPlayer, aQuest, aStage};
    m_nextRequest = aNow + 3500;
    aGap.NextRequest = aNow + 30000;
    aGap.LastCell = cell;
    aGap.Requested = aStage;
    spdlog::info("Mission requested original line, quest {:X} stage {} player {} tick {}", aQuest, aStage, aPlayer, aNow);
}

void MissionService::OnRecall(const NotifyMissionRecall& acMessage) noexcept
{
    const auto now = m_world.GetTick();
    const auto request = m_request;
    if (!request.Nonce || !acMessage.Valid() || !acMessage.Timely(now) || acMessage.Observed != request.At ||
        acMessage.Membership != m_member || acMessage.Epoch != m_epoch || acMessage.Nonce != request.Nonce ||
        acMessage.PlayerId != request.Player || !CanMatch(request.Player, request.Token))
        return;
    const auto& peer = m_peers.at(request.Player).View;
    const auto& step = acMessage.Step;
    if (peer.Membership != acMessage.PeerMembership || peer.Epoch != acMessage.PeerEpoch ||
        step.Since.size() != 1 || step.Since[0] != request.Stage || m_world.GetModSystem().GetGameId(step.Quest) != request.Quest)
        return;
    m_request = {};
    // A matching reply is still only evidence for a question at the local speaker.
    NotifyQuestStep recovered;
    recovered.PlayerId = request.Player;
    recovered.Step = step;
    recovered.Far = recovered.Again = true;
    if (!m_world.ctx().at<StepService>().Recall(recovered, request.Token))
    {
        // A genuine line exists. They may just be walking up to the NPC in this
        // same cell. The server still enforces its independent request budget.
        if (auto it = m_gaps.find({request.Player, request.Quest}); it != m_gaps.end())
            it->second.NextRequest = now + 3500;
        spdlog::info("Mission retained manual path, quest {:X} stage {} tick {}", request.Quest, request.Stage, now);
    }
}

// SetStage returning and the fragment changing the journal are separate events.
// Only the latter can produce a receipt. Failure never schedules another write.
void MissionService::Expect(uint32_t aPlayer, uint64_t aToken, uint32_t aQuest, uint16_t aStage, uint64_t aNow) noexcept
{
    if (!CanMatch(aPlayer, aToken))
        return;
    const auto& other = m_peers.at(aPlayer).View.Quests;
    if (const auto it = other.find(aQuest); it != other.end() && it->second.Value.Current == aStage)
    {
        m_receipts.try_emplace(std::make_pair(aQuest, aStage), Receipt{aNow, Result::Pending, it->second.Value});
        spdlog::info("Mission awaiting journal {} stage {} player {} tick {}", Find(aQuest)->Id, aStage, aPlayer, aNow);
    }
}

void MissionService::CheckReceipts(uint64_t aNow) noexcept
{
    for (auto& [key, receipt] : m_receipts)
    {
        if (receipt.Outcome != Result::Pending)
            continue;
        const auto [quest, stage] = key;
        const auto mine = m_mine.find(quest);
        if (mine != m_mine.end() && mine->second.Since >= receipt.At && mine->second.At > receipt.At &&
            mine->second.Settled(aNow) &&
            mine->second.Value.Has(stage) && mine->second.Value.SameStory(receipt.Expected))
        {
            receipt.Outcome = Result::Observed;
            spdlog::info("Mission journal confirmed {} stage {} tick {}", Find(quest)->Id, stage, aNow);
        }
        else if (aNow >= receipt.At + 15000)
        {
            receipt.Outcome = Result::Unconfirmed;
            spdlog::warn("Mission journal unconfirmed {} stage {} tick {}. No retry.", Find(quest)->Id, stage, aNow);
        }
    }
}

bool MissionService::HeardLately(const uint32_t aQuest, const Difference aKind, const uint64_t aNow) const noexcept
{
    const auto it = m_heard.find({aQuest, aKind});
    return it != m_heard.end() && aNow >= it->second && aNow < it->second + kSameHint;
}

void MissionService::Tell(const std::string& acLine) const noexcept
{
    m_world.GetOverlayService().SendSystemMessage(acLine);
}

std::string MissionService::Describe(uint32_t aPlayer, uint32_t aQuest, Difference aKind) const noexcept
{
    const auto& players = m_world.GetPartyService().GetPlayers();
    const auto it = players.find(aPlayer);
    const std::string who = it == players.end() ? "Your partner" : it->second.c_str();
    const auto* pQuest = Find(aQuest);
    const auto& steps = m_world.ctx().at<StepService>();
    const char* pName = steps.NameInJournal(aQuest);
    const std::string name = pName ? pName : pQuest ? pQuest->Id : "Quest";
    using D = Difference;
    switch (aKind)
    {
    case D::Attic: return "Ask Delphine for the attic room yourself. Follow her into the bedroom and close the door.";
    case D::VisitVillage: return who + " reached Kynesgrove. Enter the village before going to the dragon mound.";
    case D::WaitInVillage: return "Wait in Kynesgrove for " + who + " to reach the village before climbing.";
    case D::MoundFirst: return who + " reached the mound. Enter Kynesgrove first to start your own scene.";
    case D::PastFight: return who + " has already passed the dragon fight. Enter Kynesgrove and follow your own scene.";
    case D::Cellar: return "Talk to Sabjorn about the job. Check your own meadery key and poison before entering the cellar.";
    case D::Entrance: return "Meet Esbern and Delphine outside Karthspire. Walk in together before joining beyond the pillars.";
    case D::UseExit: return "Follow your own escape route out of Bloodskal Barrow before joining outside.";
    case D::LocalAcceptance:
        return who + " has " + name + " open. Check that you have accepted it too.";
    case D::PeerAcceptance: return name + " is open here. Wait for " + who + " to accept it too.";
    case D::DifferentRun: return "This job can begin again and again, and one of you may be at another one. That can't be compared after a load.";
    case D::PeerFinished: return who + " has finished or failed this quest. Your own ending is still open.";
    case D::LocalFinished: return "Your ending is recorded. " + who + " still has this quest open.";
    case D::DifferentGoals: return "Same stage, different objective outcomes. Compare your journals before moving on.";
    case D::DifferentHistory: return "Your quest histories differ. Check your own next objective.";
    default: return "Current stage, recorded steps and observed objectives agree.";
    }
}

void MissionService::CompareAll(uint64_t aNow, bool aQuiet) noexcept
{
    using D = Difference;
    std::set<GapKey> seen;
    for (const auto& [player, peer] : m_peers)
    {
        for (const auto& [quest, other] : peer.View.Quests)
        {
            const auto mine = m_mine.find(quest);
            if (!other.Fresh(aNow) || mine == m_mine.end() || !mine->second.Fresh(aNow, kActionAge))
                continue;
            const auto& a = mine->second.Value;
            const auto& b = other.Value;
            const auto kind = Compare(quest, a, b);
            const GapKey key{player, quest};
            if (kind == D::None)
            {
                if (m_gaps.erase(key))
                    spdlog::info("Mission aligned {} player {} current {} tick {}", Find(quest)->Id, player, a.Current, aNow);
                continue;
            }
            if (!a.Open() && !b.Open())
                continue;
            seen.insert(key);
            auto& gap = m_gaps[key];
            if (gap.Kind != kind)
                gap = {kind, aNow};
            // A menu or a fight changes the marks of every quest, and nobody wants to read all of them again for that.
            if (!a.SameStory(gap.Mine) || !b.SameStory(gap.Theirs))
            {
                gap.Mine = a;
                gap.Theirs = b;
                spdlog::info("Mission difference {} player {} reason {} local {} [{}] peer {} [{}] tick {} local-done [{}] peer-done [{}] rounds {} {}",
                             Find(quest)->Id, player, static_cast<int>(kind), a.Current, Numbers(a.Goals), b.Current, Numbers(b.Goals), aNow,
                             Numbers(a.Done), Numbers(b.Done), a.Round, b.Round);
            }
            if (!aQuiet && kind == D::DifferentHistory && m_mode == Mode::Auto &&
                aNow >= gap.Since + 4000 && aNow >= m_nextRequest)
            {
                if (const auto stage = SingleGap(quest, mine->second, other, aNow))
                    AskForRecord(gap, player, quest, stage, aNow);
            }
            if (gap.Told || aQuiet || !mine->second.Settled(aNow) || !other.Settled(aNow) ||
                (a.Flags & (Scene | Busy)) || (m_lastNotice && aNow < m_lastNotice + 20000))
                continue;
            const bool attic = kind == D::Attic;
            // An earlier invitation can have been generic. If the personal step
            // is still missing a minute later, give the specific local instruction.
            const uint64_t delay = attic ? (m_world.ctx().at<StepService>().WasInvited(quest) ? 60000 : 15000) : kTogether;
            // Nobody knows whether the one who is behind is on the way at all.
            if ((!Special(kind) && !attic) || kind == D::WaitInVillage || aNow < gap.Since + delay)
                continue;
            gap.Told = true;
            // Whether the friend is in the village, at the mound or past the fight, the way there is the same.
            const auto same = kind == D::MoundFirst || kind == D::PastFight ? D::VisitVillage : kind;
            if (HeardLately(quest, same, aNow))
                continue;
            Tell(Describe(player, quest, kind));
            m_heard[{quest, same}] = aNow;
            m_lastNotice = aNow;
        }
    }
    // Stale and unobserved rows are unknown. Never log them as aligned.
    std::erase_if(m_gaps, [&](const auto& acPair)
    {
        if (seen.contains(acPair.first))
            return false;
        spdlog::info("Mission comparison unavailable {} player {} tick {}", Find(acPair.first.second)->Id, acPair.first.first, aNow);
        return true;
    });
}

std::string MissionService::LocalHint(uint32_t aQuest) const noexcept
{
    const uint64_t now = m_world.GetTick();
    const auto mine = m_mine.find(aQuest);
    if (mine == m_mine.end() || !mine->second.Fresh(now, kActionAge) || !mine->second.Value.Open())
        return {};
    const auto& a = mine->second.Value;
    if (aQuest == Meadery && a.Current == 40 && a.Has(30) && a.Has(40) && !a.Has(45) && !a.Has(55))
    {
        auto* key = TESForm::GetById(0x2BAA7);
        auto* poison = TESForm::GetById(0x2BAAB);
        auto* player = PlayerCharacter::Get();
        if (key && poison && (player->GetItemCountInInventory(key) <= 0 || player->GetItemCountInInventory(poison) <= 0))
            return "Sabjorn's job is recorded, but your key or poison is missing. Wait before using the nest. Check /missions TG03.";
    }
    if (aQuest != Blade)
        return {};
    if (a.Current == 30 && a.Has(30) && !a.Has(32) && PlayerCharacter::Get()->parentCell->formID == 0x133C6)
    {
        auto* quest = Cast<TESQuest>(TESForm::GetById(Blade));
        for (uint32_t i = 0; quest && quest->scenes.data && i < quest->scenes.length; ++i)
        {
            const auto* scene = quest->scenes.data[i];
            if (scene && scene->formID == 0x32927 && scene->isPlaying && scene->currentPhaseIndex == 6)
                return "Delphine is waiting for the bedroom scene. Follow her inside and close the bedroom door behind you.";
        }
    }
    return {};
}

void MissionService::CheckLocal(uint64_t aNow, bool aQuiet) noexcept
{
    // A stalled local scene or a missed item can persist even with identical stage numbers.
    const auto check = [&](uint32_t quest, uint16_t stage, uint64_t& since, bool& told, uint64_t delay)
    {
        const auto it = m_mine.find(quest);
        if (told || it == m_mine.end() || it->second.Value.Current != stage || !it->second.Value.Open())
        {
            since = 0;
            return;
        }
        const auto text = LocalHint(quest);
        if (text.empty())
        {
            since = 0;
            return;
        }
        if (!since)
            since = aNow;
        if (aQuiet || aNow < since + delay || (m_lastNotice && aNow < m_lastNotice + 20000))
            return;
        Tell(text);
        spdlog::info("Mission local reminder {} stage {} tick {}", Find(quest)->Id, stage, aNow);
        told = true;
        m_lastNotice = aNow;
    };
    check(Blade, 30, m_bedroomSince, m_bedroomTold, 30000);
    check(Meadery, 40, m_jobSince, m_jobTold, 15000);
}

bool MissionService::Hint() const noexcept
{
    if (!Active() || !Ready() || Occupied() || m_world.ctx().at<StepService>().Asks())
        return false;
    for (auto id : {Blade, Meadery})
        if (const auto text = LocalHint(id); !text.empty())
        {
            Tell(text);
            return true;
        }
    const uint64_t now = m_world.GetTick();
    // Only what says where to go. That two quests differ helps nobody who asks why somebody stands still.
    for (const auto& [key, gap] : m_gaps)
    {
        const auto [player, quest] = key;
        if (!Token(player) || now < gap.Since + 2000)
            continue;
        const auto& actor = m_peers.at(player).View.Quests;
        const auto other = actor.find(quest);
        const auto local = m_mine.find(quest);
        if (local == m_mine.end() || other == actor.end() || !local->second.Fresh(now, kActionAge) || !other->second.Fresh(now))
            continue;
        const auto& a = local->second.Value;
        const auto& b = other->second.Value;
        const auto kind = Compare(quest, a, b);
        if (kind != gap.Kind || (kind != Difference::Attic && !Special(kind)))
            continue;
        Tell(fmt::format("{} | {} /missions {} shows both journals.", Find(quest)->Id, Describe(player, quest, kind), Find(quest)->Id));
        return true;
    }
    return false;
}

void MissionService::Status(std::string_view aId) noexcept
{
    const auto* pQuery = std::find_if(std::begin(Catalog), std::end(Catalog), [&](const Entry& acQuest) { return SameId(aId, acQuest.Id); });
    if (!aId.empty() && pQuery == std::end(Catalog))
        return Tell("Use /missions, /missions MQ106, /missions TG03, /missions on, watch or off.");
    if (!Active() || !Ready())
        return Tell(m_mode == Mode::Off ? "Mission sync is off. Use /missions watch or /missions on." :
                    "Waiting for a loaded party with quest steps enabled. Check /queststeps and the server's party quest setting.");
    const uint64_t now = m_world.GetTick();
    const auto& players = m_world.GetPartyService().GetPlayers();
    const auto& steps = m_world.ctx().at<StepService>();
    const bool query = !aId.empty();
    std::vector<std::pair<unsigned, std::string>> lines;
    unsigned compared{};
    for (const auto& [player, peer] : m_peers)
    {
        if (!m_world.GetPartyService().IsMember(player))
            continue;
        const auto who = players.find(player);
        for (const auto& [quest, sample] : peer.View.Quests)
        {
            if ((query && pQuery->Quest != quest) || !sample.Fresh(now, query && !sample.Value.Open() ? kSeldomSent : kFresh))
                continue;
            const auto mine = m_mine.find(quest);
            if (mine == m_mine.end() || !mine->second.Fresh(now, kActionAge))
                continue;
            const auto& a = mine->second.Value;
            const auto& b = sample.Value;
            if (!query && !a.Open() && !b.Open())
                continue;
            ++compared;
            const auto kind = Compare(quest, a, b);
            if (!query && kind == Difference::None)
                continue;
            const unsigned rank = Special(kind) || kind == Difference::Attic ? 0 : ((a.Flags | b.Flags) & Tracked) ? 1 : 2;
            const char* pWho = who != players.end() ? who->second.c_str() : "Partner";
            const auto detail = Describe(player, quest, kind);
            auto line = fmt::format("{} | You {} [{}] | {} {} [{}] | {}", Find(quest)->Id,
                               a.Current, Numbers(a.Goals), pWho, b.Current, Numbers(b.Goals), detail);
            if (query && ((a.Flags | b.Flags) & Scene))
                line += " A scene is playing. Journal comparison cannot verify scene timing.";
            if (!a.FailedGoals.empty() || !b.FailedGoals.empty())
                line += fmt::format(" Failed objectives here [{}], there [{}].", Numbers(a.FailedGoals), Numbers(b.FailedGoals));
            if (query && a.Done != b.Done)
            {
                std::vector<uint16_t> yours, theirs;
                std::set_difference(a.Done.begin(), a.Done.end(), b.Done.begin(), b.Done.end(), std::back_inserter(yours));
                std::set_difference(b.Done.begin(), b.Done.end(), a.Done.begin(), a.Done.end(), std::back_inserter(theirs));
                line += fmt::format(" Steps only here [{}], only there [{}].", Numbers(yours), Numbers(theirs));
            }
            lines.emplace_back(rank, std::move(line));
        }
    }
    if (!query)
        Tell(fmt::format("Mission sync {} | {} local quests read | {} fresh active comparisons | {} differences. /missions MQ106 shows one quest.",
                        m_mode == Mode::Auto ? "on" : "watch", m_mine.size(), compared, lines.size()));
    if (!compared)
        Tell(query && !m_peers.empty() ? "Nothing from your partner about this quest. They may not have begun it." :
                                         "Nothing from your partner yet. Keep both games loaded and in the same party.");
    std::stable_sort(lines.begin(), lines.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (size_t i = 0; i < lines.size() && (query || i < 3); ++i)
        Tell(lines[i].second);
    if (!query)
        return;
    if (const auto hint = LocalHint(pQuery->Quest); !hint.empty())
        Tell(hint);
    for (const auto& [key, receipt] : m_receipts)
        if (key.first == pQuery->Quest)
            Tell(fmt::format("Missed talk at step {} | {}", key.second,
                  receipt.Outcome == Result::Observed ? "Journal change confirmed." :
                  receipt.Outcome == Result::Pending ? "Waiting for the journal to update." :
                  "Could not verify the journal change. Check your next objective. No automatic retry."));
    if (const char* pGoal = steps.GoalInJournal(pQuery->Quest))
        Tell(std::string("Your current objective | ") + pGoal);
    if (pQuery->Quest == Meadery)
    {
        const auto has = [](uint32_t item)
        {
            auto* pForm = TESForm::GetById(item);
            return !pForm ? "unknown" : PlayerCharacter::Get()->GetItemCountInInventory(pForm) > 0 ? "yes" : "no";
        };
        Tell(fmt::format("Your meadery key {} | poison {} | brewhouse key {} | dresser key {}. The brewhouse key hangs by the exit inside.",
                         has(0x2BAA7), has(0x2BAAB), has(0x5CDBC), has(0x5CDC6)));
    }
}

void MissionService::Command(std::string_view aText) noexcept
{
    if (aText.starts_with("/missions"))
        aText.remove_prefix(9);
    while (!aText.empty() && aText.front() == ' ')
        aText.remove_prefix(1);
    while (!aText.empty() && aText.back() == ' ')
        aText.remove_suffix(1);
    if (SameId(aText, "on") || SameId(aText, "watch") || SameId(aText, "off"))
    {
        m_mode = SameId(aText, "on") ? Mode::Auto : SameId(aText, "watch") ? Mode::Watch : Mode::Off;
        Reset();
        const bool saved = WriteMode(static_cast<uint32_t>(m_mode));
        Tell(m_mode == Mode::Auto ? "Mission sync on. Compare journals and catch up on reviewed missed lines beside the speaker." :
             m_mode == Mode::Watch ? "Mission watch on. Compare journals and give hints only. Regular quest steps keep their own setting." :
             "Mission sync off. Regular quest steps keep their own setting.");
        if (!saved)
            Tell("Could not save this choice. It applies for this game session.");
        return;
    }
    Status(aText);
}

bool MissionService::WarnTravel(uint32_t aTarget, uint32_t aCell, uint32_t aWorld, float aX, float aY) noexcept
{
    if (m_mode != Mode::Auto || !Token(aTarget) || !Ready())
        return false;
    const auto now = m_world.GetTick();
    const auto* pPlayer = PlayerCharacter::Get();
    const auto origin = pPlayer->parentCell->formID;
    const auto stop = [&](const Warned aAbout, const char* pText)
    {
        // Another hint can hold the second click as well, so this one stays answered until its time is up.
        if (m_journey.Player == aTarget && m_journey.About == aAbout && now < m_journey.Until)
            return false;
        m_journey = {now + kSecondClick, aTarget, aAbout};
        Tell(pText);
        spdlog::info("Mission travel held player {} cell {:X} tick {}", aTarget, aCell, now);
        return true;
    };
    // Admission has already checked stages 30 and 40. Their scripts and the key
    // settlement may still be pending when the destination arrives.
    if (!aWorld && (aCell == 0x3D35A || aCell == 0xC5AA0) && origin != aCell)
    {
        State live;
        if (!Observe(Cast<TESQuest>(TESForm::GetById(Meadery)), live, false, Functions()) ||
            !live.Open() || live.Current != 40 || !live.Has(30) || !live.Has(40) || live.Has(45) || live.Has(55))
            return false;
        auto* pKey = TESForm::GetById(0x2BAA7);
        auto* pPoison = TESForm::GetById(0x2BAAB);
        if (pKey && pPoison && (PlayerCharacter::Get()->GetItemCountInInventory(pKey) <= 0 ||
                                PlayerCharacter::Get()->GetItemCountInInventory(pPoison) <= 0))
            return stop(Warned::Job, "Your meadery key or poison is missing. Check /missions TG03 before the nest, or travel again within 30 seconds to go anyway.");
        return false;
    }
    if (aWorld != 0x3C)
        return false;
    // Verified exterior grids around the burial mound. Require agreement of the
    // destination cell and its coordinates, never classify all of Eastmarch.
    struct Grid { uint32_t Cell; int X, Y; };
    constexpr Grid mound[] = {{0xB53B,36,4},{0xB53C,35,4},{0xB53D,34,4},{0xB55C,36,3},{0xB55D,35,3},
                              {0xB55E,34,3},{0xB57D,36,2},{0xB57E,35,2},{0xB57F,34,2}};
    const auto inMound = [&](uint32_t id, float x, float y)
    {
        return std::any_of(std::begin(mound), std::end(mound), [&](const Grid& g)
        {
            return id == g.Cell && x >= g.X * 4096.f && x < (g.X + 1) * 4096.f &&
                   y >= g.Y * 4096.f && y < (g.Y + 1) * 4096.f;
        });
    };
    if (!inMound(aCell, aX, aY) || inMound(origin, pPlayer->position.x, pPlayer->position.y))
        return false;
    const auto& peer = m_peers.at(aTarget).View.Quests;
    const auto other = peer.find(Blade);
    State own;
    if (other == peer.end() || !other->second.Fresh(now) ||
        !Observe(Cast<TESQuest>(TESForm::GetById(Blade)), own, false, Functions()))
        return false;
    const auto gap = Compare(Blade, own, other->second.Value);
    if (gap != Difference::VisitVillage && gap != Difference::MoundFirst && gap != Difference::PastFight)
        return false;
    return stop(Warned::Village, "Your own story has to pass through Kynesgrove first. Walk into the village, or travel again within 30 seconds to go anyway.");
}
