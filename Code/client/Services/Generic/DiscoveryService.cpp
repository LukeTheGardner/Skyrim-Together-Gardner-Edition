#include <TiltedOnlinePCH.h>

#include <Services/DiscoveryService.h>
#include <Services/CharacterService.h>
#include <Interface/UI.h>
#include <Services/PapyrusService.h>
#include <Services/QuestService.h>
#include <Games/TES.h>

#include <Games/References.h>

#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Forms/TESNPC.h>

#include <Events/ActorAddedEvent.h>
#include <Events/ActorRemovedEvent.h>
#include <Events/PreUpdateEvent.h>
#include <Events/GridCellChangeEvent.h>
#include <Events/CellChangeEvent.h>
#include <Events/LocationChangeEvent.h>
#include <Events/ConnectedEvent.h>
#include <Events/ConnectionErrorEvent.h>

#include <World.h>
#include <BranchInfo.h>

bool DiscoveryService::UsesDefaultModlist() noexcept
{
    auto* pManager = ModManager::Get();
    if (!pManager)
        return false;
    auto& aCurrentModlist = pManager->mods;
    static const auto s_defaultModlist = std::to_array<TiltedPhoques::String>(
        {"Skyrim.esm", "Update.esm", "Dawnguard.esm", "HearthFires.esm", 
        "Dragonborn.esm", "_ResourcePack.esl", "SkyrimTogether.esp", "SkyrimTogetherQuestPatches.esp"}
    );

    if (aCurrentModlist.Size() != s_defaultModlist.size())
        return false;

    auto expectedMod = s_defaultModlist.begin();
    for (const auto* pCurrentMod : aCurrentModlist)
    {
        if (!pCurrentMod || expectedMod == s_defaultModlist.end() || pCurrentMod->filename != *expectedMod)
            return false;

        ++expectedMod;
    }

    return expectedMod == s_defaultModlist.end();
}

DiscoveryService::DiscoveryService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
    , m_dispatcher(aDispatcher)
{
    m_preUpdateConnection = m_dispatcher.sink<PreUpdateEvent>().connect<&DiscoveryService::OnUpdate>(this);
    m_connectedConnection = m_dispatcher.sink<ConnectedEvent>().connect<&DiscoveryService::OnConnected>(this);

    EventDispatcherManager::Get()->loadGameEvent.RegisterSink(this);
}

void DiscoveryService::VisitCell(bool aForceTrigger) noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return;

    if (pPlayer->GetWorldSpace())
        VisitExteriorCell(aForceTrigger);
    else if (pPlayer->GetParentCellEx())
        VisitInteriorCell(aForceTrigger);

    // exactly how the game does it too
    if (m_pLocation != pPlayer->locationForm)
    {
        m_dispatcher.trigger(LocationChangeEvent());
        m_pLocation = pPlayer->locationForm;
    }
}

void DiscoveryService::VisitExteriorCell(bool aForceTrigger) noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto pWorldSpace = pPlayer->GetWorldSpace();

    m_interiorCellId = 0;

    const TES* pTES = TES::Get();
    if (!pWorldSpace || !pTES)
        return;
    const uint32_t worldSpaceId = pWorldSpace->formID;
    const GridCellCoords gameCurrentGrid(pTES->currentGridX, pTES->currentGridY);
    const GridCellCoords gameCenterGrid(pTES->centerGridX, pTES->centerGridY);

    if (m_worldSpaceId != worldSpaceId || aForceTrigger)
    {
        DetectGridCellChange(pWorldSpace, true);
        // If the world space changes, then we want to send out a CellChangeEvent out too.
        aForceTrigger = true;
    }
    else if (gameCenterGrid != m_centerGrid)
    {
        DetectGridCellChange(pWorldSpace, false);
    }

    if (gameCurrentGrid != m_currentGrid || aForceTrigger)
    {
        CellChangeEvent cellChangeEvent{};

        if (!m_world.GetModSystem().GetServerModId(pWorldSpace->formID, cellChangeEvent.WorldSpaceId))
        {
            spdlog::error("Failed to find world space id for form id {:X}", pWorldSpace->formID);
            return;
        }

        TESObjectCELL* pCell = pPlayer->GetParentCellEx();
        if (!pCell)
            pCell = ModManager::Get()->GetCellFromCoordinates(gameCurrentGrid.X, gameCurrentGrid.Y, pWorldSpace, false);

        if (!pCell)
            return;
        if (!m_world.GetModSystem().GetServerModId(pCell->formID, cellChangeEvent.CellId))
        {
            spdlog::error("Failed to find cell id for form id {:X}", pCell->formID);
            return;
        }

        cellChangeEvent.CurrentCoords = gameCurrentGrid;

        m_dispatcher.trigger(cellChangeEvent);

        m_currentGrid = gameCurrentGrid;
    }
}

