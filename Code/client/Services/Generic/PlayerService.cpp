#include <Services/PlayerService.h>
#include <Services/CharacterService.h>
#include <Services/DiscoveryService.h>
#include <Services/InventoryService.h>
#include <Services/PartyDropService.h>
#include <Services/HomeService.h>
#include <Services/PapyrusService.h>
#include <Services/PlaytestService.h>
#include <Services/QuestService.h>
#include <Services/TradeService.h>
#include <Systems/OwnershipSystem.h>
#include <ExtraData/ExtraCount.h>
#include <Components/TESContainer.h>
#include <BSGraphics/BSGraphicsRenderer.h>
#include <Games/Skyrim/Interface/UI.h>
#include <Gardner/Furniture.h>
#include <Messages/RequestRescue.h>
#include <Messages/NotifyRescue.h>

#include <Gardner/PlainBag.h>
#include <World.h>

#include <Events/UpdateEvent.h>
#include <Events/ConnectedEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/GridCellChangeEvent.h>
#include <Events/CellChangeEvent.h>
#include <Events/PlayerDialogueEvent.h>
#include <Events/PlayerLevelEvent.h>
#include <Events/BeastFormChangeEvent.h>

#include <Messages/PlayerRespawnRequest.h>
#include <Messages/NotifyPlayerRespawn.h>
#include <Messages/ShiftGridCellRequest.h>
#include <Messages/EnterExteriorCellRequest.h>
#include <Messages/EnterInteriorCellRequest.h>
#include <Messages/PlayerDialogueRequest.h>
#include <Messages/PlayerLevelRequest.h>

#include <Structs/ServerSettings.h>

#include <PlayerCharacter.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Forms/TESGlobal.h>
#include <Forms/TESQuest.h>
#include <Games/Overrides.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <AI/AIProcess.h>
#include <AI/Movement/PlayerControls.h>
#include <EquipManager.h>
#include <Forms/TESRace.h>
#include <Forms/TESNPC.h>
#include <Gardner/SessionBoundary.h>

PlayerService::PlayerService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_dispatcher(aDispatcher)
    , m_transport(aTransport)
{
    m_rescueConnection = m_dispatcher.sink<NotifyRescue>().connect<&PlayerService::OnRescue>(this);
    m_updateConnection = m_dispatcher.sink<UpdateEvent>().connect<&PlayerService::OnUpdate>(this);
    m_connectedConnection = m_dispatcher.sink<ConnectedEvent>().connect<&PlayerService::OnConnected>(this);
    m_disconnectedConnection = m_dispatcher.sink<DisconnectedEvent>().connect<&PlayerService::OnDisconnected>(this);
    m_settingsConnection = m_dispatcher.sink<ServerSettings>().connect<&PlayerService::OnServerSettingsReceived>(this);
    m_notifyRespawnConnection = m_dispatcher.sink<NotifyPlayerRespawn>().connect<&PlayerService::OnNotifyPlayerRespawn>(this);
    m_gridCellChangeConnection = m_dispatcher.sink<GridCellChangeEvent>().connect<&PlayerService::OnGridCellChangeEvent>(this);
    m_cellChangeConnection = m_dispatcher.sink<CellChangeEvent>().connect<&PlayerService::OnCellChangeEvent>(this);
    m_playerDialogueConnection = m_dispatcher.sink<PlayerDialogueEvent>().connect<&PlayerService::OnPlayerDialogueEvent>(this);
    m_playerLevelConnection = m_dispatcher.sink<PlayerLevelEvent>().connect<&PlayerService::OnPlayerLevelEvent>(this);
}

namespace
{
Gardner::DeathMarks ReadDeathMarks(const PlayerCharacter* apPlayer) noexcept
{
    const auto* pBase = Cast<TESNPC>(apPlayer->baseForm);
    return {apPlayer->IsEssential(), pBase && pBase->actorData.IsEssential(), apPlayer->GetNoBleedoutRecovery()};
}
}

void PlayerService::OnUpdate(const UpdateEvent&) noexcept
{
    RepairEncounters();
    RepairMortality();
    if (!m_transport.IsOnline() || !PlayerCharacter::Get() || !PlayerCharacter::Get()->parentCell)
        return;
    SettleWorld();
    PlayerCharacter::Get()->NoteHostility();
    // A hold can stay hostile after its gold is gone, and the save keeps that. It can also happen during a session,
    // so look again wherever this player arrives.
    if (const uint32_t cell = PlayerCharacter::Get()->parentCell->formID; cell != m_hostilityCell)
    {
        m_hostilityCell = cell;
        PlayerCharacter::Get()->EndLeftoverHostility();
    }
    UpdateRescue();
    RunRespawnUpdates();
    RunPostDeathUpdates();
    RunDifficultyUpdates();
    RunLevelUpdates();
    RunBeastFormDetection();
}

void PlayerService::OnConnected(const ConnectedEvent& acEvent) noexcept
{
    if (auto* pKillMove = Cast<TESGlobal>(TESForm::GetById(0x100F19)))
    {
        m_previousKillMove = pKillMove->f;
        pKillMove->f = 0.f;
    }

    if (auto* pWorldEncounters = Cast<TESGlobal>(TESForm::GetById(0xB8EC1)))
    {
        // Off can only be left over from a save made during an earlier session. Giving that back would keep it off.
        m_previousWorldEncounters = pWorldEncounters->f == 0.f ? 1.f : pWorldEncounters->f;
        pWorldEncounters->f = 0.f;
    }
    m_ownEncounters.reset();
    m_nextWorldCheck = 0;
}

