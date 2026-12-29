#include <TiltedOnlinePCH.h>

#include <Services/QuestService.h>
#include <Services/MapService.h>
#include <Services/TradeService.h>
#include <Services/RideService.h>
#include <Services/PlayerService.h>
#include <Services/CharacterService.h>
#include <Services/DiscoveryService.h>
#include <Services/PapyrusService.h>
#include <Messages/NotifyQuestUpdate.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Events/DisconnectedEvent.h>
#include <Events/PartyLeftEvent.h>
#include <Events/UpdateEvent.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <Forms/TESQuest.h>
#include <Forms/TESWorldSpace.h>
#include <Forms/TESObjectCELL.h>
#include <Interface/UI.h>
#include <Systems/OwnershipSystem.h>
#include <Gardner/SessionBoundary.h>
#include <bcrypt.h>

using namespace Gardner;

namespace
{
std::filesystem::path s_scripts;
bool s_reviewedRuntime{};

uint64_t Now() noexcept
{
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

Capability NewKey() noexcept
{
    Capability key{};
    if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&key), sizeof(key), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
        return {};
    return key;
}

bool NoLooseOverrides() noexcept
{
    if (!s_reviewedRuntime || s_scripts.empty())
        return false;
    for (const wchar_t* pName : {L"Quest.pex", L"BQScript.pex", L"BQPlayerScript.pex", L"BQBountyScript.pex",
                                 L"QF_BQ01_00095125.pex", L"QF_BQ02_000BD77F.pex", L"QF_BQ03_000BD78C.pex", L"QF_BQ04_000CBA9A.pex"})
    {
        const auto path = s_scripts / pName;
        if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES)
            return false;
        const DWORD error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND)
            return false;
    }
    return true;
}

Reason LocalRange(Actor* apPlayer, Actor* apTarget) noexcept
{
    auto* pSpace = apPlayer->GetWorldSpace();
    if (!apPlayer->parentCell || !apTarget->parentCell || pSpace != apTarget->GetWorldSpace() ||
        (!pSpace && apPlayer->parentCell != apTarget->parentCell))
        return Reason::WrongCell;
    const glm::vec3 delta = apPlayer->position - apTarget->position;
    const float d2 = glm::dot(delta, delta);
    return std::isfinite(d2) && d2 <= kParticipationRadius * kParticipationRadius ? Reason::None : Reason::TooFar;
}
}

void QuestService::SetGameRoot(const std::filesystem::path& acPath, bool aReviewedRuntime) noexcept
{
    s_reviewedRuntime = aReviewedRuntime && acPath.is_absolute();
    if (s_reviewedRuntime)
        s_scripts = acPath / L"Data" / L"Scripts";
}

void QuestService::SignalLoad() noexcept
{
    // This callback need not run on the game thread. Never access a quest from here.
    Gardner::g_boundary.SignalLoad();
}

uint64_t QuestService::LoadGeneration() noexcept
{
    return Gardner::g_boundary.Load();
}

QuestService::QuestService(World& aWorld, entt::dispatcher& aDispatcher)
    : m_world(aWorld)
    , m_legacyConnection(aDispatcher.sink<NotifyQuestUpdate>().connect<&QuestService::OnLegacyUpdate>(this))
    , m_bountyConnection(aDispatcher.sink<NotifyBounty>().connect<&QuestService::OnBounty>(this))
    , m_updateConnection(aDispatcher.sink<UpdateEvent>().connect<&QuestService::OnUpdate>(this))
    , m_disconnectConnection(aDispatcher.sink<DisconnectedEvent>().connect<&QuestService::OnDisconnected>(this))
    , m_partyLeftConnection(aDispatcher.sink<PartyLeftEvent>().connect<&QuestService::OnPartyLeft>(this))
{
}

void QuestService::OnLegacyUpdate(const NotifyQuestUpdate&) noexcept
{
    if (!m_reportedLegacyUpdate)
    {
        m_reportedLegacyUpdate = true;
        spdlog::warn("Ignored a party journal update without objective evidence. Local quest progress is unchanged.");
    }
}

bool QuestService::Enabled() const noexcept
{
    const auto& settings = m_world.GetServerSettings();
    return m_world.GetTransport().IsOnline() && settings.CooperativeBounties && !settings.AutoPartyJoin;
}