void DiscoveryService::VisitInteriorCell(bool aForceTrigger) noexcept
{
    ResetCachedCellData();

    const uint32_t cellId = PlayerCharacter::Get()->GetParentCellEx()->formID;
    if (m_interiorCellId != cellId || aForceTrigger)
    {
        CellChangeEvent cellChangeEvent{};

        if (!m_world.GetModSystem().GetServerModId(cellId, cellChangeEvent.CellId))
        {
            spdlog::error("Failed to find cell id {:X}", cellId);
            return;
        }

        m_dispatcher.trigger(cellChangeEvent);
        m_interiorCellId = cellId;
    }
}

void DiscoveryService::DetectGridCellChange(TESWorldSpace* aWorldSpace, bool aNewCellGrid) noexcept
{
    GridCellChangeEvent changeEvent{};

    const uint32_t worldSpaceId = aWorldSpace->formID;
    changeEvent.WorldSpaceId = worldSpaceId;

    const TES* pTES = TES::Get();
    const int32_t startGridX = pTES->centerGridX - GridCellCoords::m_gridsToLoad / 2;
    const int32_t startGridY = pTES->centerGridY - GridCellCoords::m_gridsToLoad / 2;

    for (int32_t i = 0; i < GridCellCoords::m_gridsToLoad; ++i)
    {
        for (int32_t j = 0; j < GridCellCoords::m_gridsToLoad; ++j)
        {
            // If it is a new cell grid, don't check for previously loaded cells.
            if (!aNewCellGrid)
            {
                if (GridCellCoords::IsCellInGridCell(m_centerGrid, {startGridX + i, startGridY + j}, false))
                    continue;
            }

            const TESObjectCELL* pCell = ModManager::Get()->GetCellFromCoordinates(startGridX + i, startGridY + j, aWorldSpace, 0);

            if (!pCell)
            {
                spdlog::warn("Cell not found at coordinates ({}, {}) in worldspace {:X}", startGridX + i, startGridY + j, aWorldSpace->formID);
                continue;
            }

            GameId cellId{};
            if (!m_world.GetModSystem().GetServerModId(pCell->formID, cellId))
            {
                spdlog::error("Failed to find cell id for form id {:X}", pCell->formID);
                continue;
            }

            changeEvent.Cells.push_back(cellId);
        }
    }

    TESObjectCELL* pCell = PlayerCharacter::Get()->GetParentCellEx();
    if (!pCell)
        pCell = ModManager::Get()->GetCellFromCoordinates(pTES->currentGridX, pTES->currentGridY, aWorldSpace, false);

    if (!pCell)
        return;
    if (!m_world.GetModSystem().GetServerModId(pCell->formID, changeEvent.PlayerCell))
    {
        spdlog::error("Failed to find cell id for form id {:X}", pCell->formID);
        return;
    }

    changeEvent.CenterCoords = m_centerGrid = {pTES->centerGridX, pTES->centerGridY};

    m_dispatcher.trigger(changeEvent);

    m_worldSpaceId = worldSpaceId;
}