// Two settings of the game depend on who shares this player's world and who of them is around, and that can change at any time.
void PlayerService::SettleWorld() noexcept
{
    // Whoever has walked away from the others for this long is on their own until somebody comes near again.
    constexpr uint64_t cApart = 20000;
    const auto now = m_world.GetTick();
    if (now < m_nextWorldCheck)
        return;
    m_nextWorldCheck = now + 1000;
    const auto& settings = m_world.GetServerSettings();
    const auto& party = m_world.GetPartyService();
    const bool alone = settings.SeparateWorlds && (!party.IsInParty() || party.GetPartyMembers().size() < 2);

    // Nobody is seen during a loading screen, and the game looks for encounters right behind it.
    const auto* pUI = UI::Get();
    const bool blind = alone || !settings.SeparateWorlds || !pUI || pUI->GetMenuOpen(BSFixedString("Loading Menu"));
    bool beside = blind, led = blind || party.IsLeader();
    for (const auto entity : m_world.view<PlayerComponent>())
    {
        const auto id = m_world.get<PlayerComponent>(entity).Id;
        if (!party.IsMember(id) || id == m_transport.GetLocalPlayerId())
            continue;
        beside = true;
        led |= id == party.GetLeaderPlayerId() || id < m_transport.GetLocalPlayerId();
    }
    if (beside)
        m_lastBeside = now;
    if (led)
        m_lastLed = now;

    // Several players in one place set off every greeting several times. Somebody on their own hears them as usual.
    const bool mute = !settings.GreetingsEnabled && !alone && now - m_lastBeside < cApart;
    if (auto* pDistance = Settings::GetGreetDistance(); pDistance && mute != m_greetingsMuted)
    {
        if (mute)
        {
            m_previousGreeting = *pDistance;
            *pDistance = 0.f;
        }
        else if (m_previousGreeting && *pDistance == 0.f)
            *pDistance = *m_previousGreeting;
        m_greetingsMuted = mute;
    }

    // Skyrim lets somebody nearby take what the player drops, to keep it or to bring it back. Beside a friend it is meant for
    // the friend. After each of these events the game itself moves the time before which there is no other one. An hour of the
    // game runs out by itself once nobody is around any more, also in a save.
    if (!alone && now - m_lastBeside < cApart)
    {
        auto* pNext = Cast<TESGlobal>(TESForm::GetById(0x35D6B));
        const auto* pDays = Cast<TESGlobal>(TESForm::GetById(0x39));
        if (pNext && pDays && pNext->f < pDays->f + 1.f / 24.f)
            pNext->f = pDays->f + 1.f / 24.f;
    }

    // Travellers, wild dragons and other random encounters start in one game wherever players of one world are together, and
    // are shown to the others from there. The leader's game goes first, then whoever came to the server first. The game itself
    // turns them off for the length of a carriage ride, which has to stay possible.
    const bool own = alone || party.IsLeader() || now - m_lastLed >= cApart;
    if (auto* pEncounters = Cast<TESGlobal>(TESForm::GetById(0xB8EC1)); pEncounters && (own != m_ownEncounters || !own))
    {
        pEncounters->f = own ? 1.f : 0.f;
        m_ownEncounters = own;
    }
}

// A save made during a session keeps the switch the way it was then, and nothing in the game ever turns it on again.
// Such a character would never meet anybody on the road any more, not even when played alone without a server.
void PlayerService::RepairEncounters() noexcept
{
    const auto load = QuestService::LoadGeneration();
    auto* pPlayer = PlayerCharacter::Get();
    if (load == m_repairedLoad || m_transport.IsConnected() || !pPlayer || !pPlayer->parentCell)
        return;
    m_repairedLoad = load;
    if (auto* pEncounters = Cast<TESGlobal>(TESForm::GetById(0xB8EC1)); pEncounters && pEncounters->f == 0.f)
    {
        pEncounters->f = 1.f;
        spdlog::info("Turned random encounters back on after loading a save from a session");
    }
}

// A save made during a session also keeps what the death system did to its player. Played alone they would kneel down
// once and never get up or die again.
void PlayerService::RepairMortality() noexcept
{
    auto* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell)
        return;
    const bool down = pPlayer->actorState.IsBleedingOut();
    if (m_isDeathSystemEnabled)
    {
        // A quest that lets go of its player may take the shared mark with it. The next defeat would be a real death.
        if (!pPlayer->IsEssential())
            pPlayer->SetEssentialEx(true);
        HelpUp(down && m_respawn.Handled());
        return;
    }
    if (const auto load = QuestService::LoadGeneration(); load != m_mortalLoad)
    {
        const auto marks = ReadDeathMarks(pPlayer);
        m_mortalLoad = load;
        m_originalEssential = m_originalBaseEssential = false;
        m_essentialLeft = marks.FromSession(DiscoveryService::UsesDefaultModlist());
        if (m_essentialLeft)
        {
            pPlayer->SetNoBleedoutRecovery(false);
            spdlog::info("Ended what a session left on this player, reference {} record {} no recovery {}", marks.Reference, marks.Record,
                         marks.NoRecovery);
        }
    }
    // Skyrim itself may take minutes to get them up, or never do it. A quest that still has them heals them for that.
    HelpUp(down && m_essentialLeft && !pPlayer->GetProtectingQuest());
    // Whoever still lies on the ground would die without the other two.
    if (!m_essentialLeft || down)
        return;
    if (auto* pBase = Cast<TESNPC>(pPlayer->baseForm))
        pBase->actorData.SetEssential(m_originalBaseEssential);
    // A quest that protects its player shares the last one, and it takes that away itself.
    if (pPlayer->GetProtectingQuest())
        return;
    pPlayer->SetEssential(m_originalEssential);
    m_essentialLeft = false;
}

// Skyrim gets a player up when their health comes back from zero, and that takes two seconds. If something heals or strikes them at the
// wrong time, they would lie there for good. Neither a menu nor a loading screen counts as waiting.
void PlayerService::HelpUp(bool aStuck) noexcept
{
    const auto now = std::chrono::steady_clock::now();
    if (!aStuck)
        m_stuckLooks = 0;
    if (!aStuck || now < m_nextLook || UI::Get()->numPausesGame || m_stuckLooks == 30)
        return;
    m_nextLook = now + 1s;
    const uint32_t look = ++m_stuckLooks % 10;
    if (look != 0 && look != 9)
        return;
    auto* pPlayer = PlayerCharacter::Get();
    // Somebody whom nothing protects any more would die of it.
    if (pPlayer->IsEssential() && pPlayer->GetActorValue(ActorValueInfo::kHealth) > 0.f)
        pPlayer->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, 0);
    if (look == 9)
        return;
    pPlayer->SetNoBleedoutRecovery(false);
    pPlayer->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, 1000000);
    pPlayer->SetNoBleedoutRecovery(m_isDeathSystemEnabled);
    spdlog::warn("Healed this player, who was still on the ground after {} looks", m_stuckLooks);
}

// No save holds the greetings, the kill moves and the difficulty, not even another one that is loaded during a session. Whatever a
// session leaves behind would stay until the game is started again, and the next session would take it for the player's own choice.
void PlayerService::ReturnGameSettings() noexcept
{
    if (float* pDistance = Settings::GetGreetDistance(); pDistance && m_greetingsMuted && m_previousGreeting && *pDistance == 0.f)
        *pDistance = *m_previousGreeting;
    if (auto* pKillMove = Cast<TESGlobal>(TESForm::GetById(0x100F19)); pKillMove && m_previousKillMove && pKillMove->f == 0.f)
        pKillMove->f = *m_previousKillMove;
    if (int32_t* pDifficulty = Settings::GetDifficulty(); pDifficulty && m_previousDifficulty && *pDifficulty == m_serverDifficulty)
    {
        // The game asks the character, who has a copy of the setting.
        if (auto* pPlayer = PlayerCharacter::Get())
            pPlayer->SetDifficulty(*m_previousDifficulty);
        else
            *pDifficulty = *m_previousDifficulty;
    }
    m_greetingsMuted = false;
    m_previousGreeting.reset();
    m_previousKillMove.reset();
    m_previousDifficulty.reset();
}

