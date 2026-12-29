#include <BuildInfo.h>
#include <TiltedOnlinePCH.h>
#include <Services/PlaytestService.h>
#include <Services/CharacterService.h>
#include <Services/DiscoveryService.h>
#include <Services/InventoryService.h>
#include <Services/ObjectService.h>
#include <Services/PapyrusService.h>
#include <Services/PartyService.h>
#include <Services/PassageService.h>
#include <Services/StepService.h>
#include <Services/StoryService.h>
#include <Services/TransportService.h>
#include <World.h>
#include <Components.h>
#include <Games/TES.h>
#include <Games/ActorExtension.h>
#include <Forms/TESPackage.h>
#include <Forms/TESQuest.h>
#include <Forms/TESWeather.h>
#include <Interface/UI.h>
#include <Sky/Sky.h>
#include <AI/AIProcess.h>
#include <Forms/ActorValueInfo.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Forms/TESNPC.h>
#include <PlayerCharacter.h>
#include <Gardner/GeneratedLootIds.h>
#include <Gardner/OwnersThings.h>
#include <Gardner/Ways.h>
#include <Gardner/Weather.h>

namespace
{
using Gardner::Playtest::Quote;

// Counts only. Keep other players out of the nearby NPC list and never
// serialize a player label, character reference or player identifier here.
struct GuestModels
{
    uint32_t Announced{}, Bound{}, Loaded{};
};

GuestModels CountGuestModels(World& aWorld) noexcept
{
    GuestModels result;
    for (const auto entity : aWorld.view<RemoteComponent, PlayerComponent>())
    {
        ++result.Announced;
        const auto* form = aWorld.try_get<FormIdComponent>(entity);
        if (!form)
            continue;
        ++result.Bound;
        auto* actor = Cast<Actor>(TESForm::GetById(form->Id));
        if (actor && actor->GetExtension()->IsRemotePlayer() && !actor->IsDeleted() && !actor->IsDisabled() &&
            !actor->IsStillLoading() && actor->GetNiNode())
            ++result.Loaded;
    }
    return result;
}

std::string NumberOrNull(float aValue) noexcept
{
    return std::isfinite(aValue) ? fmt::format("{:.2f}", aValue) : "null";
}

std::string NotePosition(const NiPoint3& aPos) noexcept
{
    return fmt::format("[{},{},{}]", NumberOrNull(aPos.x), NumberOrNull(aPos.y), NumberOrNull(aPos.z));
}

// Display names only from static game records, never a player or a replica.
std::string NoteLabel(const TESForm* apForm) noexcept
{
    if (!apForm || apForm->IsTemporary() || apForm->formID == 7 || apForm->formID == 0x14)
        return "null";
    const char* pName = apForm->GetName();
    if (!pName || !*pName)
        return "null";
    const size_t n = strnlen_s(pName, 129);
    if (n > 128 || !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, pName, static_cast<int>(n), nullptr, 0) ||
        Gardner::Playtest::PrivateCode({pName, n}))
        return "null";
    return Quote({pName, n});
}

// The words for everything that is so. Whatever is not does not take up room in the note.
std::string Marks(const std::initializer_list<std::pair<const char*, bool>> acMarks) noexcept
{
    std::string text = "[";
    for (const auto& [pWord, is] : acMarks)
        if (is)
            text += (text.size() > 1 ? "," : "") + Quote(pWord);
    return text + "]";
}

// Several things only show when somebody knows which menus were open.
std::string OpenMenus() noexcept
{
    constexpr const char* kNames[]{"Dialogue Menu", "BarterMenu", "ContainerMenu", "InventoryMenu", "MagicMenu", "FavoritesMenu", "GiftMenu", "Training Menu",
        "MapMenu", "Journal Menu", "TweenMenu", "StatsMenu", "MessageBoxMenu", "Book Menu", "Crafting Menu", "Lockpicking Menu", "Sleep/Wait Menu", "Console"};
    auto* pUI = UI::Get();
    std::string text = "[";
    for (const char* pName : kNames)
        if (pUI && pUI->GetMenuOpen(BSFixedString(pName)))
            text += (text.size() > 1 ? "," : "") + Quote(pName);
    return text + "]";
}

struct NearbyNote
{
    uint32_t Ref;
    entt::entity Entity;
    float Distance;
};