void DiscoveryService::WatchArrival(uint32_t aForm, uint32_t aServer, uint32_t aEpoch, uint32_t aCell) noexcept
{
    if (!aForm || aForm == 0x14 || !aEpoch || !aCell || !m_world.GetTransport().IsOnline() ||
        (aForm >= 0xFF000000 && !m_world.GetCharacterService().HasNpcReplica(aForm, aServer, aEpoch)))
        return;
    const auto prior = m_arrivals.find(aForm);
    if (prior == m_arrivals.end() && m_arrivals.size() >= 128)
        return;
    if (prior != m_arrivals.end() && !prior->second.Accepts(aServer, aEpoch))
        return;
    // Announced again after this game has asked for a stand-in: this player went away and came back.
    if (prior != m_arrivals.end() && prior->second.Server == aServer && prior->second.Epoch == aEpoch && prior->second.Cell == aCell &&
        !prior->second.Asked)
        return;
    auto& pending = m_arrivals[aForm] = {aServer, aEpoch, aCell, Gardner::g_boundary.Capture(), m_world.GetTick()};
    if (const auto left = m_left.find(aForm); left != m_left.end())
        pending.LeftAt = left->second;
}

void DiscoveryService::RetireArrival(uint32_t aServer, uint32_t aNewEpoch) noexcept
{
    for (auto it = m_arrivals.begin(); it != m_arrivals.end();)
    {
        auto& pending = it.value();
        if (pending.Server == aServer && (!aNewEpoch || aNewEpoch > pending.Epoch))
        {
            if (!aNewEpoch)
            {
                it = m_arrivals.erase(it);
                continue;
            }
            // Another partner runs this NPC now. They are still here.
            pending.Epoch = aNewEpoch;
        }
        ++it;
    }
}

// Whether this save has somebody in the loaded area who only lacks a model yet
static bool AboutToAppear(Actor* apActor, Actor* apPlayer, const GridCellCoords& acCenter) noexcept
{
    if (apActor->IsDeleted() || apActor->IsDisabled())
        return false;
    const auto* pWorld = apPlayer->GetWorldSpace();
    return pWorld ? apActor->GetWorldSpace() == pWorld && GridCellCoords::IsCellInGridCell(GridCellCoords::CalculateGridCellCoords(apActor->position.x, apActor->position.y), acCenter, false)
                  : apActor->GetParentCellEx() == apPlayer->parentCell;
}

// A companion comes through the door a moment after their player.
static bool ComesAlong(World& aWorld, Actor* apActor) noexcept
{
    const auto* pTeammate = aWorld.ctx().at<PapyrusService>().Get("Actor", "IsPlayerTeammate");
    return pTeammate && apActor->race && !apActor->IsStillLoading() && PapyrusFunction<bool, Actor>(pTeammate)(apActor);
}