void PlayerService::OnDisconnected(const DisconnectedEvent& acEvent) noexcept
{
    if (!acEvent.ChangedSave)
        EndHelp(false);
    m_help = {};
    m_down = {};
    m_rescueOffers.clear();
    // Process settings have no character identity. Restore only an override we actually applied.
    if (m_godmodeStart)
        PlayerCharacter::SetGodMode(m_originalGodMode);
    ReturnGameSettings();

    if (acEvent.WasOnline && !acEvent.ChangedSave)
    {
        if (m_respawn.Waiting() || m_knockdownStart)
            FadeOutGame(false, true, 0.5f, true, 2.f);
        ToggleDeathSystem(false);
        if (m_previousWorldEncounters)
        {
            if (auto* pGlobal = Cast<TESGlobal>(TESForm::GetById(0xB8EC1)))
                pGlobal->f = *m_previousWorldEncounters;
        }
    }

    m_previousWorldEncounters.reset();
    m_hostilityCell = m_lastRace = m_lastLevel = 0;
    m_respawn = {};
    m_trail = {};
    m_isDeathSystemEnabled = m_knockdownStart = m_godmodeStart = false;
    m_cachedMainSpellId = m_cachedSecondarySpellId = m_cachedPowerId = 0;
    m_serverDifficulty = 6;
}

void PlayerService::OnServerSettingsReceived(const ServerSettings& acSettings) noexcept
{
    auto* pPlayer = PlayerCharacter::Get();
    if (!m_transport.IsOnline() || !pPlayer)
        return;

    if (auto* pDifficulty = Settings::GetDifficulty(); pDifficulty && acSettings.Difficulty <= 5)
    {
        if (!m_previousDifficulty)
            m_previousDifficulty = *pDifficulty;
        m_serverDifficulty = static_cast<int32_t>(acSettings.Difficulty);
        pPlayer->SetDifficulty(m_serverDifficulty);
    }

    m_nextWorldCheck = 0;
    if (!acSettings.DeathSystemEnabled && m_isDeathSystemEnabled)
    {
        EndDown(true);
        EndHelp(false);
        m_rescueOffers.clear();
        if (m_respawn.Waiting())
            FadeOutGame(false, true, 0.5f, true, 2.f);
        // This defeat is over. Nothing of it may follow when the system comes back.
        m_respawn.Advance(false, false);
    }
    ToggleDeathSystem(acSettings.DeathSystemEnabled);
}

void PlayerService::OnNotifyPlayerRespawn(const NotifyPlayerRespawn& acMessage) const noexcept
{
    // No incoming packet, including an old respawn message, can authorize a debit.
    spdlog::warn("Ignored legacy server-directed gold change on respawn");
}

void PlayerService::OnGridCellChangeEvent(const GridCellChangeEvent& acEvent) const noexcept
{
    uint32_t baseId = 0;
    uint32_t modId = 0;

    if (m_world.GetModSystem().GetServerModId(acEvent.WorldSpaceId, modId, baseId))
    {
        ShiftGridCellRequest request;
        request.WorldSpaceId = GameId(modId, baseId);
        request.PlayerCell = acEvent.PlayerCell;
        request.CenterCoords = acEvent.CenterCoords;
        request.Cells = acEvent.Cells;

        m_transport.Send(request);
    }
}

void PlayerService::OnCellChangeEvent(const CellChangeEvent& acEvent) const noexcept
{
    if (acEvent.WorldSpaceId)
    {
        m_world.ctx().at<HomeService>().Leave();
        EnterExteriorCellRequest message;
        message.CellId = acEvent.CellId;
        message.WorldSpaceId = acEvent.WorldSpaceId;
        message.CurrentCoords = acEvent.CurrentCoords;

        m_transport.Send(message);
    }
    else
    {
        EnterInteriorCellRequest message;
        message.CellId = acEvent.CellId;
        m_world.ctx().at<HomeService>().Describe(m_world.GetModSystem().GetGameId(acEvent.CellId), message);

        m_transport.Send(message);
    }
}

void PlayerService::OnPlayerDialogueEvent(const PlayerDialogueEvent& acEvent) const noexcept
{
    if (!m_transport.IsConnected())
        return;

    const auto& partyService = m_world.GetPartyService();
    if (!partyService.IsInParty())
        return;

    PlayerDialogueRequest request{};
    request.Text = acEvent.Text;

    m_transport.Send(request);
}

void PlayerService::OnPlayerLevelEvent(const PlayerLevelEvent& acEvent) const noexcept
{
    if (!m_transport.IsConnected())
        return;

    PlayerLevelRequest request{};
    request.NewLevel = PlayerCharacter::Get()->GetLevel();

    m_transport.Send(request);
}