bool QuestService::Ready() const noexcept
{
    if (!m_load || m_load != LoadGeneration() || !s_reviewedRuntime)
        return false;

    auto* pUI = UI::Get();
    if (!pUI || pUI->GetMenuOpen(BSFixedString("Loading Menu")) || pUI->GetMenuOpen(BSFixedString("Main Menu")))
        return false;

    auto* pVm = GameVM::Get();
    auto* pPlayer = PlayerCharacter::Get();
    return pVm && pVm->virtualMachine && !pVm->inactive && pPlayer && pPlayer->parentCell &&
           !pPlayer->IsStillLoading() && DiscoveryService::UsesDefaultModlist();
}

QuestService::Session::Observation QuestService::Observe(Bounty aRule, TESQuest*& apQuest) noexcept
{
    Session::Observation view;
    view.Block = Reason::NotReady;
    apQuest = nullptr;
    const uint32_t questId = QuestBase(aRule);
    if (!questId || m_load != LoadGeneration())
        return view;

    auto* pForm = TESForm::GetById(questId);
    auto* pQuest = pForm ? Cast<TESQuest>(pForm) : nullptr;
    if (!pQuest || pQuest->formID != questId || pQuest->IsStillLoading() || pQuest->type != TESQuest::Type::Miscellaneous ||
        !pQuest->IsEnabled() || pQuest->currentInstanceID == UINT32_MAX)
        return view;

    view.Block = Reason::Incompatible;
    using Flags = TESQuest::Flags;
    if ((pQuest->flags & Flags::StageWait) || pQuest->GetStageItemCount(kAfterKill) != 1 ||
        pQuest->scenes.length > pQuest->scenes.capacity || (pQuest->scenes.length && !pQuest->scenes.data))
        return view;
    for (uint32_t i = 0; i < pQuest->scenes.length; ++i)
    {
        if (pQuest->scenes[i] && pQuest->scenes[i]->isPlaying)
            return view;
    }

    auto& functions = m_world.ctx().at<PapyrusService>();
    const void* pRunning = functions.Get("Quest", "IsRunning");
    const void* pDisplayed = functions.Get("Quest", "IsObjectiveDisplayed");
    const void* pDone = functions.Get("Quest", "IsObjectiveCompleted");
    const void* pFailed = functions.Get("Quest", "IsObjectiveFailed");
    const void* pDead = functions.Get("Actor", "IsDead");
    if (!pRunning || !pDisplayed || !pDone || !pFailed || !pDead)
        return view;

    using Check = PapyrusFunction<bool, TESQuest, int>;
    const PapyrusFunction<bool, TESQuest> running(pRunning);
    const PapyrusFunction<bool, Actor> dead(pDead);
    auto* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || dead(pPlayer) || !running(pQuest))
        return view;

    view.Block = Reason::NoTarget;
    auto* pAlias = pQuest->GetAliasedRef(kTargetAlias);
    auto* pTarget = pAlias ? Cast<Actor>(pAlias) : nullptr;
    if (!pTarget || pTarget == pPlayer || pTarget->IsStillLoading() || !pTarget->parentCell ||
        !pTarget->formID || (pTarget->formID >> 24) != 0)
        return view;

    auto& local = view.Local;
    auto& mods = m_world.GetModSystem();
    if (!mods.GetServerModId(pTarget->formID, local.Target) || mods.GetGameId(local.Target) != pTarget->formID)
        return view;
    const auto token = OwnershipSystem::FindUniqueActor(m_world, pTarget->formID);
    if (!token)
        return view;
    view.Actor = token->ServerId;
    view.Epoch = token->OwnershipEpoch;
    view.Block = LocalRange(pPlayer, pTarget);
    if (view.Block != Reason::None)
        return view;

    local.Running = true;
    local.Stage = pQuest->currentStage;
    local.Instance = pQuest->currentInstanceID;
    local.Completed = (pQuest->flags & Flags::Completed) != 0;
    local.Failed = (pQuest->flags & Flags::Failed) != 0;
    local.Repeatable = (pQuest->flags & Flags::AllowRepeatStages) != 0;
    local.Prerequisite = pQuest->IsStageReached(kKillObjective);
    local.KillDone = pQuest->IsStageReached(kAfterKill);
    local.TurnedIn = pQuest->IsStageReached(kTurnIn);
    local.Displayed = Check(pDisplayed)(pQuest, kKillObjective);
    local.ObjectiveDone = Check(pDone)(pQuest, kKillObjective);
    local.ObjectiveFailed = Check(pFailed)(pQuest, kKillObjective);
    local.Dead = dead(pTarget);
    local.Known = m_load == LoadGeneration() && pQuest->currentInstanceID == local.Instance &&
                  pQuest->currentStage == local.Stage && pQuest->GetAliasedRef(kTargetAlias) == pTarget;
    if (!local.Known)
        view.Block = Reason::Mismatch;
    else
        apQuest = pQuest;
    return view;
}