template<size_t N>
struct NoteList
{
    std::array<NearbyNote, N> Items{};
    size_t Count{};
    void Add(uint32_t aRef, entt::entity aEntity, float aDistance) noexcept
    {
        size_t pos = 0;
        while (pos < Count && Items[pos].Distance <= aDistance)
            ++pos;
        if (pos == N)
            return;
        for (size_t i = 0; i < Count; ++i)
            if (Items[i].Ref == aRef)
                return;
        if (Count < N)
            ++Count;
        for (size_t i = Count - 1; i > pos; --i)
            Items[i] = Items[i - 1];
        Items[pos] = {aRef, aEntity, aDistance};
    }
};

bool NoteLocationSafe(std::wstring& aFolder) noexcept
{
    // Match the launcher's private host profile. Never fall back to the current
    // directory or to a regular Windows user's home.
    constexpr wchar_t suffix[] = L"\\Profiles\\GardnerEdition\\Alpha";
    constexpr size_t suffixLength = _countof(suffix) - 1;
    wchar_t profile[MAX_PATH]{}, full[MAX_PATH]{};
    const DWORD length = GetEnvironmentVariableW(L"USERPROFILE", profile, MAX_PATH);
    if (length <= suffixLength + 2 || length > 165 || profile[1] != L':' || profile[2] != L'\\' ||
        GetFullPathNameW(profile, MAX_PATH, full, nullptr) != length || _wcsicmp(full, profile) ||
        _wcsicmp(profile + length - suffixLength, suffix))
        return false;

    aFolder.assign(profile, length - suffixLength);
    for (const auto* part : {L"", L"\\Diagnostics", L"\\Alpha"})
    {
        aFolder += part;
        const DWORD info = GetFileAttributesW(aFolder.c_str());
        if (info == INVALID_FILE_ATTRIBUTES || !(info & FILE_ATTRIBUTE_DIRECTORY) || info & FILE_ATTRIBUTE_REPARSE_POINT)
            return false;
    }
    return true;
}
}

bool PlaytestService::Append(std::string aRecord) noexcept
{
    // No open-by-name on a previous session. Hold a private, create-new
    // handle for the lifetime of this host process. No overwrite on failure.
    if (m_failed)
        return false;
    std::wstring path;
    if (m_file == INVALID_HANDLE_VALUE && NoteLocationSafe(path) &&
        Gardner::Playtest::Allowed(Gardner::SelectedSession().Mode, false, m_stem))
    {
        path += L"\\" + std::wstring(m_stem.begin(), m_stem.end()) + L".notes.jsonl";
        m_file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW,
                             FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    }
    aRecord += '\n';
    DWORD written{};
    if (m_file == INVALID_HANDLE_VALUE || aRecord.size() > 65536 ||
        !WriteFile(m_file, aRecord.data(), static_cast<DWORD>(aRecord.size()), &written, nullptr) ||
        written != aRecord.size() || !FlushFileBuffers(m_file))
    {
        m_failed = true;
        spdlog::warn("Playtest file unavailable. No further notes this session.");
        return false;
    }
    return true;
}