void PlayerService::RunRespawnUpdates() noexcept
{
    if (!m_isDeathSystemEnabled)
        return;

    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return;
    using Step = Gardner::RespawnCycle::Step;
    const auto stamp = Gardner::g_boundary.Capture();
    const auto now = std::chrono::steady_clock::now();
    const bool bleeding = pPlayer->actorState.IsBleedingOut();
    if (LeftToQuest(bleeding))
        return;
    const Step step = m_respawn.Advance(bleeding, now >= m_respawnDeadline);
    if (step == Step::Recovered && !pPlayer->IsDead() &&
        pPlayer->GetActorValue(ActorValueInfo::kHealth) > 0.f && m_transport.IsOnline() &&
        Gardner::g_boundary.Current(stamp))
    {
        const auto settings = m_world.GetServerSettings();
        // Losing to a quest settles no crime and costs nothing, not even when that quest took too long.
        const bool lostToQuest = m_questDefeat.Late();
        // A slow recovery is never charged. It must still end the pursuit here and on the other machine.
        const bool charge = !lostToQuest && now < m_respawnDeadline;
        if (!charge)
            spdlog::warn("Late recovery, ending the pursuit without a charge");
        if (!settings.PayAllFinesOnDeath && !lostToQuest)
            pPlayer->ForgiveLocalBounties();
        else if (charge)
            pPlayer->PayCrimeGoldToAllFactions();
        if (!m_transport.IsOnline() || !Gardner::g_boundary.Current(stamp) || PlayerCharacter::Get() != pPlayer)
            return;
        m_world.GetCharacterService().DisengageAttackers(pPlayer);
        if (!m_transport.IsOnline() || !Gardner::g_boundary.Current(stamp) || PlayerCharacter::Get() != pPlayer)
            return;
        PlayerRespawnRequest request{};
        request.Sequence = m_respawn.Sequence();
        m_transport.Send(request);

        if (!m_transport.IsOnline() || !Gardner::g_boundary.Current(stamp))
            return;
        if (charge && settings.GoldLossRate)
        {
            const int32_t before = pPlayer->GetGoldAmount();
            const int32_t amount = Gardner::GoldLoss(before, settings.GoldLossRate);
            if (amount > 0)
            {
                pPlayer->PayGold(amount);
                if (!Gardner::g_boundary.Current(stamp))
                    return;
                std::string message = pPlayer->GetGoldAmount() == before - amount
                    ? fmt::format("You died and lost {} gold.", amount)
                    : std::string("Respawn gold change could not be confirmed. No retry.");
                Utils::ShowHudMessage(String(message));
            }
        }
        return;
    }
    if (!bleeding)
    {
        m_cachedMainSpellId = pPlayer->magicItems[0] ? pPlayer->magicItems[0]->formID : 0;
        m_cachedSecondarySpellId = pPlayer->magicItems[1] ? pPlayer->magicItems[1]->formID : 0;
        m_cachedPowerId = pPlayer->equippedShout ? pPlayer->equippedShout->formID : 0;
        if (step == Step::Interrupted)
            FadeOutGame(false, true, 0.5f, true, 2.f);
        RememberWay();
        return;
    }

    if (step == Step::Begin)
    {
        m_respawnDeadline = now + 5s;
        if (m_questDefeat.Late() || !BeginRescue())
            FadeOutGame(true, true, 3.0f, true, 2.0f);
        // Preserve the upstream bleedout transition for deaths caused by scripts.
        if (pPlayer->GetActorValue(ActorValueInfo::kHealth) > 0.f)
            pPlayer->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, 0);
        return;
    }

    if (step == Step::Respawn && m_transport.IsOnline() && Gardner::g_boundary.Current(stamp))
    {
        GetUp();
        if (!m_transport.IsOnline() || !Gardner::g_boundary.Current(stamp) || PlayerCharacter::Get() != pPlayer)
            return;

        m_respawnDeadline = now + 6s;

        auto* pEquipManager = EquipManager::Get();
        TESForm* pSpell = TESForm::GetById(m_cachedMainSpellId);
        if (pEquipManager && pSpell)
            pEquipManager->EquipSpell(pPlayer, pSpell, 0);
        pSpell = TESForm::GetById(m_cachedSecondarySpellId);
        if (pEquipManager && pSpell)
            pEquipManager->EquipSpell(pPlayer, pSpell, 1);
        pSpell = TESForm::GetById(m_cachedPowerId);
        if (pEquipManager && pSpell)
            pEquipManager->EquipShout(pPlayer, pSpell);

        m_knockdownDeadline = std::chrono::steady_clock::now() + 1500ms;
        m_knockdownStart = true;
    }
}

// A quest that ends a defeat itself decides what losing means. No rescue, no price and no other place meanwhile.
bool PlayerService::LeftToQuest(bool aDown) noexcept
{
    auto* pPlayer = PlayerCharacter::Get();
    const auto* pUI = UI::Get();
    const auto* pQuest = aDown ? pPlayer->GetProtectingQuest() : nullptr;
    const bool before = m_questDefeat.Left();
    const bool left = m_questDefeat.Advance(std::chrono::steady_clock::now(), pUI && pUI->numPausesGame, aDown, pQuest != nullptr,
                                            pPlayer->GetActorValue(ActorValueInfo::kHealth) > 0.f);
    if (left != before)
    {
        // Otherwise whoever the quest heals would stay on their knees.
        pPlayer->SetNoBleedoutRecovery(!left);
        if (left)
            spdlog::info("Leaving this defeat to quest {:X}", pQuest->formID);
        else
            spdlog::info("Defeat no longer left to a quest, still down {}", aDown);
    }
    return left;
}

// Doesn't seem to respawn quite yet
void PlayerService::RunPostDeathUpdates() noexcept
{
    // If a player dies in ragdoll, it gets stuck.
    // This code ragdolls the player again upon respawning.
    // It also makes the player invincible for 10 seconds.
    // Both have to end even if the server switches the death system off in between.
    const auto cNow = std::chrono::steady_clock::now();
    if (m_knockdownStart && cNow >= m_knockdownDeadline)
    {
        PlayerCharacter* pPlayer = PlayerCharacter::Get();

        if (!m_godmodeStart)
            m_originalGodMode = PlayerCharacter::SetGodMode(true);
        m_godmodeStart = true;

        if (pPlayer->currentProcess)
            pPlayer->currentProcess->KnockExplosion(pPlayer, &pPlayer->position, 0.f);

        FadeOutGame(false, true, 0.5f, true, 2.f);

        m_godmodeDeadline = std::chrono::steady_clock::now() + 10s;
        m_knockdownStart = false;
    }

    if (m_godmodeStart && cNow >= m_godmodeDeadline)
    {
        PlayerCharacter::SetGodMode(m_originalGodMode);

        m_godmodeStart = false;
    }
}

void PlayerService::RunDifficultyUpdates() const noexcept
{
    if (m_transport.IsOnline() && m_previousDifficulty && Settings::GetDifficulty())
        PlayerCharacter::Get()->SetDifficulty(m_serverDifficulty);
}

void PlayerService::RunLevelUpdates() noexcept
{
    // The LevelUp hook is kinda weird, so ehh, just check periodically, doesn't really cost anything.

    static std::chrono::steady_clock::time_point lastSendTimePoint;
    constexpr auto cDelayBetweenUpdates = 1000ms;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSendTimePoint < cDelayBetweenUpdates)
        return;

    lastSendTimePoint = now;

    const uint16_t newLevel = PlayerCharacter::Get()->GetLevel();
    if (!m_lastLevel)
        m_lastLevel = newLevel;
    if (newLevel != m_lastLevel)
    {
        PlayerLevelRequest request{};
        request.NewLevel = newLevel;

        m_transport.Send(request);

        m_lastLevel = newLevel;
    }
}

void PlayerService::RunBeastFormDetection() noexcept
{
    static std::chrono::steady_clock::time_point lastSendTimePoint;
    constexpr auto cDelayBetweenUpdates = 250ms;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSendTimePoint < cDelayBetweenUpdates)
        return;

    lastSendTimePoint = now;

    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer->race)
        return;

    if (pPlayer->race->formID == m_lastRace)
        return;

    if (pPlayer->race->formID == 0x200283A || pPlayer->race->formID == 0xCDD84)
        m_world.GetDispatcher().trigger(BeastFormChangeEvent());

    m_lastRace = pPlayer->race->formID;
}