void QuestService::Send(const Session::Command& acCommand) noexcept
{
    if (!m_world.GetTransport().IsOnline() || acCommand.Action == Session::Task::None)
        return;
    RequestBounty request;
    if (acCommand.Packet(m_sequence, request))
        m_world.GetTransport().Send(request);
}

void QuestService::Cancel(Session::Mode aPolicy, bool aNewSave) noexcept
{
    m_session.Cancel(aPolicy, aNewSave, [this](const Session::Command& acCommand) { Send(acCommand); });
    m_nextUpdate = 0;
    m_observations.fill(Reason::NotReady);
}

void QuestService::OnDisconnected(const DisconnectedEvent& acEvent) noexcept
{
    if (!acEvent.WasOnline && !acEvent.ChangedSave)
        return;
    m_session.Disconnected(m_world.GetServerSettings().RecoverBounties && m_load && m_load == LoadGeneration());
    m_sequence = 0;
    m_nextUpdate = 0;
}

void QuestService::OnPartyLeft(const PartyLeftEvent&) noexcept
{
    Cancel(m_session.Policy, false);
}

void QuestService::OnBounty(const NotifyBounty& acMessage) noexcept
{
    if (!Enabled() || !m_load || m_load != LoadGeneration())
        return;
    Send(m_session.Receive(Now(), acMessage, m_world.GetPartyService().GetMembershipId()));
}

void QuestService::Apply(uint64_t aNow, const Session::Command& acCommand) noexcept
{
    TESQuest* pQuest{};
    Session::Observation fresh{};
    auto& functions = m_world.ctx().at<PapyrusService>();
    if (Enabled() && Ready() && NoLooseOverrides() && functions.Get("Quest", "SetCurrentStageID"))
        fresh = Observe(acCommand.Claim.Rule, pQuest);

    if (!pQuest || m_load != LoadGeneration() ||
        !m_session.TakeWrite(acCommand, fresh, m_world.GetPartyService().GetMembershipId(), m_world.GetServerSettings().ApplyBounties))
    {
        Send(m_session.SkipWrite(aNow, acCommand, fresh.Local));
        return;
    }

    // A stage can run an asynchronous fragment. There is no retry, even on a false return.
    // No packet supplies a stage, acceptance, reward or turn-in here.
    const bool immediate = pQuest->ScriptSetStage(kAfterKill);
    spdlog::info("[Gardner] BQ0{} objective correction attempted once. Immediate stage confirmation {}",
                 static_cast<unsigned>(acCommand.Claim.Rule), immediate);
}

void QuestService::OnUpdate(const UpdateEvent&) noexcept
{
    const uint64_t generation = LoadGeneration();
    if (generation != m_load)
    {
        Cancel(Session::Mode::Observe, true);
        m_load = generation;
        m_checkedScripts = m_noLooseOverrides = false;
    }
    if (!m_world.GetTransport().IsOnline() || m_session.Policy == Session::Mode::Off || !m_load)
        return;
    const uint64_t now = Now();
    if (now < m_nextUpdate)
        return;
    m_nextUpdate = now + 200;
    if (!Enabled())
    {
        if (m_session.Policy == Session::Mode::Allow ||
            std::any_of(m_session.Slots.begin(), m_session.Slots.end(), [](const auto& slot) {
                return slot.Journal.State != Session::Stage::Empty;
            }))
            Cancel(Session::Mode::Observe, false);
        return;
    }

    const uint64_t membership = m_world.GetPartyService().GetMembershipId();
    const bool ready = Ready();
    if (ready && !m_checkedScripts)
    {
        m_noLooseOverrides = NoLooseOverrides();
        m_checkedScripts = true;
    }
    for (size_t i = 0; i < kRules; ++i)
    {
        if (generation != LoadGeneration())
            return;
        const Bounty rule = static_cast<Bounty>(i + 1);
        const auto& slot = m_session.Slots[i];
        if (!membership && (slot.Journal.State == Session::Stage::Empty || slot.Journal.State == Session::Stage::Finished))
        {
            m_observations[i] = Reason::NoParty;
            continue;
        }

        Session::Observation view{};
        view.Block = ready ? Reason::Incompatible : Reason::Loading;
        TESQuest* pQuest{};
        if (ready && m_noLooseOverrides)
            view = Observe(rule, pQuest);
        if (generation != LoadGeneration())
            return;
        m_observations[i] = view.Block;
        if (view.Block == Reason::None && (!view.Local.Eligible() || view.Local.Dead))
            m_observations[i] = view.Local.Dead ? Reason::NotAlive : Reason::Incompatible;

        const auto command = m_session.Poll(now, rule, view, membership, m_world.GetServerSettings().ApplyBounties, NewKey);
        if (command.Action == Session::Task::Apply)
            Apply(now, command);
        else
            Send(command);
    }
}