bool PlaytestService::Snapshot(const Prompt& acPrompt) noexcept
{
    auto* player = PlayerCharacter::Get();
    if (!player || !player->parentCell || !Gardner::g_boundary.Current(acPrompt.Session))
        return false;
    auto* cell = player->parentCell;
    auto* space = player->GetWorldSpace();
    auto& transport = m_world.GetTransport();
    const bool online = transport.IsOnline();
    const auto& t = acPrompt.Time;
    const auto stamp = fmt::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}.{:03}Z",
                                  t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    std::string report = fmt::format(R"({{"type":"snapshot","id":{},"utc":"{}","build":"{}","online":{},"ping":{},)",
        acPrompt.Id, stamp, BUILD_COMMIT, online, online ? transport.GetConnectionStatus().m_nPing : -1);
    report += fmt::format(R"("cell":"{:08X}","world":"{:08X}","location":{},"position":{},"hp":{},)",
        cell->formID, space ? space->formID : 0u, NoteLabel(player->locationForm), NotePosition(player->position),
        NumberOrNull(player->GetActorValue(ActorValueInfo::kHealth)));
    // How far this player's own quests are. Whether a partner's step should have counted here depends on it.
    const auto& party = m_world.GetPartyService();
    report += fmt::format(R"("party":{},"leads":{},"quests":[)", party.IsInParty() ? party.GetPartyMembers().size() : 0, party.IsLeader());
    const auto quests = m_world.ctx().at<StepService>().Current();
    for (size_t i = 0; i < quests.size() && i < 32; ++i)
        report += fmt::format(R"({}{{"quest":"{:08X}","stage":{}}})", i ? "," : "", quests[i].first, quests[i].second);
    // What others have told and this game still weighs, and what this player is asked about
    const auto& steps = m_world.ctx().at<StepService>();
    const auto waiting = steps.Waiting();
    report += fmt::format(R"(],"stepsOff":{},"stepsFromAfar":{},"asked":{},"stepsWaiting":[)", steps.IsOff(), steps.IsAnywhere(), steps.Asks());
    for (size_t i = 0; i < waiting.size() && i < 32; ++i)
        report += fmt::format(R"({}{{"quest":"{:08X}","stage":{}}})", i ? "," : "", waiting[i].first, waiting[i].second);
    // Who wants something from this player, and whom they have talked to within a minute
    report += "],\"holds\":[";
    const auto troubles = player->GetTroubles();
    for (size_t i = 0; i < troubles.size(); ++i)
        report += fmt::format(R"({}{{"hold":"{:08X}","hostile":{},"fine":{}}})", i ? "," : "", troubles[i].Hold, troubles[i].Hostile, troubles[i].Fine);
    const auto& people = m_world.GetCharacterService();
    report += fmt::format(R"(],"spokeWith":"{:08X}","keptApart":{},"hiddenDoubles":{},"switchedOff":{},)",
        m_world.GetStoryService().SpokeWith(m_world.GetTick(), 60000), people.KeptLocal(), people.Hidden(), people.SwitchedOffNow());
    // The menus over the world, the sky and whether this land has such a weather, and what kind of place it is
    const auto* sky = Sky::Get();
    const auto* weather = sky ? sky->GetWeather() : nullptr;
    const auto lands = space ? Gardner::WeathersOf(space->formID, player->position.x, player->position.y) : std::span<const uint32_t>{};
    report += fmt::format(R"("menus":{},"pauses":{},"weather":"{:08X}","weatherOfLand":{},"cellFlags":"{:X}",)", OpenMenus(), UI::Get() ? UI::Get()->numPausesGame : 0,
        weather ? weather->formID : 0u, lands.empty() || !weather ? "null" : Gardner::Among(lands, weather->formID) ? "true" : "false", cell->cellFlags);
    // The last thing that this player has dropped. Its visible part can come apart from it.
    if (const auto& drop = m_world.ctx().at<InventoryService>().LatestDrop(); drop.Reference)
    {
        auto* thing = TESObjectREFR::GetByHandle(drop.Handle);
        const bool there = thing && thing->formID == drop.Reference;
        const auto* model = there ? thing->GetNiNode() : nullptr;
        report += fmt::format(R"("drop":{{"base":"{:08X}","agoMs":{},"found":{},"off":{},"deleted":{},"loading":{},"pos":{},"modelPos":{}}},)", drop.Base,
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - drop.Created).count(), there, there && thing->IsDisabled(),
            there && thing->IsDeleted(), there && thing->IsStillLoading(), there ? NotePosition(thing->position) : "null",
            model ? NotePosition(model->worldTranslate) : "null");
    }

    // Bound expensive lookups to the nearest loaded subjects. Never populate
    // an unopened container or call an operation that can change an actor.
    NoteList<24> actors;
    NoteList<8> chests;
    const auto consider = [&](TESObjectREFR* ref, entt::entity entity)
    {
        if (!ref || ref == player || !ref->parentCell || !ref->baseForm || ref->IsDeleted() || ref->IsDisabled() ||
            ref->IsStillLoading() || !ref->parentCell->IsAttached() ||
            (ref->parentCell != cell && (!space || ref->parentCell->worldspace != space)))
            return;
        const float distance = glm::distance(glm::vec3(ref->position), glm::vec3(player->position));
        if (!std::isfinite(distance) || distance > 3072.f)
            return;
        if (ref->baseForm->formType == FormType::Container && entity != entt::null &&
            Gardner::LootIds::TreasureChest(ref->baseForm->formID) && m_world.all_of<ObjectComponent>(entity))
            chests.Add(ref->formID, entity, distance);
        if (ref->baseForm->formType == FormType::Npc && ref->GetNiNode())
        {
            auto* actor = Cast<Actor>(ref);
            if (actor && !actor->GetExtension()->IsPlayer())
                actors.Add(ref->formID, entity, distance);
        }
    };
    const auto view = m_world.view<FormIdComponent>(entt::exclude<PlayerComponent>);
    for (auto entity : view)
    {
        const auto ref = view.get<FormIdComponent>(entity).Id;
        if (ref && ref != 0x14)
            consider(Cast<TESObjectREFR>(TESForm::GetById(ref)), entity);
    }
    // Also sample locally visible unassigned opponents (e.g. a missing wave).
    if (auto* processes = ProcessLists::Get())
    {
        const auto& handles = processes->highActorHandleArray;
        for (uint32_t i = 0; handles.data && i < handles.length && i < 512; ++i)
            consider(TESObjectREFR::GetByHandle(handles[i]), entt::null);
    }
    const auto& vm = m_world.ctx().at<PapyrusService>();
    const bool canReview = vm.Get("Actor", "IsInCombat") && vm.Get("Actor", "GetCombatTarget");
    report += R"("actors":[)";
    bool comma = false;
    // A record that is too long would be the last one of the evening, see Append.
    for (size_t i = 0; i < actors.Count && report.size() < 48000; ++i)
    {
        const auto& item = actors.Items[i];
        auto* actor = Cast<Actor>(TESForm::GetById(item.Ref));
        if (!actor || actor->formID != item.Ref || actor->IsDeleted() || actor->IsDisabled() ||
            actor->IsStillLoading() || !actor->GetNiNode() || !actor->baseForm || actor->GetExtension()->IsPlayer())
            continue;
        const bool linked = item.Entity != entt::null && m_world.valid(item.Entity);
        const auto* local = linked ? m_world.try_get<LocalComponent>(item.Entity) : nullptr;
        const auto* remote = linked ? m_world.try_get<RemoteComponent>(item.Entity) : nullptr;
        const auto* motion = linked ? m_world.try_get<InterpolationComponent>(item.Entity) : nullptr;
        const auto* anim = linked ? m_world.try_get<RemoteAnimationComponent>(item.Entity) : nullptr;
        const auto* binding = linked ? m_world.try_get<FormIdComponent>(item.Entity) : nullptr;
        const bool dead = actor->IsDead();
        const bool fighting = canReview && !dead && actor->IsInCombat();
        const auto* target = fighting ? actor->GetCombatTarget() : nullptr;
        const auto* pick = actor->GetLeveledPick();
        if (comma)
            report += ',';
        comma = true;
        report += fmt::format(R"({{"ref":"{:08X}","base":"{:08X}","name":{},"distance":{:.0f},"pos":{},)",
            item.Ref, actor->baseForm->formID, NoteLabel(pick ? static_cast<const TESForm*>(pick) : actor->baseForm),
            item.Distance, NotePosition(actor->position));
        report += fmt::format(R"("owner":"{}","server":{},"epoch":{},"hp":{},"dead":{},"down":{},"essential":{},)",
            local ? "host" : remote ? "remote" : "unassigned", local ? local->Id : remote ? remote->Id : 0u,
            local ? local->OwnershipEpoch : remote ? remote->OwnershipEpoch : 0u,
            NumberOrNull(actor->GetActorValue(ActorValueInfo::kHealth)), dead, actor->actorState.IsBleedingOut(), actor->IsEssential());
        report += fmt::format(R"("combat":{},"target":"{:08X}","drawn":{},"speed":{},"action":{},"queue":{},)",
            canReview ? (fighting ? "true" : "false") : "null", target ? target->formID : 0u,
            actor->actorState.IsWeaponDrawn(), dead ? "null" : NumberOrNull(actor->GetSpeed()),
            local ? local->CurrentAction.ActionId : anim ? anim->LastRanAction.ActionId : 0u,
            anim ? anim->TimePoints.size() : 0u);
        // Whom a double stands for, whether this save goes on with its own one, and how much it needs them
        const auto& characters = m_world.GetCharacterService();
        report += fmt::format(R"("standsFor":"{:08X}","own":{},"need":{},)", linked ? characters.StandsFor(item.Entity) : 0u,
            characters.IsLocalOnly(item.Ref), binding ? static_cast<uint32_t>(binding->Want.Kind) : 0u);
        report += fmt::format(R"("strideHeld":{},"remoteDown":{},"standingConfirmed":{},"sharedLoot":{},)",
            motion && motion->Stride.Held, online && remote && remote->Posture.Holding(remote->OwnershipEpoch, m_world.GetTick()),
            remote && remote->Posture.Confirmed && remote->Posture.Epoch == remote->OwnershipEpoch, binding && binding->SharedInventory);
        // What the mod thinks of them
        const auto* extension = actor->GetExtension();
        const auto* things = linked ? m_world.try_get<Gardner::OwnersThings>(item.Entity) : nullptr;
        report += fmt::format(R"("marks":{},)", Marks({{"private", extension->IsPrivate()}, {"heldBack", extension->IsHeldBack()}, {"standIn", extension->IsStandIn()}, {"beside", extension->IsBeside()},
            {"replica", extension->IsReplica()}, {"lent", extension->IsLent()}, {"ofStory", extension->IsOfStory()}, {"keepsLook", extension->KeepsLook()},
            {"theirSoldier", extension->IsTheirSoldier()}, {"stocked", extension->IsStocked()}, {"changesBody", characters.ChangesBody(actor->formID)},
            {"rebuilding", extension->Reconciliation != ActorExtension::ReconciliationStage::None}, {"apart", binding && binding->Apart},
            {"waits", binding && binding->Waits}, {"waited", binding && binding->Waited}, {"awaitingReady", binding && binding->AwaitingReady},
            {"touched", binding && binding->Touched}, {"spoils", binding && binding->Spoils}, {"role", actor->extraData.Contains(ExtraDataType::AliasInstanceArray)},
            {"asleepCopy", anim && anim->Lair.Sleeps}, {"extrapolating", motion && motion->IsExtrapolating}, {"halted", motion && motion->Halt.Halted},
            {"lootOpen", things && things->Open}, {"lootSettled", things && things->Settled}}));
        // What they are doing here: the errand, the scene, whether they rest, and what the engine keeps refusing
        const auto* scene = actor->GetCurrentScene();
        const auto* package = actor->currentProcess ? actor->currentProcess->package : nullptr;
        report += fmt::format(R"("package":"{:08X}","scene":"{:08X}","phase":{},"rest":{},"tried":{},"repeats":{},)", package ? package->formID : 0u,
            scene && scene->isPlaying ? scene->formID : 0u, scene && scene->isPlaying ? static_cast<int32_t>(scene->currentPhaseIndex) : -1,
            Gardner::Lair::Rest(actor->actorState.flags1), extension->Attempts.Tried, extension->Attempts.Repeats);
        // How old the newest word from the owner's game is, and how far away it puts them
        const auto* newest = motion && !motion->TimePoints.empty() ? &motion->TimePoints.back() : nullptr;
        const uint64_t tick = m_world.GetTick();
        report += fmt::format(R"("heardMsAgo":{},"offBy":{},"struckMsAgo":{},"apartFrom":{})", newest ? static_cast<int64_t>(tick - newest->Tick) : -1,
            newest ? NumberOrNull(glm::distance(newest->Position, glm::vec3(actor->position))) : "null",
            binding && binding->StruckAt ? static_cast<int64_t>(tick - binding->StruckAt) : -1, binding ? binding->ApartFrom : 0u);
        // Guards and other attackers: whether this game knows of a reason to hunt somebody, since when a copy hunts this player without
        // an answer, whether its owner's one has drawn, and how many of its owner's moves this body did not take
        report += fmt::format(R"(,"hunts":{},"collects":{},"huntsMs":{},"ownerDrawn":{},"drawTries":{},"refused":{},"armedMsAgo":{})", binding && binding->Hunts,
            binding && binding->Collects, remote && remote->Leftover.HuntsSince ? static_cast<int64_t>(tick - remote->Leftover.HuntsSince) : -1,
            remote ? (remote->WeaponDrawn ? "true" : "false") : "null", remote ? remote->Watch.Draws : 0, anim ? anim->Refused : 0u,
            binding && binding->ArmedAt ? static_cast<int64_t>(tick - binding->ArmedAt) : -1);
        // Two notes with the same server number and other counts show at once that two players find different things in one body.
        if (dead)
            report += fmt::format(R"(,"pieces":{})", Gardner::Pieces(actor->GetInventory()));
        if (things)
            report += fmt::format(R"(,"loot":{{"known":{},"stacks":{},"pieces":{},"tries":{},"why":{}}})", !things->Content.LocalOnly, things->Content.Entries.size(),
                Gardner::Pieces(things->Content), things->Tries, things->Settled ? "null" : Quote(things->Why));
        report += '}';
    }
    report += R"(],"chests":[)";
    comma = false;
    for (size_t i = 0; i < chests.Count; ++i)
    {
        const auto& item = chests.Items[i];
        if (!m_world.valid(item.Entity) || !m_world.all_of<FormIdComponent, ObjectComponent>(item.Entity))
            continue;
        const auto& form = m_world.get<FormIdComponent>(item.Entity);
        const auto* link = m_world.try_get<LinkedTreasure>(item.Entity);
        if (comma)
            report += ',';
        comma = true;
        const auto* chest = Cast<TESObjectREFR>(TESForm::GetById(item.Ref));
        report += fmt::format(R"({{"ref":"{:08X}","base":"{:08X}","server":{},"distance":{:.0f},"shared":{},"waiting":{},"linkedStacks":{},"ownStacks":{},"marks":{}}})",
            item.Ref, chest && chest->baseForm ? chest->baseForm->formID : 0u, m_world.get<ObjectComponent>(item.Entity).Id, item.Distance, form.SharedInventory,
            m_world.all_of<WaitingForTreasure>(item.Entity), link ? static_cast<int>(link->Ordinary.Entries.size()) : -1, link ? static_cast<int>(link->Own.size()) : -1,
            Marks({{"checked", form.CheckedGeneratedLoot}, {"compared", form.Compared}, {"touched", form.Touched}}));
    }
    // Gates, bridges, blades and pillars around this player. State 0 means that the script says nothing, and then nobody can share it.
    report += fmt::format(R"(],"moversOff":{},"ways":[)", !DiscoveryService::UsesDefaultModlist());
    size_t ways = 0;
    const auto addWay = [&](uint32_t aThing, uint8_t aScript)
    {
        auto* thing = ways < 24 ? Cast<TESObjectREFR>(TESForm::GetById(aThing)) : nullptr;
        if (!thing || !thing->parentCell || !thing->parentCell->IsAttached() || thing->IsDeleted() || thing->IsStillLoading() ||
            (thing->parentCell != cell && (!space || thing->parentCell->worldspace != space)))
            return;
        const float distance = glm::distance(glm::vec3(thing->position), glm::vec3(player->position));
        if (!std::isfinite(distance) || distance > 3072.f)
            return;
        const char* why = nullptr;
        const int state = aScript ? ObjectService::LookAtGate(thing, aScript, &why) : thing->GetOpenState();
        report += fmt::format(R"({}{{"ref":"{:08X}","state":{},"why":{},"wanted":{},"quest":{},"off":{},"distance":{:.0f}}})", ways++ ? "," : "", aThing, state,
            why ? Quote(why) : "null", m_world.ctx().at<PassageService>().Wants(aThing),
            thing->extraData.HasQuestObjectAlias() || thing->extraData.Contains(ExtraDataType::AliasInstanceArray), thing->IsDisabled(), distance);
    };
    // A gate with two levers is in the list twice.
    for (uint32_t last = 0; const auto& passage : Gardner::Passages())
        if (std::exchange(last, passage.Thing) != passage.Thing)
            addWay(passage.Thing, passage.Gate);
    for (const auto& picture : Gardner::Pictures)
        addWay(picture.Thing, picture.Gate);
    report += R"(],"recent":[)";
    comma = false;
    m_recent.Visit(acPrompt.Session, acPrompt.Tick, [&](const Gardner::Playtest::Recent::Event& e)
    {
        if (comma)
            report += ',';
        comma = true;
        report += fmt::format(R"({{"msAgo":{},"kind":"{}","subject":{},"epoch":{},"related":{},"value":{}}})",
            acPrompt.Tick - e.At, e.Kind, e.Server, e.Epoch, e.Related, NumberOrNull(e.Value));
    });
    report += "]}";
    if (!Gardner::g_boundary.Current(acPrompt.Session) || !Append(std::move(report)))
        return false;
    spdlog::info("Gardner playtest snapshot {}", acPrompt.Id);
    const auto guests = CountGuestModels(m_world);
    spdlog::info("Guest models at snapshot {} announced {} bound {} loaded {}", acPrompt.Id, guests.Announced, guests.Bound, guests.Loaded);
    return true;
}