void PlayerService::ToggleDeathSystem(bool aSet) noexcept
{
    auto* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || m_isDeathSystemEnabled == aSet)
        return;
    m_isDeathSystemEnabled = aSet;
    m_questDefeat = {};
    // Nobody looks at their way while it is off. They may have come back here through another door.
    m_trail = {};
    if (aSet)
    {
        // What another plugin set comes back afterwards. A quest and an earlier session leave nothing to give back.
        const auto load = QuestService::LoadGeneration();
        if (load != m_mortalLoad || !m_essentialLeft)
        {
            const auto marks = ReadDeathMarks(pPlayer);
            const bool ours = marks.FromSession(DiscoveryService::UsesDefaultModlist());
            m_originalEssential = !ours && marks.Reference && !pPlayer->GetProtectingQuest();
            m_originalBaseEssential = !ours && marks.Record;
        }
        m_mortalLoad = load;
        pPlayer->SetPlayerRespawnMode(true);
    }
    else
    {
        pPlayer->SetNoBleedoutRecovery(false);
        m_essentialLeft = true;
        RepairMortality();
    }
}

namespace
{
using Gardner::RescueSignal;
using Gardner::RescueAction;

bool RescueReady(PlayerCharacter* player) noexcept
{
    auto* ui = UI::Get();
    return player && !player->IsDead() && !player->IsDeleted() && !player->IsDisabled() && !player->IsStillLoading() &&
           player->parentCell && player->parentCell->IsAttached() && ui &&
           !ui->GetMenuOpen(BSFixedString("Loading Menu")) && !ui->GetMenuOpen(BSFixedString("Main Menu"));
}

bool CanHelp(PlayerCharacter* player) noexcept
{
    auto* window = BSGraphics::GetMainWindow();
    if (!window || !window->IsForeground() || !RescueReady(player) || PlaytestService::Writing() || player->actorState.IsBleedingOut() ||
        player->GetCurrentScene() || !(player->GetActorValue(ActorValueInfo::kHealth) > 0.f))
        return false;
    for (const char* menu : {"ContainerMenu", "InventoryMenu", "Console", "BarterMenu", "Dialogue Menu", "Journal Menu", "MapMenu"})
        if (UI::Get()->GetMenuOpen(BSFixedString(menu)))
            return false;
    AnimationVariables variables;
    player->SaveAnimationVariables(variables);
    return Gardner::ReadPose(variables) == Gardner::Pose::Free;
}

// Only this player's own yes pays with a potion of theirs. The server chooses the moment, never the item. Reject even an otherwise
// matching stack when a native variant exists. A favorite or stolen copy does not change the count.
int32_t PotionCount(World& world, PlayerCharacter* player, uint32_t base) noexcept
{
    const GameId key(0, base);
    auto* potion = TESForm::GetById(world.GetModSystem().GetGameId(key));
    if (!DiscoveryService::UsesDefaultModlist() || !potion || potion->formType != FormType::Alchemy ||
        potion->formID != base || potion->IsDeleted())
        return -1;
    const auto items = Gardner::ReadBag(player->GetContainer(), player->GetContainerChanges());
    const auto it = items.find(base);
    const int64_t count = it == items.end() ? 0 : it->second.Count;
    if (count < 0 || count > 4096)
        return -1;
    const auto bag = player->GetInventory([potion](TESForm& form) { return &form == potion; });
    if (bag.LocalOnly || bag.Partial || bag.Entries.size() != (count > 0 ? 1u : 0u))
        return -1;
    if (count && (bag.Entries[0].BaseId != key || bag.Entries[0].Count != count || bag.Entries[0].ContainsExtraData()))
        return -1;
    return static_cast<int32_t>(count);
}

// Two players side by side outdoors can stand in different cells. Indoors the cell is the place.
uint32_t RescuePlace(PlayerCharacter* player) noexcept
{
    const auto* space = player->GetWorldSpace();
    return space ? space->formID : player->parentCell->formID;
}

// The game itself takes it out of the bag, and the count before and after says whether it did. A favorite is as good as any other.
// Empty if the count says neither.
std::optional<bool> SpendPotion(World& world, PlayerCharacter* player, uint32_t base) noexcept
{
    auto* potion = Cast<TESBoundObject>(TESForm::GetById(base));
    const auto before = PotionCount(world, player, base);
    if (!potion || before <= 0)
        return false;
    ScopedInventoryOverride inventory;
    ScopedEquipOverride equipment;
    player->RemoveItem(potion, 1, ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
    player->UpdateItemList(nullptr);
    const auto after = PotionCount(world, player, base);
    return after == before - 1 ? std::optional(true) : after == before ? std::optional(false) : std::nullopt;
}

bool ReturnPotion(World& world, PlayerCharacter* player, uint32_t base) noexcept
{
    const auto before = PotionCount(world, player, base);
    ScopedInventoryOverride inventory;
    using ObjectReference = TESObjectREFR;
    PAPYRUS_FUNCTION(void, ObjectReference, AddItem, TESForm*, int32_t, bool);
    s_pAddItem(player, TESForm::GetById(base), 1, true);
    const bool back = before >= 0 && PotionCount(world, player, base) == before + 1;
    if (!back)
        spdlog::warn("Rescue: potion {:X} may not have come back", base);
    return back;
}
}

void PlayerService::RememberWay() noexcept
{
    auto* pPlayer = PlayerCharacter::Get();
    const auto now = std::chrono::steady_clock::now();
    if (now < m_nextLook || !RescueReady(pPlayer) || UI::Get()->numPausesGame)
        return;
    m_nextLook = now + 1s;
    const auto* pSit = m_world.ctx().at<PapyrusService>().Get("Actor", "GetSitState");
    BSFixedString inTheAir("bInJumpState");
    // A rider counts as sitting. A dragon is no ground to stand on.
    const bool onFoot = BSInputEnableManager::IsMovementControlsEnabled() && !pPlayer->GetCurrentScene() && !pPlayer->actorState.IsSwimming() &&
                        !pPlayer->GetAnimationVariableBool(&inTheAir) && pSit && PapyrusFunction<int32_t, Actor>(pSit)(pPlayer) == 0;
    m_trail.Look(RescuePlace(pPlayer), {pPlayer->position.x, pPlayer->position.y, pPlayer->position.z}, onFoot);
}

void PlayerService::GetUp() noexcept
{
    auto* pPlayer = PlayerCharacter::Get();
    Vector<glm::vec3> enemies;
    const auto* pHostile = m_world.ctx().at<PapyrusService>().Get("Actor", "IsHostileToActor");
    auto* pProcessLists = ProcessLists::Get();
    for (uint32_t i = 0; pHostile && pProcessLists && i < pProcessLists->highActorHandleArray.length; ++i)
    {
        auto* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pProcessLists->highActorHandleArray[i]));
        if (pActor && pActor != pPlayer && pActor->GetNiNode() && !pActor->IsStillLoading() && !pActor->IsDead() &&
            !pActor->GetExtension()->IsPlayer() && PapyrusFunction<bool, Actor, Actor*>(pHostile)(pActor, pPlayer))
            enemies.push_back(pActor->position);
    }
    using Point = Gardner::RespawnTrail::Point;
    const auto spot = [](const Point& acPoint) { return glm::vec3(acPoint.X, acPoint.Y, acPoint.Z); };
    const auto loaded = [&](const Point& acPoint) { return pPlayer->GetCellAround(spot(acPoint)) != nullptr; };
    const auto room = [&](const Point& acPoint)
    {
        float nearest = std::numeric_limits<float>::max();
        for (const auto& enemy : enemies)
            nearest = std::min(nearest, glm::distance(enemy, spot(acPoint)));
        return nearest;
    };
    const auto point = m_trail.Return(RescuePlace(pPlayer), loaded, room);
    const NiPoint3 position = point ? spot(*point) : glm::vec3{};
    spdlog::info("Getting up on the own way {}, enemies around {}", point.has_value(), enemies.size());
    pPlayer->RespawnPlayer(point ? &position : nullptr);
}