namespace
{
const char* Description(Reason aReason) noexcept
{
    switch (aReason)
    {
    case Reason::None: return "ready";
    case Reason::Disabled: return "disabled";
    case Reason::Unreviewed: return "outside the reviewed records";
    case Reason::NoParty: return "join a party first";
    case Reason::NoCharacter: return "player unavailable";
    case Reason::NoTarget: return "waiting for a matching placed target";
    case Reason::Mismatch: return "target, owner or attempt changed";
    case Reason::NotAlive: return "target already dead";
    case Reason::TooFar: return "out of range";
    case Reason::WrongCell: return "different location";
    case Reason::Stale: return "waiting for fresh positions";
    case Reason::NoImpact: return "no recent direct party hit";
    case Reason::NoSpace: return "server at capacity";
    case Reason::NotEarned: return "no recoverable confirmation yet";
    case Reason::Loading: return "loading or unsupported profile";
    case Reason::Incompatible: return "local requirements do not match";
    case Reason::Natural: return "completed locally";
    case Reason::Observed: return "observed only";
    case Reason::Applied: return "local progress confirmed";
    case Reason::Unconfirmed: return "unconfirmed, no retry";
    case Reason::Superseded: return "replaced";
    case Reason::NotReady: return "no active objective";
    case Reason::Declined: return "declined, check local journal";
    default: return "unknown";
    }
}
}

void QuestService::Message(const std::string& acText) noexcept
{
    NotifyChatMessageBroadcast local;
    local.MessageType = kLocalChat;
    local.PlayerName = "Gardner (private)";
    local.ChatMessage = acText;
    m_world.GetDispatcher().trigger(local);
}

void QuestService::Status() noexcept
{
    using Stage = Session::Stage;
    if (!Enabled())
        return Message("Your journal is independent. The cooperative bounty pilot is off on this server.");
    if (m_session.Policy == Session::Mode::Off)
        return Message("Your journal is independent. Local observation is off. Use /coop observe to resume.");
    if (!s_reviewedRuntime)
        return Message("Your journal is independent. This runtime has no reviewed bounty rules.");
    if (!Ready() || !m_checkedScripts || !m_noLooseOverrides)
        return Message("No credit while loading or with an unreviewed profile. Check the plugin order and loose scripts.");

    const bool writing = m_session.Policy == Session::Mode::Allow && m_world.GetServerSettings().ApplyBounties;
    Message(writing ? "Bounty assistance enabled for this save. BQ01 stays observation only. Rewards and choices stay personal."
                    : "Observing bounties only. Your journal stays local. Use /coop for the available modes.");
    std::string details;
    for (size_t i = 0; i < kRules; ++i)
    {
        const auto& slot = m_session.Slots[i];
        const auto& journal = slot.Journal;
        const char* pText = Description(m_observations[i]);
        switch (journal.State)
        {
        case Stage::Watching: pText = slot.Accepted ? "watching" : (slot.Last == Reason::None ? "registering" : Description(slot.Last)); break;
        case Stage::Offered: pText = "waiting for local death"; break;
        case Stage::Witnessed: pText = slot.Last == Reason::None ? "awaiting confirmation" : Description(slot.Last); break;
        case Stage::Granted: pText = "waiting for local scripts"; break;
        case Stage::Applying: pText = "checking progress"; break;
        case Stage::Finished: pText = Description(journal.Outcome); break;
        default: break;
        }
        if (journal.Recovering)
            pText = "checking prior confirmation";
        details += fmt::format("{}BQ0{} {}", i ? " | " : "", i + 1, pText);
    }
    Message(details);
}