void DiscoveryService::VisitForms() noexcept
{
    auto* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || pPlayer->IsStillLoading())
        return;
    Set<uint32_t> previousForms = m_forms;

    const auto* pWorldSpace = pPlayer->GetWorldSpace();
    const uint32_t place = pWorldSpace ? pWorldSpace->formID : pPlayer->parentCell->formID;
    const bool stayed = std::exchange(m_place, place) == place;
    if (!stayed)
        m_left.clear();

    const auto visitor = [this, &previousForms](TESObjectREFR* apReference)
    {
        const auto formId = apReference->formID;

        if (!m_forms.count(formId))
        {
            m_forms.insert(formId);

            m_dispatcher.enqueue(ActorAddedEvent(formId));
        }
        else
            previousForms.erase(formId);
    };

    ProcessLists* const pProcessLists = ProcessLists::Get();
    if (!pProcessLists)
        return;

    for (uint32_t i = 0; i < pProcessLists->highActorHandleArray.length; ++i)
    {
        TESObjectREFR* const pRefr = TESObjectREFR::GetByHandle(pProcessLists->highActorHandleArray[i]);
        if (pRefr)
        {
            if (pRefr->GetNiNode())
            {
                visitor(pRefr);
            }
        }
    }

    // Player models can finish streaming outside the high-process list.
    // Use the same set and event queue so normal discovery wins any race.
    for (auto* actor : m_world.GetCharacterService().LoadedPlayers())
    {
        if (!m_forms.count(actor->formID))
            spdlog::info("Recovered loaded player arrival {:X}", actor->formID);
        visitor(actor);
    }

    // An already announced actor can acquire 3D before appearing
    // in the high-process list. Use the normal discovery/assignment path.
    // Do not enable a disabled actor, create a copy or replay a stale life state.
    if (!m_arrivals.empty())
    {
        const uint64_t now = m_world.GetTick();
        const auto stamp = Gardner::g_boundary.Capture();
        auto* ui = UI::Get();
        const bool ready = m_world.GetTransport().IsOnline() && ui && pPlayer->parentCell->IsAttached() &&
                           !ui->GetMenuOpen(BSFixedString("Loading Menu")) && !ui->GetMenuOpen(BSFixedString("Main Menu"));
        for (auto it = m_arrivals.begin(); it != m_arrivals.end();)
        {
            const uint32_t id = it->first;
            auto& pending = it.value();
            const bool discovered = m_forms.count(id) && !previousForms.count(id);
            const auto check = ready ? pending.Poll(now, stamp) : Gardner::Arrival::Check::Wait;
            if (discovered || check == Gardner::Arrival::Check::Drop || m_world.GetCharacterService().IsLocalOnly(id))
            {
                if (!discovered && !pending.Linked && check == Gardner::Arrival::Check::Drop)
                {
                    auto* pWho = Cast<Actor>(TESForm::GetById(id));
                    spdlog::info("Expired pending NPC arrival {:X}, known {}, off {}, model {}, dead {}, cell {:X} instead of {:X}, asked {} times", id, pWho != nullptr,
                                 pWho && pWho->IsDisabled(), pWho && pWho->GetNiNode(), pWho && pWho->IsDead(), pWho && pWho->parentCell ? pWho->parentCell->formID : 0,
                                 pending.Cell, pending.Asked);
                }
                it = m_arrivals.erase(it);
                continue;
            }
            if (check == Gardner::Arrival::Check::Wait)
            {
                if (pending.Linked)
                    previousForms.erase(id);
                ++it;
                continue;
            }
            auto* actor = Cast<Actor>(TESForm::GetById(id));
            const bool recognized = id < 0xFF000000 ||
                                    (actor && actor->GetExtension()->IsRemote() &&
                                     m_world.GetCharacterService().HasNpcReplica(id, pending.Server, pending.Epoch));
            const bool loaded = recognized && actor && actor->formID == id && !actor->IsDeleted() &&
                                !actor->IsDisabled() && !actor->IsStillLoading() && actor->parentCell &&
                                actor->parentCell->IsAttached() && actor->GetNiNode();
            const bool nearby = loaded && actor->parentCell->formID == pending.Cell &&
                                (actor->parentCell == pPlayer->parentCell ||
                                 (pPlayer->GetWorldSpace() && pPlayer->GetWorldSpace() == actor->GetWorldSpace() &&
                                  GridCellCoords::IsCellInGridCell(GridCellCoords::CalculateGridCellCoords(actor->position.x, actor->position.y),
                                                                  m_centerGrid, false)));
            if (nearby)
            {
                if (!pending.Linked)
                    spdlog::info("Recovered loaded NPC arrival {:X} epoch {}", id, pending.Epoch);
                pending.Linked = true;
                visitor(actor);
            }
            else if (pending.Linked || (id >= 0xFF000000 && actor && actor->IsDeleted()))
            {
                it = m_arrivals.erase(it);
                continue;
            }
            // Somebody whose cell is still being loaded will be here in a moment.
            else if (pending.AskStandIn(now, actor && !AboutToAppear(actor, pPlayer, m_centerGrid) && !ComesAlong(m_world, actor)))
                m_world.GetCharacterService().AskForStandIn(pending.Server, id);
            ++it;
        }
    }

    // Not in actor holder
    visitor(pPlayer);

    // We dispatch removal events first to prevent needless reallocations
    for (uint32_t formId : previousForms)
    {
        // A conform can remove both the 3D and the high-process handle. Keep the
        // existing discovery entry so rebuilding it does not cancel its assignment.
        // TODO: GetById performance in loop?
        if (auto* pActor = Cast<Actor>(TESForm::GetById(formId)); pActor && !pActor->IsDeleted())
        {
            using ReconciliationStage = ActorExtension::ReconciliationStage;
            const auto cStage = pActor->GetExtension()->Reconciliation;
            const auto* pCell = pActor->GetParentCellEx();
            // Finish the disable/enable pair even if the cell starts unloading.
            // Once enabled, an unloaded cell is a real removal.
            if (cStage == ReconciliationStage::WaitingForDisable || (cStage == ReconciliationStage::WaitingFor3D && pCell && pCell->IsAttached()))
            {
                continue;
            }
        }

        // Outdoors, whoever only got out of sight is announced again with the next step over the edge of a cell.
        const auto* pActor = Cast<Actor>(TESForm::GetById(formId));
        const bool unloaded = pWorldSpace && pActor && !pActor->IsDeleted() && !pActor->IsDisabled() && pActor->GetWorldSpace() == pWorldSpace;
        if (stayed && formId < 0xFF000000)
            m_left[formId] = m_world.GetTick();
        m_dispatcher.trigger(ActorRemovedEvent(formId));
        m_forms.erase(formId);
        // As long as this player's own one was here, nobody saw the partner's one next to them. It may still be here.
        if (stayed && formId < 0xFF000000 && !unloaded)
            WatchArrival(formId, 0, 1, pPlayer->parentCell->formID);
    }

    // Dispatch all adds
    m_dispatcher.update<ActorAddedEvent>();
}