bool PlayerService::LocalRescue(const RescueContext& context, bool helping) const noexcept
{
    auto* player = PlayerCharacter::Get();
    const auto& party = m_world.GetPartyService();
    const auto& data = context.Offer;
    if (!m_transport.IsOnline() || !m_isDeathSystemEnabled || !Gardner::g_boundary.Current(context.Stamp) ||
        !RescueReady(player) || context.Place != RescuePlace(player) || !party.IsInParty() ||
        m_transport.GetLocalPlayerId() != (helping ? data.Helper : data.Target) ||
        party.GetMembershipId() != (helping ? data.HelperMembership : data.Membership))
        return false;
    const auto owner = OwnershipSystem::FindUniqueActor(m_world, player->formID);
    return owner && owner->ServerId == (helping ? data.HelperActor : data.Actor) &&
           owner->OwnershipEpoch == (helping ? data.HelperEpoch : data.Epoch) &&
           OwnershipSystem::AcceptOwnerUpdate(m_world, owner->ServerId, owner->OwnershipEpoch).has_value();
}

bool PlayerService::NearRescue(const RescueSignal& data, bool helping, uint32_t* handle, float* squared) const noexcept
{
    auto* player = PlayerCharacter::Get();
    const auto id = helping ? data.Target : data.Helper;
    const auto& members = m_world.GetPartyService().GetPartyMembers();
    if (!RescueReady(player) || id == m_transport.GetLocalPlayerId() || std::count(members.begin(), members.end(), id) != 1)
        return false;
    auto* other = m_world.GetCharacterService().ResolveRemotePlayer(id);
    if (!other || !other->parentCell || other->GetWorldSpace() != player->GetWorldSpace() ||
        other->IsDisabled() || other->IsDeleted() || other->IsStillLoading() || !other->GetNiNode() || other->IsDead() ||
        (!helping && other->actorState.IsBleedingOut()))
        return false;
    const auto remote = OwnershipSystem::FindUniqueActor(m_world, other->formID);
    if (!remote || remote->ServerId != (helping ? data.Actor : data.HelperActor) ||
        remote->OwnershipEpoch != (helping ? data.Epoch : data.HelperEpoch))
        return false;
    const glm::vec3 delta = other->position - player->position;
    const float distance = glm::dot(delta, delta);
    if (!Gardner::RescueRange(distance))
        return false;
    if (squared)
        *squared = distance;
    const auto token = other->GetHandle().handle.iBits;
    if (!token || (handle && *handle && *handle != token))
        return false;
    if (handle)
        *handle = token;
    return true;
}

bool PlayerService::SendRescue(RescueSignal data, RescueAction action) noexcept
{
    ::RequestRescue message;
    message.Data = data;
    message.Data.Action = action;
    return m_transport.IsOnline() && m_transport.Send(message);
}

bool PlayerService::BeginRescue() noexcept
{
    auto* player = PlayerCharacter::Get();
    const auto& party = m_world.GetPartyService();
    if (!RescueReady(player) || !party.IsInParty() || !party.GetMembershipId() || party.GetPartyMembers().size() < 2 ||
        !DiscoveryService::UsesDefaultModlist() || m_godmodeStart || m_knockdownStart || m_world.ctx().at<TradeService>().IsTrading())
        return false;
    const auto owner = OwnershipSystem::FindUniqueActor(m_world, player->formID);
    if (!owner)
        return false;
    m_down = {};
    m_down.Stamp = Gardner::g_boundary.Capture();
    m_down.Started = RescueClock::now();
    m_down.Place = RescuePlace(player);
    m_down.Offer = {RescueAction::Down, m_transport.GetLocalPlayerId(), owner->ServerId,
                    owner->OwnershipEpoch, ++m_downCycle, party.GetMembershipId()};
    if (LocalRescue(m_down, false) && SendRescue(m_down.Offer, RescueAction::Down))
    {
        m_down.NextPulse = m_down.Started + 400ms;
        return true;
    }
    m_down = {};
    return false;
}

void PlayerService::EndDown(bool cancel) noexcept
{
    if (!m_down.Offer.Target)
        return;
    const auto state = m_down;
    m_down = {};
    auto* player = PlayerCharacter::Get();
    if (!Gardner::g_boundary.Current(state.Stamp) || !player)
        return;
    if (cancel)
        SendRescue(state.Offer, RescueAction::Cancel);
    if (state.Applied != RescueClock::time_point{} && !state.Restored)
    {
        spdlog::warn("Rescue: not standing {} ms after the potion", std::chrono::duration_cast<std::chrono::milliseconds>(RescueClock::now() - state.Applied).count());
        if (m_isDeathSystemEnabled)
            player->SetNoBleedoutRecovery(true);
    }
    if (m_respawn.Waiting() && player->actorState.IsBleedingOut())
    {
        // Fall back to the original five-second deadline. Never start a new waiting interval.
        m_respawnDeadline = std::min(m_respawnDeadline, state.Started + 5s);
        if (!state.Faded)
            FadeOutGame(true, true, 0.f, true, 2.f);
    }
}