void QuestService::HandleCommand(std::string_view aCommand, uint64_t aLoad) noexcept
{
    if (aLoad != m_load || m_load != LoadGeneration())
        return Message("Save changed. Repeat this command after loading.");
    auto& transport = m_world.GetTransport();
    if (aCommand == "/map" || aCommand.starts_with("/map "))
    {
        if (aCommand != "/map on" && aCommand != "/map off" && aCommand != "/map pins" && aCommand != "/map players")
            return Message("Use /map on, /map pins, /map players or /map off.");
        const bool pins = aCommand == "/map on" || aCommand == "/map pins";
        const bool players = aCommand == "/map on" || aCommand == "/map players";
        if (!m_world.ctx().at<MapService>().Choose(pins, players))
            return Message(m_world.GetPartyService().GetPartyMembers().size() > 3 ? "The shared map works for up to three players."
                                                                                  : "Join a party and try the map command again.");
        return Message(pins ? (players ? "Sharing party pins and positions." : "Sharing party pins only.") :
                             (players ? "Sharing party positions only." : "Party map sharing off."));
    }
    if (aCommand == "/barter" || aCommand.starts_with("/barter "))
        return m_world.ctx().at<TradeService>().Command(aCommand.size() > 7 ? std::string(aCommand.substr(8)) : std::string{});
    if (aCommand == "/ride" || aCommand.starts_with("/ride "))
        return m_world.ctx().at<RideService>().Command(aCommand.size() > 5 ? aCommand.substr(6) : std::string_view{});
    if (aCommand == "/revive")
        return m_world.ctx().at<PlayerService>().RequestRescue();
    if (aCommand == "/invite" || aCommand == "/accept")
    {
        // The overlay can keep a disabled invite button across re-entry.
        // Never guess which person or party the user meant.
        if (!transport.IsOnline())
            return Message("Offline.");
        auto& party = m_world.GetPartyService();
        const auto& players = party.GetPlayers();
        if (aCommand == "/invite")
        {
            if (players.empty())
                return Message("Wait for the other player to connect.");
            if (players.size() != 1)
                return Message("Choose a player in the party menu.");
            if (party.IsInParty() && !party.IsLeader())
                return Message("Only your party leader can send an invite.");
            const auto id = players.begin()->first;
            const auto& members = party.GetPartyMembers();
            if (std::find(members.begin(), members.end(), id) != members.end())
                return Message("You are already in the same party.");
            if (!party.IsInParty())
                party.CreateParty();
            party.CreateInvite(id);
            return Message("Party invite requested. The other player can type /accept.");
        }
        const auto& invitations = party.GetInvitations();
        if (invitations.empty())
        {
            if (!party.AskForTheWayBack())
                Message("You already play in a party. Leave it first.");
            return;
        }
        if (invitations.size() != 1)
            return Message("Choose an invite in the party menu.");
        party.AcceptInvite(invitations.begin()->first);
        return;
    }
    if (aCommand == "/networkstats")
    {
        if (!transport.IsOnline())
            return Message("Offline.");
        const auto stats = transport.GetStatistics();
        const auto status = transport.GetConnectionStatus();
        return Message(fmt::format("Lab ping {} ms. Last sample received {} B and sent {} B.",
                                   status.m_nPing, stats.RecvBytes, stats.SentBytes));
    }
    if (aCommand == "/encounters")
        return Message(transport.IsOnline() ? m_world.GetCharacterService().EncounterStatus() : "Offline.");
    if (aCommand == "/syncstatus")
    {
        const auto& party = m_world.GetPartyService();
        uint32_t watches = 0;
        uint32_t pending = 0;
        for (const auto& slot : m_session.Slots)
        {
            if (slot.Journal.State == Session::Stage::Watching)
                ++watches;
            else if (slot.Journal.State != Session::Stage::Empty && slot.Journal.State != Session::Stage::Finished)
                ++pending;
        }
        return Message(fmt::format("{} | {} | {} watched | {} pending | {} local encounters | journal independent",
                                   transport.IsOnline() ? "Online" : "Offline",
                                   party.IsInParty() ? (party.IsLeader() ? "party leader" : "party member") : "no party", watches, pending,
                                   m_world.GetCharacterService().KeptLocal()));
    }
    if (aCommand == "/queststatus")
        return Status();

    Session::Mode mode{};
    if (aCommand == "/coop off")
        mode = Session::Mode::Off;
    else if (aCommand == "/coop observe")
        mode = Session::Mode::Observe;
    else if (aCommand == "/coop allow")
    {
        if (!Enabled() || !m_world.GetServerSettings().ApplyBounties)
            return Message("The server has not enabled local bounty correction.");
        if (!Ready() || !NoLooseOverrides())
            return Message("Cannot enable assistance until a reviewed save and profile finish loading.");
        mode = Session::Mode::Allow;
    }
    else
        return Message("Use /coop observe, /coop allow or /coop off. Changing modes cancels pending credit. Loading resets to observe.");

    if (mode != m_session.Policy)
        Cancel(mode, false);
    Status();
}