void DiscoveryService::OnUpdate(const PreUpdateEvent& acUpdateEvent) noexcept
{
    TP_UNUSED(acUpdateEvent);

    const auto load = QuestService::LoadGeneration();
    if (!m_world.PreparedFor(load))
        return;
    if (load != m_lastLoad)
    {
        m_lastLoad = load;
#if (IS_MASTER)
        if (!UsesDefaultModlist())
        {
            ConnectionErrorEvent errorEvent{};
            errorEvent.ErrorDetail = "{\"error\": \"non_default_install\"}";
            m_world.GetRunner().Trigger(errorEvent);
        }
#endif
    }
    if (m_world.GetTransport().IsOnline())
        VisitCell();
    if (load == QuestService::LoadGeneration())
        VisitForms();
}

void DiscoveryService::OnConnected(const ConnectedEvent& acEvent) noexcept
{
    // uGridsToLoad should always be 5, as this is what the server enforces
    auto* pSetting = INISettingCollection::Get()->GetSetting("uGridsToLoad:General");
    if (pSetting && pSetting->data != 5)
    {
        ConnectionErrorEvent errorEvent{};
        errorEvent.ErrorDetail = "{\"error\": \"bad_uGridsToLoad\"}";

        m_world.GetRunner().Trigger(errorEvent);
    }

    VisitCell(true);
}

BSTEventResult DiscoveryService::OnEvent(const TESLoadGameEvent*, const EventDispatcher<TESLoadGameEvent>*)
{
    QuestService::SignalLoad();
    return BSTEventResult::kOk;
}

void DiscoveryService::ResetSession() noexcept
{
    m_dispatcher.clear<ActorAddedEvent>();
    m_forms.clear();
    m_arrivals.clear();
    m_left.clear();
    m_interiorCellId = 0;
    m_pLocation = nullptr;
    ResetCachedCellData();
}

void DiscoveryService::ResetCachedCellData() noexcept
{
    m_worldSpaceId = 0;
    m_centerGrid.Reset();
    m_currentGrid.Reset();
}