void PlayerService::EndHelp(bool saved) noexcept
{
    const auto state = m_help;
    m_help = {};
    if (!state.Offer.Target || state.Stamp.Load != Gardner::g_boundary.Load())
        return;
    if (state.Spent)
        Utils::ShowHudMessage(saved ? "Your teammate is back on their feet." : "Potion spent. Rescue unconfirmed. No retry.");
    else if (state.Unsure)
        Utils::ShowHudMessage("Rescue cancelled. Please count your healing potions, one may be gone.");
    else
        Utils::ShowHudMessage("Rescue cancelled. No potion consumed.");
}

const PlayerService::RescueContext* PlayerService::NearestRescue() noexcept
{
    const auto tick = m_world.GetTick();
    const RescueContext* best = nullptr;
    float nearest = 0.f;
    bool tied = false;
    for (auto& [id, offer] : m_rescueOffers)
    {
        float distance{};
        if (!offer.Offer.TimeLeft(tick, Gardner::kRescueMargin + 1000) || !LocalRescue(offer, true) ||
            !NearRescue(offer.Offer, true, &offer.Handle, &distance))
            continue;
        if (!best || distance < nearest)
        {
            best = &offer;
            nearest = distance;
            tied = false;
        }
        else if (distance == nearest)
            tied = true;
    }
    return tied ? nullptr : best;
}

// The weakest one is enough. An unclear stack of one kind does not spoil the others.
uint32_t PlayerService::RescuePayment() noexcept
{
    for (const uint32_t kind : Gardner::kRescuePotions)
        if (PotionCount(m_world, PlayerCharacter::Get(), kind) > 0)
            return kind;
    return 0;
}

// Beside a downed teammate the key belongs to them, as long as there is something to give. The text is empty without one.
PlayerService::RescuePrompt PlayerService::OfferRescue(const bool aKey) noexcept
{
    const auto now = RescueClock::now();
    if (m_help.Offer.Target)
        return {"Reviving...", true};
    const RescueContext* best = nullptr;
    if (!m_rescueOffers.empty() && m_transport.IsOnline() && m_isDeathSystemEnabled && !m_down.Offer.Target && CanHelp(PlayerCharacter::Get()))
        best = NearestRescue();
    if (!best)
    {
        m_hold = {};
        return {};
    }
    if (now >= m_hold.NextLook)
    {
        m_hold.NextLook = now + 500ms;
        m_hold.Payment = RescuePayment();
    }
    if (!m_hold.Payment)
        return {"Teammate down. No usable healing potion in your bag", false}; // a friend may just have dropped one
    // A key that was down already before was meant for something else, or for another teammate who lies here as well.
    if (!aKey)
        m_hold.Free = true, m_hold.Since = {};
    else if (m_hold.Since != RescueClock::time_point{} && !m_hold.Whom.SameWindow(best->Offer))
        m_hold.Free = false, m_hold.Since = {};
    else if (m_hold.Free && m_hold.Since == RescueClock::time_point{})
        m_hold.Since = now, m_hold.Whom = best->Offer;
    else if (m_hold.Free && now - m_hold.Since >= 800ms)
    {
        m_hold = {};
        RequestRescue();
        return {"Reviving...", true};
    }
    const auto& names = m_world.GetPartyService().GetPlayers();
    const auto it = names.find(best->Offer.Target);
    const std::string name = it != names.end() ? it->second.c_str() : "your teammate";
    return {(m_hold.Since == RescueClock::time_point{} ? "Hold [G] to give a healing potion to " : "Keep holding [G] to revive ") + name, true};
}

void PlayerService::RequestRescue() noexcept
{
    auto& overlay = m_world.GetOverlayService();
    auto* player = PlayerCharacter::Get();
    if (m_help.Offer.Target)
    {
        overlay.SendSystemMessage("Rescue already pending.");
        return;
    }
    if (!m_transport.IsOnline() || !m_isDeathSystemEnabled || m_down.Offer.Target || !CanHelp(player) ||
        m_world.ctx().at<PartyDropService>().IsExchanging() || m_world.ctx().at<TradeService>().IsTrading())
    {
        overlay.SendSystemMessage("Stand near your downed teammate and finish other transactions first.");
        return;
    }
    const auto* best = NearestRescue();
    if (!best)
    {
        overlay.SendSystemMessage("Move closer to one downed teammate with at least six seconds left.");
        return;
    }
    const uint32_t payment = RescuePayment();
    if (!payment)
    {
        overlay.SendSystemMessage("No usable healing potion in your bag. It takes a found or bought one, brewed ones do not count. No items changed.");
        return;
    }
    static_cast<RescueContext&>(m_help) = *best;
    m_help.Potion = payment;
    m_help.Offer.Consent = ++m_consent;
    m_help.Started = m_help.Claimed = RescueClock::now();
    if (!Gardner::g_boundary.Current(m_help.Stamp) || !SendRescue(m_help.Offer, RescueAction::Claim))
        EndHelp(false);
}

void PlayerService::OnRescue(const NotifyRescue& packet) noexcept
{
    using enum RescueAction;
    const auto& data = packet.Data;
    const auto now = RescueClock::now();
    const auto tick = m_world.GetTick();
    const auto local = m_transport.GetLocalPlayerId();
    auto* player = PlayerCharacter::Get();
    if (!m_isDeathSystemEnabled || !m_transport.IsOnline() || !data.SameDown(data))
        return;
    if (data.Action == Closed || data.Action == Saved)
    {
        if (local == data.Target && m_down.Offer.SameDown(data))
        {
            if (data.Action == Saved && m_down.Restored)
                Utils::ShowHudMessage("Your teammate revived you.");
            EndDown(false);
        }
        if (local == data.Helper)
        {
            const auto it = m_rescueOffers.find(data.Target);
            if (it != m_rescueOffers.end() && it->second.Offer.SameWindow(data))
                m_rescueOffers.erase(it);
            if (m_help.Offer.SameWindow(data))
                EndHelp(data.Action == Saved && m_help.Offer.SameClaim(data));
        }
        return;
    }
    if (!data.TimeLeft(tick) || !RescueReady(player))
        return;
    if (local == data.Helper && data.Action == Window && !data.Consent && data.SameWindow(data))
    {
        RescueContext context{data, Gardner::g_boundary.Capture(), RescuePlace(player), 0, now};
        if (!LocalRescue(context, true))
            return;
        auto& offer = m_rescueOffers[data.Target];
        if (offer.Offer.Cycle >= data.Cycle && offer.Offer.Membership == data.Membership)
            return;
        offer = context;
        Utils::ShowHudMessage("Teammate down. Stand beside them and hold G to give them a healing potion.");
        return;
    }
    if (local == data.Helper && data.Action == Spend && m_help.Offer.SameClaim(data) &&
        !m_help.Spent)
    {
        // From here a payment is possible, so this fall is never offered again.
        m_rescueOffers.erase(data.Target);
        if (!data.TimeLeft(tick, 4000) || now - m_help.Claimed >= 2s || !LocalRescue(m_help, true) ||
            !CanHelp(player) || !NearRescue(data, true, &m_help.Handle) || m_world.ctx().at<TradeService>().IsTrading())
        {
            SendRescue(data, Cancel);
            EndHelp(false);
            return;
        }
        if (const auto gone = SpendPotion(m_world, player, m_help.Potion); !gone.value_or(false))
        {
            m_help.Unsure = !gone;
            SendRescue(data, Cancel);
            EndHelp(false);
            return;
        }
        // It is out of the bag now. No replacement on a missing receipt, only if this one has not even been sent.
        m_help.Spent = true;
        if (!SendRescue(data, Spent))
        {
            m_help.Spent = false;
            m_help.Unsure = !ReturnPotion(m_world, player, m_help.Potion);
            EndHelp(false);
        }
        return;
    }
    if (local != data.Target || !m_down.Offer.SameDown(data) || !LocalRescue(m_down, false) ||
        !m_respawn.Waiting() || now >= m_respawnDeadline || !player->actorState.IsBleedingOut())
        return;
    if (data.Action == Window && !data.Helper && !data.Consent && !m_down.Offer.Deadline &&
        now - m_down.Started < 2s && data.TimeLeft(tick, Gardner::kRescueMargin))
    {
        m_down.Offer = data;
        m_respawnDeadline = std::min(m_down.Started + 30s, now + std::chrono::milliseconds(data.Deadline - tick));
        return;
    }
    // A paid potion works even if the helper has stepped back or gone down since.
    const bool check = data.Action == Check;
    if (!data.SameClaim(data) || m_down.Offer.Deadline != data.Deadline || m_down.Faded ||
        m_down.Applied != RescueClock::time_point{} || (check && !NearRescue(data, false, &m_down.Handle)))
        return;
    const float maximum = player->GetActorPermanentValue(ActorValueInfo::kHealth) + player->healthModifiers.temporaryModifier;
    const float dose = Gardner::RescueHealth(maximum);
    const float health = player->GetActorValue(ActorValueInfo::kHealth);
    if (!dose || !std::isfinite(health) || (check && health > 0.f))
        return;
    if (check && !m_down.Offer.Consent && now + 5s < m_respawnDeadline)
    {
        m_down.Offer = data;
        SendRescue(data, Armed);
    }
    else if (data.Action == Apply && m_down.Offer.SameClaim(data) && now + 3s < m_respawnDeadline)
    {
        // Authorize exactly one native in-place recovery, then wait for measured standing.
        m_down.Applied = now;
        const auto stamp = m_down.Stamp;
        player->SetNoBleedoutRecovery(false);
        if (Gardner::g_boundary.Current(stamp) && m_transport.IsOnline() && PlayerCharacter::Get() == player &&
            m_respawn.Waiting() && m_down.Offer.SameClaim(data) && !player->IsDead() && player->actorState.IsBleedingOut())
            player->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, std::max(dose, health));
    }
}

void PlayerService::UpdateRescue() noexcept
{
    using enum RescueAction;
    const auto now = RescueClock::now();
    const auto tick = m_world.GetTick();
    auto* player = PlayerCharacter::Get();
    std::erase_if(m_rescueOffers, [&](const auto& entry) {
        return !entry.second.Offer.TimeLeft(tick) || !Gardner::g_boundary.Current(entry.second.Stamp) ||
               entry.second.Offer.HelperMembership != m_world.GetPartyService().GetMembershipId();
    });

    if (m_help.Offer.Target)
    {
        const auto data = m_help.Offer;
        // Once the potion is spent, wherever the helper goes, the answer is still worth waiting for.
        const bool left = m_help.Spent ? !Gardner::g_boundary.Current(m_help.Stamp) :
                                         !LocalRescue(m_help, true) || player->actorState.IsBleedingOut();
        const bool expired = !data.TimeLeft(tick) || left ||
                             (!m_help.Spent && now - m_help.Claimed >= 1900ms);
        if (expired)
        {
            if (!m_help.Spent && Gardner::g_boundary.Current(m_help.Stamp))
                SendRescue(data, Cancel);
            EndHelp(false);
        }
    }
    if (!m_down.Offer.Target)
        return;
    const auto data = m_down.Offer;
    const bool applied = m_down.Applied != RescueClock::time_point{};
    if (!LocalRescue(m_down, false) || now >= m_respawnDeadline || (data.Deadline && !data.TimeLeft(tick)) ||
        (!data.Deadline && now - m_down.Started >= 2s) || (applied && now - m_down.Applied >= 6s))
    {
        EndDown(true);
        return;
    }
    if (!player->actorState.IsBleedingOut())
    {
        const float health = player->GetActorValue(ActorValueInfo::kHealth);
        if (!applied || !std::isfinite(health) || health <= 0.f)
        {
            EndDown(true);
            return;
        }
        if (m_down.FirstUp == RescueClock::time_point{})
            m_down.FirstUp = now;
        else if (now - m_down.FirstUp >= 100ms && !m_down.Restored)
        {
            m_down.Restored = true;
            player->SetNoBleedoutRecovery(true);
            m_down.NextPulse = now;
            spdlog::info("Rescue: standing {} ms after the potion", std::chrono::duration_cast<std::chrono::milliseconds>(now - m_down.Applied).count());
        }
    }
    else if (!m_respawn.Waiting() || m_down.FirstUp != RescueClock::time_point{})
    {
        EndDown(true);
        return;
    }
    if (now >= m_down.NextPulse)
    {
        m_down.NextPulse = now + 400ms;
        if (!SendRescue(data, data.Deadline ? Heartbeat : Down))
        {
            EndDown(true);
            return;
        }
        if (m_down.Restored)
            SendRescue(data, Standing);
    }
    if (!applied && data.Deadline)
    {
        const int seconds = static_cast<int>(std::chrono::ceil<std::chrono::seconds>(m_respawnDeadline - now).count());
        if (seconds != m_down.Seconds)
        {
            m_down.Seconds = seconds;
            if (seconds <= 5 || seconds % 5 == 0 || seconds >= 29)
                Utils::ShowHudMessage(String(fmt::format("Downed. {} seconds to respawn. A teammate can hold G beside you.", seconds)));
        }
        if (seconds <= 3 && !m_down.Faded)
        {
            m_down.Faded = true;
            FadeOutGame(true, true, 0.f, true, 2.f);
        }
    }
}
