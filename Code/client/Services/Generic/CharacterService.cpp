#include "Forms/TESObjectCELL.h"
#include "Forms/TESWorldSpace.h"
#include "Services/PapyrusService.h"
#include <Services/PartyService.h>

#include <Services/CharacterService.h>
#include <Services/DiscoveryService.h>
#include <Services/InventoryService.h>
#include <Services/QuestService.h>
#include <Services/TransportService.h>

#include <Games/References.h>
#include <Games/Misc/SubtitleManager.h>

#include <Forms/TESFaction.h>
#include <Forms/TESIdleForm.h>
#include <Forms/TESNPC.h>
#include <ExtraData/ExtraData.h>
#include <Interface/UI.h>
#include <Forms/TESQuest.h>

#include <BranchInfo.h>
#include <Components.h>

#include <Systems/InterpolationSystem.h>
#include <Systems/AnimationSystem.h>
#include <Systems/CacheSystem.h>
#include <Systems/FaceGenSystem.h>
#include <Systems/LeveledNpcSystem.h>
#include <Systems/OwnershipSystem.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Gardner/Authority.h>
#include <Gardner/Combat.h>
#include <Gardner/Copies.h>
#include <Gardner/Homes.h>
#include <Gardner/Lair.h>
#include <Gardner/Moves.h>
#include <Gardner/PlayerArrival.h>
#include <Gardner/PartyDrop.h>
#include <Gardner/Furniture.h>
#include <Gardner/Brood.h>
#include <Gardner/Garrison.h>
#include <Games/Misc/MenuTopicManager.h>
#include <Forms/TESRace.h>

#include <Events/ActorAddedEvent.h>
#include <Events/ActorRemovedEvent.h>
#include <Events/UpdateEvent.h>
#include <Events/ConnectedEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/MountEvent.h>
#include <Events/BeastFormChangeEvent.h>
#include <Events/AddExperienceEvent.h>
#include <Events/DialogueEvent.h>
#include <Events/SubtitleEvent.h>
#include <Events/MoveActorEvent.h>
#include <Events/PartyJoinedEvent.h>
#include <Events/PartyRoleEvent.h>
#include <Events/WorldChangedEvent.h>

#include <Structs/ActionEvent.h>
#include <Messages/AssignCharacterRequest.h>
#include <Messages/AssignCharacterResponse.h>
#include <Messages/ServerReferencesMoveRequest.h>
#include <Messages/ClientReferencesMoveRequest.h>
#include <Messages/RequestActionEvents.h>
#include <Messages/NotifyActionEvents.h>
#include <Messages/CharacterSpawnRequest.h>
#include <Messages/RequestFactionsChanges.h>
#include <Messages/NotifyFactionsChanges.h>
#include <Messages/NotifyRemoveCharacter.h>
#include <Messages/RequestOwnershipTransfer.h>
#include <Messages/RequestStandIn.h>
#include <Messages/RequestDeathStateChange.h>
#include <Messages/NotifyOwnershipTransfer.h>
#include <Messages/RequestInventorySnapshot.h>
#include <Gardner/InventoryPolicy.h>
#include <Gardner/PartyDrop.h>
#include <Gardner/Rebuild.h>
#include <Gardner/RetiredEncounters.h>
#include <Messages/MountRequest.h>
#include <Messages/NotifyMount.h>
#include <Messages/RequestRespawn.h>
#include <Messages/NotifyRespawn.h>
#include <Messages/NotifyDrawWeapon.h>
#include <Messages/SyncExperienceRequest.h>
#include <Messages/NotifySyncExperience.h>
#include <Messages/DialogueRequest.h>
#include <Messages/NotifyDialogue.h>
#include <Messages/SubtitleRequest.h>
#include <Messages/NotifySubtitle.h>

#include <World.h>
#include <Games/TES.h>

namespace
{
// A temporary form number can be reused while a model is streaming. Keep
// the original reference until setup completes, then match by engine handle.
struct RemoteAvatar
{
    Gardner::PlayerArrival Arrival;
    glm::vec3 Position{};
    GamePtr<Actor> Pin;
    uint32_t Handle{};
    uint32_t Household{}; // whose guest the figure is, see SettleGuests

    void Attach(Actor* apActor) noexcept
    {
        Pin = apActor;
        Handle = apActor->GetHandle().handle.iBits;
    }

    bool Matches(Actor* apActor) noexcept
    {
        if (!apActor || !apActor->IsTemporary() || apActor->IsDeleted() || !apActor->GetExtension()->IsRemotePlayer())
            return false;
        if (Actor* original = Pin)
        {
            if (original != apActor)
                return false;
            // The pinned pointer is definitive even if the first handle
            // has not been issued yet. Keep the pin until we have one.
            Handle = apActor->GetHandle().handle.iBits;
            return true;
        }
        return Handle && Handle == apActor->GetHandle().handle.iBits;
    }
};

// The server tells of a dragon from much further away.
bool InPlayerGrid(const glm::vec3& aPosition, const bool aIsDragon = false) noexcept
{
    const TES* tes = TES::Get();
    return tes && GridCellCoords::IsCellInGridCell(GridCellCoords::CalculateGridCellCoords(aPosition.x, aPosition.y),
                                                    {tes->centerGridX, tes->centerGridY}, aIsDragon);
}

// The server may have said something about the place that this player has just left through a door. While they are
// between two places, nobody knows, so it counts.
bool AtPlayersPlace(World& aWorld, const GameId& acWorldSpaceId, const GameId& acCellId) noexcept
{
    const auto* pPlayer = PlayerCharacter::Get();
    if (!pPlayer->parentCell)
        return true;
    if (const auto* pWorldSpace = pPlayer->GetWorldSpace())
        return aWorld.GetModSystem().GetGameId(acWorldSpaceId) == pWorldSpace->formID;
    return !acWorldSpaceId && aWorld.GetModSystem().GetGameId(acCellId) == pPlayer->parentCell->formID;
}

bool NearPlayer(Actor* apActor, Actor* apPlayer) noexcept
{
    return apActor->parentCell && apActor->parentCell->IsAttached() &&
           (apActor->parentCell == apPlayer->parentCell ||
            (apPlayer->GetWorldSpace() && apActor->GetWorldSpace() == apPlayer->GetWorldSpace() && InPlayerGrid(apActor->position)));
}

bool CanPromptGuard(Actor* apGuard, Actor* apPlayer) noexcept
{
    if (!apPlayer || apGuard == apPlayer || apPlayer->IsDeleted() || apPlayer->IsDisabled() ||
        apPlayer->IsStillLoading() || !apPlayer->parentCell || !apPlayer->parentCell->IsAttached() ||
        apPlayer->IsDead() || apPlayer->actorState.IsBleedingOut())
        return false;

    if (apGuard->IsDeleted() || apGuard->IsDisabled() || apGuard->IsStillLoading() || !apGuard->GetNiNode() ||
        !NearPlayer(apGuard, apPlayer) || apGuard->GetExtension()->IsPlayer() || apGuard->IsDead() ||
        apGuard->actorState.IsBleedingOut() || apGuard->IsEssential() || apGuard->IsMount() || apGuard->IsDragon() ||
        apGuard->GetCommandingActor() || apGuard->GetCurrentScene() ||
        apGuard->extraData.Contains(ExtraDataType::AliasInstanceArray) || apGuard->extraData.HasQuestObjectAlias())
        return false;

    const auto factions = apGuard->GetFactions();
    return Gardner::GuardMember(factions) && !Gardner::PlayerFollower(factions);
}
}

Actor* CharacterService::ResolveRemotePlayer(uint32_t aPlayerId) const noexcept
{
    auto* player = PlayerCharacter::Get();
    if (!aPlayerId || !m_transport.IsOnline() || !player || !player->parentCell ||
        !player->parentCell->IsAttached() || player->IsStillLoading())
        return nullptr;
    auto view = m_world.view<RemoteAvatar, PlayerComponent, RemoteComponent, NetworkReplica, FormIdComponent>(entt::exclude<LocalComponent>);
    Actor* result = nullptr;
    for (auto entity : view)
    {
        if (view.get<PlayerComponent>(entity).Id != aPlayerId)
            continue;
        auto& avatar = view.get<RemoteAvatar>(entity);
        const auto id = view.get<NetworkReplica>(entity).RefId;
        if (result || !id || !Gardner::g_boundary.Current(avatar.Arrival.Session) ||
            id != view.get<RemoteComponent>(entity).CachedRefId || id != view.get<FormIdComponent>(entity).Id)
            return nullptr;
        auto* actor = Cast<Actor>(TESForm::GetById(id));
        if (!avatar.Matches(actor) || actor->formID != id || actor->IsDisabled() || actor->IsStillLoading() ||
            !actor->GetNiNode() || !NearPlayer(actor, player))
            return nullptr;
        result = actor;
    }
    return result;
}

Vector<Actor*> CharacterService::LoadedPlayers() const noexcept
{
    Vector<Actor*> result;
    auto* player = PlayerCharacter::Get();
    auto* ui = UI::Get();
    if (!m_transport.IsOnline() || !player || !player->parentCell || !player->parentCell->IsAttached() ||
        player->IsStillLoading() || !ui || ui->GetMenuOpen(BSFixedString("Loading Menu")) || ui->GetMenuOpen(BSFixedString("Main Menu")))
        return result;

    auto view = m_world.view<RemoteAvatar, PlayerComponent, RemoteComponent, NetworkReplica>(entt::exclude<LocalComponent>);
    for (auto entity : view)
    {
        auto& avatar = view.get<RemoteAvatar>(entity);
        const auto id = view.get<NetworkReplica>(entity).RefId;
        if (!Gardner::g_boundary.Current(avatar.Arrival.Session) || id != view.get<RemoteComponent>(entity).CachedRefId)
            continue;
        auto* actor = Cast<Actor>(TESForm::GetById(id));
        if (avatar.Matches(actor) && actor->formID == id && !actor->IsDisabled() && !actor->IsStillLoading() &&
            actor->GetNiNode() && NearPlayer(actor, player))
            result.push_back(actor);
    }
    return result;
}

CharacterService::CharacterService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_dispatcher(aDispatcher)
    , m_transport(aTransport)
{
    m_referenceAddedConnection = m_dispatcher.sink<ActorAddedEvent>().connect<&CharacterService::OnActorAdded>(this);
    m_referenceRemovedConnection = m_dispatcher.sink<ActorRemovedEvent>().connect<&CharacterService::OnActorRemoved>(this);
    m_bodyConnection = m_dispatcher.sink<ActorRemovedEvent>().connect<&CharacterService::RememberBody>(this);

    m_updateConnection = m_dispatcher.sink<UpdateEvent>().connect<&CharacterService::OnUpdate>(this);
    m_actionConnection = m_dispatcher.sink<ActionEvent>().connect<&CharacterService::OnActionEvent>(this);

    m_connectedConnection = m_dispatcher.sink<ConnectedEvent>().connect<&CharacterService::OnConnected>(this);
    // Before the bodies that this game made for others are gone
    m_linesEndConnection = m_dispatcher.sink<DisconnectedEvent>().connect<&CharacterService::EndLines>(this);
    m_disconnectedConnection = m_dispatcher.sink<DisconnectedEvent>().connect<&CharacterService::OnDisconnected>(this);

    m_assignCharacterConnection = m_dispatcher.sink<AssignCharacterResponse>().connect<&CharacterService::OnAssignCharacter>(this);
    m_characterSpawnConnection = m_dispatcher.sink<CharacterSpawnRequest>().connect<&CharacterService::OnCharacterSpawn>(this);
    m_referenceMovementSnapshotConnection = m_dispatcher.sink<ServerReferencesMoveRequest>().connect<&CharacterService::OnReferencesMoveRequest>(this);
    m_actionEventsConnection = m_dispatcher.sink<NotifyActionEvents>().connect<&CharacterService::OnNotifyActionEvents>(this);
    m_factionsConnection = m_dispatcher.sink<NotifyFactionsChanges>().connect<&CharacterService::OnFactionsChanges>(this);
    m_ownershipTransferConnection = m_dispatcher.sink<NotifyOwnershipTransfer>().connect<&CharacterService::OnOwnershipTransfer>(this);
    m_removeCharacterConnection = m_dispatcher.sink<NotifyRemoveCharacter>().connect<&CharacterService::OnRemoveCharacter>(this);

    m_mountConnection = m_dispatcher.sink<MountEvent>().connect<&CharacterService::OnMountEvent>(this);
    m_notifyMountConnection = m_dispatcher.sink<NotifyMount>().connect<&CharacterService::OnNotifyMount>(this);


    m_notifyRespawnConnection = m_dispatcher.sink<NotifyRespawn>().connect<&CharacterService::OnNotifyRespawn>(this);
    m_drawWeaponConnection = m_dispatcher.sink<NotifyDrawWeapon>().connect<&CharacterService::OnNotifyDrawWeapon>(this);
    m_beastFormChangeConnection = m_dispatcher.sink<BeastFormChangeEvent>().connect<&CharacterService::OnBeastFormChange>(this);

    m_addExperienceEventConnection = m_dispatcher.sink<AddExperienceEvent>().connect<&CharacterService::OnAddExperienceEvent>(this);
    m_syncExperienceConnection = m_dispatcher.sink<NotifySyncExperience>().connect<&CharacterService::OnNotifySyncExperience>(this);

    m_sceneConnection = m_dispatcher.sink<NotifySceneOffer>().connect<&CharacterService::OnSceneOffer>(this);
    m_dialogueEventConnection = m_dispatcher.sink<DialogueEvent>().connect<&CharacterService::OnDialogueEvent>(this);
    m_dialogueSyncConnection = m_dispatcher.sink<NotifyDialogue>().connect<&CharacterService::OnNotifyDialogue>(this);

    m_subtitleEventConnection = m_dispatcher.sink<SubtitleEvent>().connect<&CharacterService::OnSubtitleEvent>(this);
    m_subtitleSyncConnection = m_dispatcher.sink<NotifySubtitle>().connect<&CharacterService::OnNotifySubtitle>(this);

    m_worldChangedConnection = aDispatcher.sink<WorldChangedEvent>().connect<&CharacterService::OnWorldChangedEvent>(this);
    m_faceGenRemovedConnection = m_world.on_destroy<FaceGenComponent>().connect<&FaceGenSystem::OnRemoved>();
}

void CharacterService::DeleteRemoteEntityComponents(entt::entity aEntity) const noexcept
{
#if (!IS_MASTER)
    m_world.remove<ReplayedActionsDebugComponent>(aEntity);
#endif
    m_world.remove<FaceGenComponent, InterpolationComponent, RemoteAnimationComponent, RemoteComponent, CacheComponent, WaitingFor3D, PlayerComponent, RemoteAvatar>(aEntity);
}

void CharacterService::ReportDepartingKill(uint32_t aServerId, uint32_t aEpoch) const noexcept
{
    if (!m_transport.IsOnline())
        return;
    RequestDeathStateChange last{};
    last.Id = aServerId;
    last.OwnershipEpoch = aEpoch;
    last.IsDead = true;
    m_transport.Send(last);
    spdlog::info("Reported last NPC death {:X} before release at epoch {}", aServerId, aEpoch);
}

static bool DepartedDead(uint32_t aId) noexcept
{
    if (aId == 0x14 || !aId || aId >= 0xff000000u)
        return false;
    auto* actor = Cast<Actor>(TESForm::GetById(aId));
    return actor && !actor->IsDeleted() && !actor->GetExtension()->IsPlayer() && actor->IsDead();
}

void CharacterService::DeclineOwnership(const uint32_t aServerId, const uint32_t aOwnershipEpoch, const OwnershipReleaseReason aReason) const noexcept
{
    RequestOwnershipTransfer request{};
    request.ServerId = aServerId;
    request.OwnershipEpoch = aOwnershipEpoch;
    request.Reason = aReason;
    m_transport.Send(request);
}

// From here on this NPC belongs to this save alone, until it has been unloaded or, if two saves needed it, until one of
// them is done. It goes on from where its copy stands.
// Where a step of this save has just sent this copy, if the partner's one has not come after
Gardner::SentAway CharacterService::WhereSent(const entt::entity aEntity, Actor* apActor) const noexcept
{
    const auto* pMotion = m_world.try_get<InterpolationComponent>(aEntity);
    auto away = pMotion ? pMotion->SentAway : Gardner::SentAway{};
    const double now = m_transport.GetLastPollTime();
    const auto order = apActor->GetExtension()->MoveQueue.Take();
    away.Hear(order, now);
    away.Known = away.Counts(now);
    spdlog::info("Moves of copy {:X} until now: {}, another place {}, {} {} {} in {:X}, sent back {}, shown in {:X}", apActor->formID, order.Number,
                 away.Known, away.X, away.Y, away.Z, away.Space, away.Doubt, away.ShownSpace);
    return away;
}

// This game runs them from here on, so they go there now.
void CharacterService::GoWhereSent(Actor* apActor, const Gardner::SentAway& acAway) const noexcept
{
    if (!acAway.Known || !apActor->parentCell || apActor->IsDead() || apActor->IsDeleted() || apActor->IsDisabled())
        return;
    // Whoever may have been sent back stays where the partner's one is. The game can already have put them into the other house.
    const uint32_t cHere = apActor->GetWorldSpace() ? apActor->GetWorldSpace()->formID : apActor->parentCell->formID;
    if (acAway.Doubt && (!acAway.ShownSpace || acAway.ShownSpace == cHere))
        return;
    const glm::vec3 place = acAway.Doubt ? glm::vec3(acAway.ShownX, acAway.ShownY, acAway.ShownZ) : glm::vec3(acAway.X, acAway.Y, acAway.Z);
    auto* pSpace = TESForm::GetById(acAway.Doubt ? acAway.ShownSpace : acAway.Space);
    const auto grid = GridCellCoords::CalculateGridCellCoords(place.x, place.y);
    auto* pLand = Cast<TESWorldSpace>(pSpace);
    auto* pCell = pLand ? pLand->LoadCell(grid.X, grid.Y) : Cast<TESObjectCELL>(pSpace);
    // The same numbers mean another place in every house and land. Better to leave them here than to put them into the wrong one.
    if (!pCell)
    {
        spdlog::warn("Actor {:X} stays, nobody can tell where {} {} {} in {:X} is", apActor->formID, place.x, place.y, place.z, acAway.Space);
        return;
    }
    apActor->MoveTo(pCell, place);
    spdlog::info("Actor {:X} goes where this save has sent them, {} units are left", apActor->formID, glm::distance(glm::vec3(apActor->position), place));
}

void CharacterService::KeepOwn(const entt::entity aEntity, Actor* apActor, const Gardner::Encounter aReason) noexcept
{
    const bool apart = aReason == Gardner::Encounter::Apart;
    const auto away = apart ? WhereSent(aEntity, apActor) : Gardner::SentAway{};
    if (!apart)
        m_preserved[apActor->formID] = aReason;
    m_weaponDrawUpdates.erase(apActor->formID);
    InventoryService::CancelPending(m_world, aEntity);
    if (auto* pForm = m_world.try_get<FormIdComponent>(aEntity))
    {
        pForm->AwaitingReady = pForm->Apart = apart;
        if (apart)
            pForm->NextLifeCheck = std::chrono::steady_clock::now() + 10s;
        pForm->SharedInventory = pForm->DisposableInventory = false;
        pForm->Strike = {};
        pForm->OwnFightAt = 0;
        pForm->OwnSince = std::chrono::steady_clock::now();
        pForm->RouseAt = m_world.GetTick() + 500;
        pForm->ArmedAt = apActor->actorState.IsWeaponDrawn() ? m_world.GetTick() : 0;
    }
    apActor->GetExtension()->SetRemoteCorpse(false);
    apActor->GetExtension()->SetRemote(false);
    m_world.remove<DeathReview, LocalAnimationComponent, LocalComponent>(aEntity);
    DeleteRemoteEntityComponents(aEntity);
    spdlog::info("Actor {:X} goes its own way in this save, reason {}", apActor->formID, static_cast<uint8_t>(aReason));
    GoWhereSent(apActor, away);
}

// A partner's spell never raises a body of this save. Getting up would empty it, and nobody could lay it down again once this
// player has gone. It stays as it is, and the raised one is shown beside it until the spell ends. Somebody who simply lives in the
// partner's save falls like everybody else.
bool CharacterService::LeaveBody(const entt::entity aEntity, Actor* apActor, const bool aDeadThere, const bool aRaised, const uint32_t aRaiser) noexcept
{
    // One who still waits for a model gets their master as soon as they stand here, see UpdateSummoners.
    if (aRaised)
        m_world.get<RemoteComponent>(aEntity).SummonerId = aDeadThere ? 0 : aRaiser;
    if (m_world.all_of<PlayerComponent>(aEntity))
        return false;
    const uint32_t cServerId = m_world.get<RemoteComponent>(aEntity).Id;
    if (const auto* pReplica = m_world.try_get<NetworkReplica>(aEntity))
    {
        // The game may have seen no model of it yet.
        if (!apActor)
            apActor = Cast<Actor>(TESForm::GetById(pReplica->RefId));
        if (!apActor)
            return false;
        uint32_t own = pReplica->StandsFor;
        if (const auto it = m_besides.find(cServerId); !own && it != m_besides.end())
            own = it->second;
        // It gets up where it lay here. Skyrim takes the model of whoever comes back to life, and a copy without one counts as
        // gone. So this one makes way, and the server sends the one who is up, with what they carry and who their master is.
        if (!aDeadThere && apActor->IsDead())
        {
            const uint32_t cBody = apActor->formID;
            if (aRaised)
                m_risen[cServerId] = 0;
            spdlog::info("Body of copy {:X} gets up, asking for server id {:X} anew, raised {}", cBody, cServerId, aRaised);
            RemoveStandIn(aEntity);
            AskForStandIn(cServerId, own ? own : cBody);
            return true;
        }
        // This player's companions must not go for it, neither before it has its master, see UpdateSummoners, nor while the
        // master is out of sight.
        if (aRaised)
            apActor->GetExtension()->SetOutsider(!aDeadThere);
        if (!aDeadThere || !aRaised)
            return false;
        // The spell is over. Whoever lay here as a copy lies here again. Everybody else was only shown beside the body of this save.
        const auto* pOwn = own && !m_risen.contains(cServerId) ? Cast<Actor>(TESForm::GetById(own)) : nullptr;
        if (!pOwn || !pOwn->IsDead())
        {
            // The server says the same of a conjured creature that falls. That one leaves no body.
            if (m_risen.contains(cServerId))
                m_risen[cServerId] = m_world.GetTick();
            return false;
        }
        RemoveStandIn(aEntity);
        return true;
    }
    if (!apActor || aDeadThere || !aRaised || !apActor->IsDead() || apActor->GetExtension()->IsPlayer())
        return false;
    KeepOwn(aEntity, apActor, Gardner::Encounter::LocalDeath);
    // Somebody from the road comes without the number of the body here.
    if (apActor->IsTemporary())
        m_besides[cServerId] = apActor->formID;
    AskForStandIn(cServerId, apActor->formID);
    return true;
}

// The partner's game no longer runs this NPC and hands them to nobody. This player's own one goes on from where the copy
// stands, but not with a fight that only the partner was in.
void CharacterService::TakeBack(const entt::entity aEntity, Actor* apActor, const uint64_t aSessionEnd) const noexcept
{
    const auto now = aSessionEnd ? aSessionEnd : m_world.GetTick();
    const auto away = WhereSent(aEntity, apActor);
    auto* pForm = m_world.try_get<FormIdComponent>(aEntity);
    const auto* pCopy = m_world.try_get<RemoteComponent>(aEntity);
    const bool ready = pForm && pCopy && !apActor->IsDeleted() && !apActor->IsStillLoading() && !apActor->IsDead() && !apActor->IsDragon();
    auto* pTarget = ready && apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr;
    if (pTarget && pTarget->GetExtension()->IsPlayer() &&
        !(pTarget == PlayerCharacter::Get() &&
          (pForm->Hunts || Gardner::FightsOn(pCopy->WeaponDrawn, Gardner::Fights(pForm->Want.Kind), pForm->Strike.At, pForm->OwnFightAt, now))))
    {
        apActor->StopCombat();
        spdlog::info("Ended leftover pursuit by actor {:X} that no other game runs any more", apActor->formID);
    }
    if (pForm)
    {
        pForm->OwnFightAt = 0;
        pForm->OwnSince = std::chrono::steady_clock::now();
        pForm->RouseAt = now + 500;
        // StoryService puts the weapon away later, but nothing of it runs without a server.
        const bool armed = apActor->actorState.IsWeaponDrawn();
        pForm->ArmedAt = armed && !aSessionEnd ? now : 0;
        if (armed && aSessionEnd && ready && apActor->GetNiNode() && !apActor->IsInCombat() && !apActor->actorState.IsBleedingOut())
            apActor->SetWeaponDrawnEx(false);
    }
    apActor->GetExtension()->SetRemote(false);
    GoWhereSent(apActor, away);
}

// People get up when they are moved, and nobody minds.
static bool IsCreature(const Actor* apActor) noexcept
{
    AnimationVariables own;
    apActor->SaveAnimationVariables(own);
    return own.GraphKey != Gardner::HumanGraph::m_key;
}

static bool SleepsInLair(World& aWorld, Actor* apActor) noexcept
{
    const auto* pSleep = aWorld.ctx().at<PapyrusService>().Get("Actor", "GetSleepState");
    return pSleep && apActor->GetNiNode() && PapyrusFunction<int32_t, Actor>(pSleep)(apActor) != 0 && IsCreature(apActor);
}

void CharacterService::ReconcileActorData(
    const entt::entity aEntity, Actor* apActor, const uint32_t aOwnershipEpoch, const ActorData& acActorData, const bool aApplyInventory, const bool aIsLocalOwner) noexcept
{
    if (auto* pWaitingFor3D = m_world.try_get<WaitingFor3D>(aEntity))
    {
        pWaitingFor3D->SpawnRequest.InitialActorValues = acActorData.InitialActorValues;
        pWaitingFor3D->SpawnRequest.InventoryContent = acActorData.InitialInventory;
        pWaitingFor3D->SpawnRequest.IsDead = acActorData.IsDead;
        pWaitingFor3D->SpawnRequest.IsWeaponDrawn = acActorData.IsWeaponDrawn;
        pWaitingFor3D->SpawnRequest.OwnershipEpoch = aOwnershipEpoch;
        // The server's inventory already contains them
        pWaitingFor3D->PendingEquipmentChanges.clear();
    }

    if (!apActor)
        return;

    apActor->SetActorValues(acActorData.InitialActorValues);

    if (aApplyInventory)
    {
        const auto* pReplica = m_world.try_get<NetworkReplica>(aEntity);
        InventoryService::BindInventory(m_world, aEntity, apActor, acActorData.InitialInventory, pReplica && pReplica->RefId == apActor->formID);
    }

    apActor->GetExtension()->SetRemoteCorpse(acActorData.IsDead);
    if (apActor->IsDead() != acActorData.IsDead)
    {
        if (acActorData.IsDead)
        {
            spdlog::info("Killing actor {:X} to match server state, local owner: {}", apActor->formID, aIsLocalOwner);
            apActor->Kill();
        }
        // Respawn resets the reference, which re-rolls leveled actors and reloads their 3D. The owner would
        // rediscover it as a new actor, so keep the local death and let the death state sync report it.
        else if (aIsLocalOwner)
            spdlog::warn("Keeping actor {:X} dead although the server has it alive", apActor->formID);
        else
        {
            spdlog::info("Respawning actor {:X} to match server state", apActor->formID);
            apActor->Respawn();
        }
    }

    // Native death and bleedout can lag behind the authoritative state by
    // several frames. A forced draw interrupts the fall or get-up animation.
    if (acActorData.IsDead || apActor->IsDead() || apActor->actorState.IsBleedingOut())
    {
        m_weaponDrawUpdates.erase(apActor->formID);
        return;
    }

    if (aIsLocalOwner)
    {
        // A remote draw correction may still be queued when an ownership grant arrives.
        m_weaponDrawUpdates.erase(apActor->formID);

        // An enemy who lies in its lair can't draw, and its game would try again in every frame. It draws when its fight begins.
        if (apActor->actorState.IsWeaponDrawn() != acActorData.IsWeaponDrawn && !(acActorData.IsWeaponDrawn && SleepsInLair(m_world, apActor)))
            apActor->SetWeaponDrawnEx(acActorData.IsWeaponDrawn);
    }
    else
        m_weaponDrawUpdates[apActor->formID] = {acActorData.IsWeaponDrawn};
}

static bool EligibleEncounter(Actor* apActor) noexcept
{
    if (!apActor || apActor == PlayerCharacter::Get() || apActor->IsTemporary() || apActor->GetExtension()->IsPlayer())
        return false;
    const auto* pPick = apActor->GetLeveledPick();
    // Some animals and skeletons are not rolled. A mod can have made somebody special of one of them.
    const auto* pBase = Cast<TESNPC>(apActor->baseForm);
    const bool plain = pPick ? !pPick->actorData.IsEssential() :
        pBase && !pBase->actorData.IsEssential() && !pBase->actorData.IsUnique() && Gardner::CommonKill(apActor->formID, !apActor->GetWorldSpace(), false);
    return plain && !apActor->IsEssential() && !apActor->IsMount() &&
           !apActor->IsDragon() && !apActor->GetCommandingActor() && !apActor->extraData.Contains(ExtraDataType::AliasInstanceArray) &&
           !apActor->extraData.HasQuestObjectAlias() &&
           !Gardner::GuardMember(apActor->GetFactions());
}

static void ReviewWildCatchup(World& aWorld, entt::entity aEntity, Actor* apActor, uint32_t aId, uint32_t aEpoch,
                              const GameId& acPick, const Inventory& acInventory, bool aRestoredOwner) noexcept
{
    if (!Gardner::WildEncounter(acPick) || !EligibleEncounter(apActor))
        return;
    if (const auto* pPick = apActor->GetLeveledPick(); !pPick || aWorld.GetModSystem().GetGameId(acPick) != pPick->formID)
        return;
    aWorld.emplace_or_replace<DeathReview>(aEntity, DeathReview{Gardner::g_boundary.Capture(), aId, aEpoch,
        std::chrono::steady_clock::now(), Gardner::WildRemains(acPick, acInventory), false, aRestoredOwner});
}

std::string CharacterService::EncounterStatus() const noexcept
{
    size_t localDead{}, sharedDead{}, waiting{}, shared{}, bodies{}, apart{};
    for (const auto& [id, reason] : m_preserved)
    {
        localDead += reason == Gardner::Encounter::LocalDeath;
        sharedDead += reason == Gardner::Encounter::EarlierDeath;
        waiting += reason == Gardner::Encounter::Unresolved;
        if (reason != Gardner::Encounter::PreexistingTemporary)
            spdlog::info("Encounter report reference {:X}, local reason {}", id, static_cast<unsigned>(reason));
    }
    const auto view = m_world.view<FormIdComponent>(entt::exclude<ObjectComponent, PlayerComponent>);
    for (const auto entity : view)
    {
        const auto& form = view.get<FormIdComponent>(entity);
        waiting += form.AwaitingReady && !form.Apart;
        apart += form.Apart;
        if (form.Id == 0x14 || !m_world.any_of<LocalComponent, RemoteComponent>(entity))
            continue;
        if (auto* pActor = Cast<Actor>(TESForm::GetById(form.Id)); pActor && !pActor->IsDeleted() && !pActor->IsStillLoading())
        {
            ++shared;
            bodies += pActor->IsDead();
            spdlog::info("Encounter report shared {:X}, dead {}, enabled {}, owner {}, loot {}", form.Id, pActor->IsDead(),
                         !pActor->IsDisabled(), m_world.all_of<LocalComponent>(entity), form.SharedInventory);
        }
    }
    return fmt::format("{} linked NPCs, {} dead. Separate histories: {} dead here, {} dead there. {} go their own way for now. {} waiting. "
                       "Details in local log.", shared, bodies, localDead, sharedDead, apart, waiting);
}

bool CharacterService::CanAssociate(FormIdComponent* apBinding, Actor* apActor, const bool aServerDead, const bool aDiedInSession, const ActorValues& acValues) const noexcept
{
    if (!apActor || apActor == PlayerCharacter::Get() || apActor->IsTemporary() || IsLocalOnly(apActor->formID))
        return false;

    // A door transition or a pending leveled rebuild can leave a reference briefly
    // unavailable. Never make a temporary loading condition a permanent local phase.
    if (apActor->IsDisabled() || apActor->IsDeleted() || apActor->IsStillLoading() || !apActor->parentCell)
    {
        // A partner's companion may stand somewhere else in this save. Record where, to learn how often that happens.
        if (!apBinding)
        {
            const auto* pSaved = apActor->GetSaveParentCell();
            spdlog::info("Partner's actor {:X} is not here, cell {:X} saved cell {:X} disabled {} deleted {} loading {}", apActor->formID,
                         apActor->parentCell ? apActor->parentCell->formID : 0, pSaved ? pSaved->formID : 0,
                         apActor->IsDisabled(), apActor->IsDeleted(), apActor->IsStillLoading());
        }
        return false;
    }
    const bool dead = apActor->IsDead();
    const bool ordinary = !dead && aServerDead && aDiedInSession && EligibleEncounter(apActor) && !m_world.GetStoryService().TooEarly(apActor) &&
                          !(apBinding && apBinding->Waited);
    const bool late = !dead && aServerDead && aDiedInSession && !ordinary && apBinding && m_world.GetStoryService().FallsLate(apActor, *apBinding);
    const auto it = acValues.ActorValuesList.find(Gardner::kHealth);
    const bool hasHealth = it != acValues.ActorValuesList.end();
    const auto reason = Gardner::FirstAssociation(false, false, dead, aServerDead, hasHealth, hasHealth ? it->second : 0.f,
                                                   aDiedInSession, ordinary || late);
    // Lethal damage and death confirmation travel separately. A guest can
    // enter between them, so ask again before committing to a local history.
    if (reason == Gardner::Encounter::Unresolved)
    {
        // Quick retries cover a lethal hit in flight. A longer bleedout is checked every two seconds until it ends.
        if (apBinding && apBinding->PendingLifeSamples < 12)
            ++apBinding->PendingLifeSamples;
        else if (apBinding)
            apBinding->NextLifeCheck = std::chrono::steady_clock::now() + 2s;
        return false;
    }
    if (reason == Gardner::Encounter::Shared)
    {
        if (apBinding)
            apBinding->PendingLifeSamples = 0;
        if (aServerDead && !dead)
            spdlog::info("Catching up confirmed encounter death {:X} on entry", apActor->formID);
        return true;
    }

    // An unavailable or differently phased reference cannot supply a cooperative kill witness.
    if (m_preserved.size() < 2048)
        m_preserved.emplace(apActor->formID, reason);
    spdlog::info("Keeping encounter {:X} local on association, reason {}", apActor->formID, static_cast<uint8_t>(reason));

    // Nobody misses anything if only this save has a body. The partner's one appears beside it.
    if (reason == Gardner::Encounter::EarlierDeath && !m_conflictNotified)
    {
        m_conflictNotified = true;
        NotifyChatMessageBroadcast local;
        local.MessageType = kLocalChat;
        local.PlayerName = "Gardner (private)";
        local.ChatMessage = "An NPC is already dead in the shared world. Your encounter stays local. No shared credit. See /encounters.";
        m_dispatcher.trigger(local);
    }
    return false;
}

bool CharacterService::HasNpcReplica(uint32_t aRef, uint32_t aServer, uint32_t aEpoch) const noexcept
{
    const auto entity = Utils::FindEntityByServerId(aServer);
    if (!entity || !m_world.all_of<NetworkReplica, RemoteComponent>(*entity) ||
        m_world.any_of<LocalComponent, PlayerComponent>(*entity))
        return false;
    const auto& remote = m_world.get<RemoteComponent>(*entity);
    return aEpoch && remote.OwnershipEpoch == aEpoch && remote.CachedRefId == aRef && aRef >= 0xFF000000 &&
           m_world.get<NetworkReplica>(*entity).RefId == aRef;
}

// Everybody around who has a mind for a fight, whoever it is with. This player has none, their hands do it.
static Vector<Actor*> Fighters(const Actor* apOther) noexcept
{
    Vector<Actor*> fighters;
    const auto* pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        auto* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (pActor && pActor != apOther && pActor != PlayerCharacter::Get() && pActor->pCombatController && !pActor->IsDeleted() &&
            !pActor->IsDisabled() && !pActor->IsDead())
            fighters.push_back(pActor);
    }
    return fighters;
}

// Whether anybody goes for them. Skyrim ends a fight with its next look at it, so only a later question tells whether that is done.
static bool EndFightsWith(const Actor* apActor, const bool aAsk) noexcept
{
    bool fought = false;
    for (auto* pFighter : Fighters(apActor))
    {
        if (pFighter->GetCombatTarget() != apActor)
            continue;
        if (aAsk && pFighter->GetNiNode() && !pFighter->IsStillLoading())
            pFighter->StopCombat();
        fought = true;
    }
    return fought;
}

// Takes a body of this session out of the world. If somebody may still go for it, it stays until they have let go, see
// Gardner/Farewell.h. That is always so for a partner's figure, because its enemies have often been stopped just before. True if the
// body is gone at once.
bool CharacterService::TakeAway(Actor* apActor) const noexcept
{
    auto* pExtension = apActor->GetExtension();
    if (pExtension->IsLeaving())
        return false;
    const uint32_t handle = apActor->GetHandle().handle.iBits;
    const auto now = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    // Nobody has looked since a loading screen or a hitch began, and no enemy has thought in that time.
    const bool calm = now - m_foughtAt >= 5000 && now < m_nextFightLook + 1000;
    if (!handle || ((!pExtension->IsPlayer() || calm) && Fighters(apActor).empty()))
    {
        pExtension->SetLeaving(); // the game may still name it once
        apActor->Delete();
        return true;
    }
    // Nobody runs it any more, nobody notices it and nobody can use it.
    pExtension->SetRemote(true);
    pExtension->SetOutsider(true);
    pExtension->SetLeaving();
    auto& leaving = m_leaving.emplace_back();
    leaving.Handle = handle;
    leaving.Load = Gardner::g_boundary.Load();
    leaving.Fought = EndFightsWith(apActor, true);
    return false;
}

void CharacterService::SeeThemOff() noexcept
{
    // The numbers belong to somebody else in another save.
    const uint64_t load = Gardner::g_boundary.Load();
    std::erase_if(m_leaving, [load](const auto& acOne) { return acOne.Load != load; });
    const auto now = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    const auto* pUI = UI::Get();
    const bool paused = !pUI || pUI->numPausesGame;
    // Whoever has fought here a moment ago may still know a partner's figure. Nobody thinks while the game stands still, so that time
    // doesn't count.
    if (now >= m_nextFightLook)
    {
        if (paused || (m_nextFightLook && now >= m_nextFightLook + 1000) || !Fighters(nullptr).empty())
            m_foughtAt = now;
        m_nextFightLook = now + 100;
    }
    if (m_leaving.empty())
        return;

    for (auto it = m_leaving.begin(); it != m_leaving.end();)
    {
        auto* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(it->Handle));
        if (!pActor || pActor->IsDeleted() || !pActor->GetExtension()->IsLeaving())
        {
            it = m_leaving.erase(it);
            continue;
        }
        const bool ask = now >= it->AskAt;
        const bool fought = !paused && EndFightsWith(pActor, ask);
        if (ask)
            it->AskAt = now + 250;
        it->Fought += fought;
        const auto step = it->Wait.Look(now, fought, paused);
        if (step == Gardner::Farewell::Step::Insist)
        {
            spdlog::warn("Somebody still goes for {:X}, which has to leave", pActor->formID);
            if (const auto* pAlarm = m_world.ctx().at<PapyrusService>().Get("Actor", "StopCombatAlarm"))
                PapyrusFunction<void, Actor>{pAlarm}(pActor);
        }
        if (step != Gardner::Farewell::Step::Go)
        {
            ++it;
            continue;
        }
        spdlog::info("Network replica {:X} is gone, somebody went for it in {} updates", pActor->formID, it->Fought);
        pActor->Delete();
        it = m_leaving.erase(it);
    }
}

bool CharacterService::DeleteReplica(const entt::entity aEntity, Actor* apActor) const noexcept
{
    const auto* pReplica = m_world.try_get<NetworkReplica>(aEntity);
    if (auto* avatar = m_world.try_get<RemoteAvatar>(aEntity); avatar && !avatar->Matches(apActor))
    {
        // Suppress all cleanup on a recycled id, including clearing its flags.
        m_world.remove<NetworkReplica>(aEntity);
        return true;
    }
    if (!apActor || !pReplica || !Gardner::ReplicaMayBeDeleted(apActor->formID, pReplica->RefId))
        return false;
    spdlog::info("Removing network replica {:X}", apActor->formID);
    m_world.remove<NetworkReplica>(aEntity);
    // One who stays for another moment is nobody any more whom this game would look after or offer to the others.
    if (!TakeAway(apActor))
        m_world.remove<FormIdComponent, EarlyAnimationBufferComponent, CacheComponent>(aEntity);
    return true;
}

// Whether this one on the way here is a partner's who stands in for this player's own, and not beside them
static bool WaitsInsteadOf(World& aWorld, const WaitingFor3D& acWaiting, const uint32_t aFormId) noexcept
{
    const auto& spawn = acWaiting.SpawnRequest;
    return aFormId && spawn.StandsFor && !spawn.Beside && aWorld.GetModSystem().GetGameId(spawn.StandsFor) == aFormId;
}

void CharacterService::OnActorAdded(const ActorAddedEvent& acEvent) noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(acEvent.FormId));

    if (!pActor || pActor->GetExtension()->IsLeaving())
        return;
    // Somebody new has no rebuild under way, and no fight for which they keep their own look. Both can still be noted on them from
    // before another save was loaded, and would never end.
    pActor->GetExtension()->Reconciliation = ActorExtension::ReconciliationStage::None;
    pActor->GetExtension()->SetKeepsLook(false);

    if (acEvent.FormId == 0x14)
    {
        pActor->GetExtension()->SetPlayer(true);
    }
    if (NoteBrood(pActor))
        return;

    // The real one is here now. Nobody is here twice, except a companion whom a partner has as well.
    const auto replicas = m_world.view<NetworkReplica>();
    const auto standIn = std::find_if(std::begin(replicas), std::end(replicas), [replicas, &acEvent](entt::entity entity)
    {
        const auto& replica = replicas.get<NetworkReplica>(entity);
        return replica.StandsFor == acEvent.FormId && !replica.Beside;
    });
    if (standIn != std::end(replicas))
        RemoveStandIn(*standIn);

    entt::entity entity;

    const auto view = m_world.view<RemoteComponent>();
    const auto it = std::find_if(
        std::begin(view), std::end(view),
        [this, &acEvent, view, pActor](entt::entity entity)
        {
            auto& remoteComponent = view.get<RemoteComponent>(entity);
            if (remoteComponent.CachedRefId != acEvent.FormId)
                return false;
            auto* avatar = m_world.try_get<RemoteAvatar>(entity);
            return !avatar || (Gardner::g_boundary.Current(avatar->Arrival.Session) && avatar->Matches(pActor));
        });

    if (it != std::end(view))
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(acEvent.FormId));
        pActor->GetExtension()->SetRemote(true);

        entity = *it;
    }
    else
    {
        if (pActor->GetExtension()->IsRemotePlayer())
            return;
        // Whoever was a copy in a session that is over may still count as one, and Skyrim would not let them move. Nobody but
        // this game runs them now.
        if (!pActor->IsTemporary() && pActor->GetExtension()->IsRemote())
        {
            spdlog::info("Actor {:X} is no longer the copy it was before", acEvent.FormId);
            pActor->GetExtension()->SetRemote(false);
        }
        entity = m_world.create();
    }

    auto& form = m_world.emplace_or_replace<FormIdComponent>(entity, acEvent.FormId);
    // Without a server nobody asks for them, and this player already sees them.
    if (!m_transport.IsOnline())
        form.OwnSince = std::chrono::steady_clock::now();
    m_world.emplace_or_replace<EarlyAnimationBufferComponent>(entity);

    ProcessNewEntity(entity);
}

// The game fills a place again some days after everybody has left it, sooner with some mods. Whoever has seen the bodies there
// can tell that this has happened.
void CharacterService::RememberBody(const ActorRemovedEvent& acEvent) noexcept
{
    if (const uint64_t save = Gardner::g_boundary.Load(); m_bodiesOf != save)
    {
        m_bodies.clear();
        m_bodiesOf = save;
    }
    if (DepartedDead(acEvent.FormId))
        m_bodies.insert(acEvent.FormId);
    else
        m_bodies.erase(acEvent.FormId);
}

void CharacterService::OnActorRemoved(const ActorRemovedEvent& acEvent) noexcept
{
    auto* pRemoved = Cast<Actor>(TESForm::GetById(acEvent.FormId));
    if (pRemoved)
        pRemoved->GetExtension()->Reconciliation = ActorExtension::ReconciliationStage::None;

    m_pendingLeveledConforms.erase(acEvent.FormId);
    m_preserved.erase(acEvent.FormId);
    m_weaponDrawUpdates.erase(acEvent.FormId);
    m_broods.erase(acEvent.FormId);
    if (m_surplus.erase(acEvent.FormId))
        return;

    auto view = m_world.view<FormIdComponent>();
    const auto entityIt = std::find_if(view.begin(), view.end(), [view, formId = acEvent.FormId](auto aEntity) { return view.get<FormIdComponent>(aEntity).Id == formId; });

    if (entityIt == view.end())
    {
        if (!pRemoved || !pRemoved->GetExtension()->IsLeaving())
            spdlog::error("Actor to remove not found in form ids map {:X}", acEvent.FormId);
        return;
    }

    const auto cId = *entityIt;

    auto& formIdComponent = view.get<FormIdComponent>(cId);
    if (m_transport.IsOnline() && m_world.all_of<RemoteAvatar, PlayerComponent, RemoteComponent, NetworkReplica>(cId) &&
        !m_world.all_of<LocalComponent>(cId) && m_world.get<NetworkReplica>(cId).RefId == acEvent.FormId)
    {
        const auto& remote = m_world.get<RemoteComponent>(cId);
        const auto session = m_world.get<RemoteAvatar>(cId).Arrival.Session;
        if (remote.CachedRefId == acEvent.FormId && Gardner::g_boundary.Current(session) && m_lostPlayers.size() < 32)
            m_lostPlayers[remote.Id] = {remote.OwnershipEpoch, m_world.GetTick(), 0, session};
    }
    InventoryService::CancelPending(m_world, *entityIt);
    // Whoever stands still until this save's quest is ready is out of sight now. A quest may send for them before they are seen
    // again, and Skyrim does not let a copy move.
    if (std::exchange(formIdComponent.Waits, false))
        if (auto* pActor = Cast<Actor>(TESForm::GetById(acEvent.FormId)))
            pActor->GetExtension()->SetRemote(false);
    CancelServerAssignment(*entityIt, formIdComponent.Id);

    m_world.remove<EarlyAnimationBufferComponent, CacheComponent, NetworkReplica>(cId);

    if (m_world.all_of<FormIdComponent>(cId))
        m_world.remove<FormIdComponent>(cId);

    if (m_world.orphan(cId))
        m_world.destroy(cId);

    spdlog::info("Actor removed, form id: {:X}", acEvent.FormId);
}

void CharacterService::OnUpdate(const UpdateEvent& acUpdateEvent) noexcept
{
    UpdateScenePause();
    UpdateLines();
    UpdateLastRide();
    UpdateGuardRecovery();
    SettleObserverFights();
    WatchCopies();
    SettleOutsiders();
    SettleGuests();
    SettleGarrisons();
    TendBroods();
    HideDoubles();
    RetryReadyActors();
    RunSpawnUpdates();
    UpdateSummoners();
    RunLocalUpdates();
    RunFactionsUpdates();
    RunRemoteUpdates();
    TakeReins();
    ReturnHorse();
    SeeThemOff();
    RunExperienceUpdates();
    ApplyCachedWeaponDraws(acUpdateEvent);
    ProcessLeveledConforms();
}

void CharacterService::OnConnected(const ConnectedEvent& acConnectedEvent) const noexcept
{
    // Go through all the forms that were previously detected
    auto view = m_world.view<FormIdComponent>(entt::exclude<ObjectComponent>);
    Vector<entt::entity> entities(view.begin(), view.end());

    for (auto entity : entities)
    {
        auto& formIdComponent = m_world.get<FormIdComponent>(entity);
        // Somebody whom a quest of this save has made can stand here already. They are offered to the party a moment later, as soon as
        // the server knows this player: only then it can tell whether the party has gone on with the very same one meanwhile. A beast
        // or a body has no such mark, and what is left of a partner's one is nobody's.
        if (formIdComponent.Id >= 0xFF000000)
        {
            auto* pMade = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
            if (pMade && !pMade->GetExtension()->IsPlayer() && !pMade->GetExtension()->IsReplica() && !pMade->GetExtension()->IsLeaving() &&
                !pMade->IsMount() && !pMade->IsDragon() && !pMade->IsDead() && !pMade->GetCommandingActor() && !m_world.all_of<NetworkReplica>(entity))
            {
                formIdComponent.AwaitingReady = true;
                formIdComponent.NextLifeCheck = std::chrono::steady_clock::now() + 2s;
                continue;
            }
            m_preserved.emplace(formIdComponent.Id, Gardner::Encounter::PreexistingTemporary);
            m_world.remove<EarlyAnimationBufferComponent>(entity); // no assignment will ever pick these up
            continue;
        }

        ProcessNewEntity(entity);
    }
}

void CharacterService::OnDisconnected(const DisconnectedEvent& acDisconnectedEvent) noexcept
{
    m_menuPaused = m_worldPaused = false;
    m_offers.clear();
    m_preserved.clear();
    m_lostPlayers.clear();
    m_doubles.clear();
    m_squads.clear();
    m_guardRecovery.clear();
    m_nextGuardCheck = 0;
    m_nextObserverCheck = 0;
    m_nextCopyCheck = m_nextCopyReport = 0;
    m_nextOutsiderCheck = 0;
    m_nextGarrisonCheck = 0;
    m_besides.clear();
    m_risen.clear();
    m_nextBroodCheck = 0;
    m_broods.clear();
    // The numbers belong to somebody else in another save.
    if (acDisconnectedEvent.ChangedSave)
        m_surplus.clear();
    m_nextSummonCheck = 0;
    m_conflictNotified = false;
    m_ride = {};
    m_weaponDrawUpdates.clear();
    m_cachedExperience = 0.f;
    auto remoteView = m_world.view<FormIdComponent, RemoteComponent>();
    if (!acDisconnectedEvent.WasOnline || acDisconnectedEvent.ChangedSave)
    {
        m_pendingLeveledConforms.clear();
        // Another save is not touched, only the mark of a copy goes. It would hold this person until they come into sight, and
        // a quest may send for them or let them die before that. A temporary one is somebody else in every save.
        for (auto entity : remoteView)
        {
            auto* pActor = Cast<Actor>(TESForm::GetById(remoteView.get<FormIdComponent>(entity).Id));
            if (pActor && !pActor->IsTemporary())
                pActor->GetExtension()->SetRemote(false);
        }
        return;
    }
    for (auto entity : remoteView)
    {
        auto& formIdComponent = remoteView.get<FormIdComponent>(entity);

        auto pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
        if (!pActor)
            continue;

        if (m_world.all_of<RemoteAvatar>(entity))
            continue;
        TakeBack(entity, pActor, acDisconnectedEvent.Tick);
        if (!m_world.all_of<NetworkReplica>(entity))
            m_world.GetStoryService().RouseLater(formIdComponent.Id);
    }

    auto replicas = m_world.view<NetworkReplica>();
    Vector<entt::entity> created(replicas.begin(), replicas.end());
    for (const auto entity : created)
    {
        const auto* pReplica = m_world.try_get<NetworkReplica>(entity);
        auto* pActor = pReplica ? Cast<Actor>(TESForm::GetById(pReplica->RefId)) : nullptr;
        if (pReplica && !KeepHorse(pActor))
            DeleteReplica(entity, pActor);
    }

    // Whoever is switched off comes back with the next updates. The game may not even have carried that out yet.
    for (const auto& [formId, pickFormId] : m_pendingLeveledConforms)
    {
        if (auto* pActor = Cast<Actor>(TESForm::GetById(formId)))
            pActor->GetExtension()->Reconciliation = ActorExtension::ReconciliationStage::None;
    }

    m_pendingLeveledConforms.clear();
}

// The horse under this player. The game doesn't tell when a save is loaded in the saddle, so this is the nearest one within the
// reach that the server allows a rider.
static Actor* RiddenHorse(World& aWorld) noexcept
{
    auto* const pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || pPlayer->IsStillLoading())
        return nullptr;
    AnimationVariables variables;
    pPlayer->SaveAnimationVariables(variables);
    if (Gardner::ReadPose(variables) != Gardner::Pose::Mounted)
        return nullptr;

    Actor* pHorse = nullptr;
    float nearest = 200.f * 200.f;
    const auto view = aWorld.view<FormIdComponent>();
    for (const auto entity : view)
    {
        auto* const pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id));
        if (!pActor || !pActor->IsMount() || pActor->IsDead())
            continue;
        const glm::vec3 between = pActor->position - pPlayer->position;
        if (const float distance = glm::dot(between, between); distance <= nearest)
        {
            pHorse = pActor;
            nearest = distance;
        }
    }
    return pHorse;
}

void CharacterService::OnAssignCharacter(const AssignCharacterResponse& acMessage) noexcept
{
    spdlog::info("Received for cookie {:X}, server id {:X}", acMessage.Cookie, acMessage.ServerId);

    auto view = m_world.view<WaitingForAssignmentComponent>();
    const auto itor = std::find_if(std::begin(view), std::end(view), [view, cookie = acMessage.Cookie](auto entity) { return view.get<WaitingForAssignmentComponent>(entity).Cookie == cookie; });

    if (itor == std::end(view))
    {
        spdlog::warn("Never found requested cookie: {}", acMessage.Cookie);
        return;
    }

    const auto cEntity = *itor;
    const auto waiting = view.get<WaitingForAssignmentComponent>(cEntity);

    m_world.remove<WaitingForAssignmentComponent>(cEntity);
#if (!IS_MASTER)
    m_world.remove<ReplayedActionsDebugComponent>(cEntity);
#endif

    if (waiting.Cancelled)
    {
        if (Gardner::ReportDepartingKill(acMessage.Owner, acMessage.OwnershipEpoch, acMessage.IsDead, waiting.LeftDead))
            ReportDepartingKill(acMessage.ServerId, acMessage.OwnershipEpoch);
        if (acMessage.Owner)
            DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch);

        if (m_world.valid(cEntity))
            m_world.destroy(cEntity);

        return;
    }

    if (acMessage.Elsewhere)
    {
        // A partner has this NPC with them in another place, for example on a quest of their own, or both saves need
        // them. Pulling mine over could take it from where this player's quest needs it. Mine lives on here until the
        // two can really meet.
        if (auto* pForm = m_world.try_get<FormIdComponent>(cEntity))
        {
            auto* pOwn = Cast<Actor>(TESForm::GetById(pForm->Id));
            if (acMessage.IsDead && pOwn && !pOwn->IsDead() && !pOwn->IsDisabled() && !pOwn->IsDeleted() && !pOwn->IsStillLoading() &&
                m_world.GetStoryService().FallsLate(pOwn, *pForm))
                m_world.GetStoryService().FallNow(cEntity, pOwn, acMessage.KillerPlayerId);
            else
                spdlog::info("Actor {:X} is busy with a partner, keeping this one", pForm->Id);
            pForm->AwaitingReady = true;
            // A body goes nowhere. Only somebody who fell while each game had its own stays apart from the partner's one.
            pForm->Apart |= !pOwn || !pOwn->IsDead();
            pForm->ApartFrom = acMessage.ServerId;
            pForm->NextLifeCheck = std::chrono::steady_clock::now() + 10s;
        }
        m_world.remove<EarlyAnimationBufferComponent, CacheComponent>(cEntity);
        return;
    }

    if (acMessage.OwnershipEpoch == 0)
    {
        spdlog::warn("Ignored assignment for actor {:X} because the server returned an invalid ownership epoch", acMessage.ServerId);
        return;
    }

    const auto formIdComponent = m_world.try_get<FormIdComponent>(cEntity);
    if (!formIdComponent)
    {
        if (acMessage.Owner)
            DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch);

        if (m_world.valid(cEntity))
            m_world.destroy(cEntity);

        spdlog::warn("Discarded assignment for actor {:X} because the local entity no longer has a form", acMessage.ServerId);
        return;
    }

    Actor* pActor = Cast<Actor>(TESForm::GetById(formIdComponent->Id));
    if (!pActor)
    {
        if (acMessage.Owner)
            DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch);

        spdlog::warn("Discarded assignment for actor {:X} because form {:X} is unavailable", acMessage.ServerId, formIdComponent->Id);
        m_world.destroy(cEntity);
        return;
    }

    const bool restored = acMessage.Owner && acMessage.DiedInSession && acMessage.IsDead;
    const bool catchup = acMessage.DiedInSession && acMessage.IsDead && !pActor->IsDead();
    if ((!acMessage.Owner || restored) && !CanAssociate(formIdComponent, pActor, acMessage.IsDead, acMessage.DiedInSession, acMessage.AllActorValues))
    {
        if (restored)
            DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch);
        ShowBesideBody(acMessage.ServerId, pActor->formID, acMessage.IsDead);
        formIdComponent->AwaitingReady = !IsLocalOnly(pActor->formID) && !pActor->IsDeleted();
        m_world.remove<EarlyAnimationBufferComponent, CacheComponent>(cEntity);
        return;
    }

    // This player got on while the question was under way. The partner's horse can stand anywhere, so ask once more as its rider.
    if (!acMessage.Owner && !acMessage.IsDead && !waiting.Ridden && pActor->IsMount() && RiddenHorse(m_world) == pActor)
    {
        spdlog::info("Horse {:X} has a rider by now, asking again", pActor->formID);
        formIdComponent->AwaitingReady = true;
        formIdComponent->NextLifeCheck = {};
        m_world.remove<EarlyAnimationBufferComponent, CacheComponent>(cEntity);
        return;
    }

    // The partner's one is outdoors where this game has nothing loaded. Skyrim takes the body of anybody who is put there and
    // brings them back a moment later, so the same question would come up twice a second. Mine stays here until that place
    // is loaded. Then the server announces the other one, and this game asks again.
    const auto* pLand = pActor->GetWorldSpace();
    if (!acMessage.Owner && !acMessage.IsDead && pLand && acMessage.WorldSpaceId && !pActor->IsDragon() &&
        m_world.GetModSystem().GetGameId(acMessage.WorldSpaceId) == pLand->formID && !InPlayerGrid(acMessage.Position))
    {
        spdlog::info("Actor {:X} is out of sight with a partner, keeping this one", pActor->formID);
        formIdComponent->AwaitingReady = true;
        formIdComponent->NextLifeCheck = std::chrono::steady_clock::now() + 10s;
        m_world.remove<EarlyAnimationBufferComponent, CacheComponent>(cEntity);
        return;
    }

    formIdComponent->Apart = false;
    // One who goes on beside the party's one may only meet that one again where the two are close.
    if (acMessage.Beside)
        formIdComponent->Apart = true;

    // TODO: how could this possibly trigger?
    // it's kinda interfering with my WaitingFor3D code
    if (acMessage.PlayerId != 0)
        m_world.emplace_or_replace<PlayerComponent>(cEntity, acMessage.PlayerId);

    ActorData actorData{};
    actorData.InitialActorValues = acMessage.AllActorValues;
    actorData.InitialInventory = acMessage.CurrentInventory;
    actorData.IsDead = acMessage.IsDead;
    actorData.IsWeaponDrawn = acMessage.IsWeaponDrawn;

    if (acMessage.Owner)
    {
        spdlog::info("Received local actor, form id: {:X}", pActor->formID);

        // A retired encounter is the exception to an owner's normal echo.
        // Do not call the quest service, restore a different form, or revive a local corpse.
        if (restored && !pActor->IsDead())
        {
            const auto* space = pActor->GetWorldSpace();
            const auto* pPick = pActor->GetLeveledPick();
            // Outdoors they can have walked into the next cell since this game asked.
            const bool samePlace = pActor->parentCell && (space ?
                acMessage.WorldSpaceId && m_world.GetModSystem().GetGameId(acMessage.WorldSpaceId) == space->formID :
                !acMessage.WorldSpaceId && m_world.GetModSystem().GetGameId(acMessage.CellId) == pActor->parentCell->formID);
            if (!EligibleEncounter(pActor) || pActor->IsStillLoading() || pActor->IsDisabled() || pActor->IsDeleted() || !samePlace ||
                (acMessage.LeveledNpcPickId && (!pPick || m_world.GetModSystem().GetGameId(acMessage.LeveledNpcPickId) != pPick->formID)))
            {
                // For example, a partner has left the body of an enemy who came along in another place, and the server gave it to this
                // player in the same moment. It ends with that, and this one still has to hear about the kill, soon.
                DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch);
                formIdComponent->AwaitingReady = !pActor->IsDeleted();
                formIdComponent->NextLifeCheck = std::chrono::steady_clock::now() + 1s;
                m_world.remove<EarlyAnimationBufferComponent, CacheComponent>(cEntity);
                return;
            }
            pActor->GetExtension()->SetRemote(true);
            pActor->Kill();
            pActor->GetExtension()->SetRemote(false);
            if (!pActor->IsDead())
            {
                DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch);
                spdlog::warn("Declined restored death that did not settle on actor {:X}", pActor->formID);
                return;
            }
        }

        // Normally the server's data is an echo of our own request snapshot, which can already be stale.
        // Applying it would e.g. Respawn() (Resurrect + Reset) an actor that was killed while the request was in flight,
        // which re-rolls leveled temporary actors, removes them, and makes them get rediscovered as new entities endlessly.
        // Any local change since the request (e.g. death) is picked up by the usual LocalComponent diffing instead.
        if (pActor->IsDead() != acMessage.IsDead)
            spdlog::info("Local actor {:X} death state changed while its assignment was in flight (server: {}, local: {}), keeping local state", pActor->formID, acMessage.IsDead, pActor->IsDead());

        m_weaponDrawUpdates.erase(pActor->formID);

        auto& localAnimationComponent = m_world.emplace_or_replace<LocalAnimationComponent>(cEntity);

        if (auto* pEarlyAnimComponent = m_world.try_get<EarlyAnimationBufferComponent>(cEntity))
        {
            for (const auto& action : pEarlyAnimComponent->Actions)
            {
                localAnimationComponent.Append(action);
            }
        }
        m_world.remove<EarlyAnimationBufferComponent>(cEntity);

        auto& localComponent = m_world.emplace_or_replace<LocalComponent>(cEntity, acMessage.ServerId, acMessage.OwnershipEpoch);
        localComponent.IsDead = acMessage.IsDead;
        localComponent.IsWeaponDrawn = acMessage.IsWeaponDrawn;
        formIdComponent->FellUntil = acMessage.Fell ? m_world.GetTick() + Gardner::kLateFall : 0;
        formIdComponent->FellTo = acMessage.KillerPlayerId;
        pActor->GetExtension()->SetRemote(false);

        // The hooks can't send inventory changes without a LocalComponent, so anything that changed while the request was
        // in flight (e.g. the outfit being equipped as the actor loads) is missing on the server. Send the whole inventory.
        const bool player = pActor == PlayerCharacter::Get();
        if (acMessage.IsDead)
            InventoryService::CatchUpBody(m_world, cEntity, pActor, acMessage.Taken);
        // The party has gone on with this body while this player was away. The server knows what is left of it, and its list stays.
        const bool searched = acMessage.IsDead && pActor->IsDead() && pActor->IsTemporary() && acMessage.OwnershipEpoch > 1;
        const Inventory currentInventory = player ? pActor->GetEquipment() : Gardner::CommonStacks(pActor->GetActorInventory());
        formIdComponent->SharedInventory = !player && !currentInventory.LocalOnly && !acMessage.CurrentInventory.LocalOnly;
        formIdComponent->DisposableInventory = false;
        if (restored || searched)
            formIdComponent->SharedInventory = Gardner::MatchingContents(currentInventory, acMessage.CurrentInventory, true);
        if (!restored && !searched && (player || !acMessage.CurrentInventory.LocalOnly) && currentInventory != acMessage.CurrentInventory)
        {
            spdlog::info("Inventory of local actor {:X} changed while its assignment was in flight, sending it to the server", pActor->formID);

            RequestInventorySnapshot request{};
            request.ServerId = acMessage.ServerId;
            request.OwnershipEpoch = acMessage.OwnershipEpoch;
            request.Sequence = m_world.ctx().at<InventoryService>().NextSequence();
            request.CurrentInventory = currentInventory;
            m_transport.Send(request);
        }
    }
    else
    {
        spdlog::info("Received remote actor, form id: {:X}, isweapondrawn: {}", pActor->formID, acMessage.IsWeaponDrawn);

        auto& copy = m_world.emplace_or_replace<RemoteComponent>(cEntity, acMessage.ServerId, formIdComponent->Id, acMessage.OwnershipEpoch);
        copy.WeaponDrawn = acMessage.IsWeaponDrawn;

        pActor->GetExtension()->SetRemote(true);

        m_world.remove<EarlyAnimationBufferComponent>(cEntity);
        InterpolationSystem::Setup(m_world, cEntity).SentAway.Leave(pActor->position.x, pActor->position.y, pActor->position.z, m_transport.GetLastPollTime());
        AnimationSystem::Setup(m_world, cEntity);
        AnimationSystem::AddActionsForReplay(m_world.get<RemoteAnimationComponent>(cEntity), acMessage.ActionsToReplay);

#if (!IS_MASTER)
        m_world.emplace_or_replace<ReplayedActionsDebugComponent>(cEntity, acMessage.ActionsToReplay);
#endif

        // Move before a fresh death. A teleport immediately after KillImpl can
        // freeze the ragdoll upright or interrupt the activation prompt.
        if (catchup)
            MoveActor(pActor, acMessage.WorldSpaceId, acMessage.CellId, acMessage.Position);
        auto& stories = m_world.GetStoryService();
        if (catchup && stories.FallsLate(pActor, *formIdComponent))
        {
            // It is still this player's own one, and so is what comes into the body with its death.
            pActor->GetExtension()->SetRemote(false);
            stories.FallNow(cEntity, pActor, acMessage.KillerPlayerId);
            pActor->GetExtension()->SetRemote(true);
        }
        ReconcileActorData(cEntity, pActor, acMessage.OwnershipEpoch, actorData, true, false);
        if (acMessage.IsDead)
            InventoryService::CatchUpBody(m_world, cEntity, pActor, acMessage.Taken);
        // A creature that is where the owner's one is may sleep there, or will in a moment. Playback puts the rest right.
        const bool inPlace = pActor->parentCell && Gardner::Lair::SameSpot(glm::distance(glm::vec3(pActor->position), glm::vec3(acMessage.Position))) &&
                             (acMessage.WorldSpaceId || pActor->parentCell->formID == m_world.GetModSystem().GetGameId(acMessage.CellId));
        if (!acMessage.IsDead && !(inPlace && !acMessage.IsWeaponDrawn && IsCreature(pActor)))
            MoveActor(pActor, acMessage.WorldSpaceId, acMessage.CellId, acMessage.Position);

        // The owner's leveled pick rides the assignment response for actors we discovered ourselves
        ApplyLeveledNpcPick(pActor, acMessage.LeveledNpcPickId);
    }
    if (catchup)
        ReviewWildCatchup(m_world, cEntity, pActor, acMessage.ServerId, acMessage.OwnershipEpoch,
                          acMessage.LeveledNpcPickId, acMessage.CurrentInventory, restored);
}

static std::optional<entt::entity> FindForm(World& aWorld, const uint32_t aFormId) noexcept
{
    const auto view = aWorld.view<FormIdComponent>();
    const auto itor = std::find_if(std::begin(view), std::end(view), [view, aFormId](entt::entity entity) { return view.get<FormIdComponent>(entity).Id == aFormId; });
    return itor != std::end(view) ? std::optional(*itor) : std::nullopt;
}

// A partner's game has somebody who stands here as well. Only this game knows what its quests want of them, so it asks for
// the shared one itself.
void CharacterService::AskAgain(const uint32_t aFormId) noexcept
{
    const auto own = FindForm(m_world, aFormId);
    const auto* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    if (!own || !pActor || pActor->IsDeleted() || m_world.any_of<LocalComponent, RemoteComponent>(*own))
        return;
    auto& form = m_world.get<FormIdComponent>(*own);
    form.AwaitingReady = true;
    form.NextLifeCheck = {};
}

void CharacterService::ShareAgain(const entt::entity aEntity) noexcept
{
    auto& form = m_world.get<FormIdComponent>(aEntity);
    m_preserved.erase(form.Id);
    form.Waited = true;
    AskAgain(form.Id);
}

uint32_t CharacterService::StandsFor(const entt::entity aEntity) const noexcept
{
    const auto* pReplica = m_world.try_get<NetworkReplica>(aEntity);
    return pReplica ? pReplica->StandsFor : 0;
}

void CharacterService::AskForStandIn(const uint32_t aServerId, const uint32_t aFormId) const noexcept
{
    const auto replicas = m_world.view<NetworkReplica>();
    const auto waiting = m_world.view<RemoteComponent, WaitingFor3D>(entt::exclude<NetworkReplica, FormIdComponent, LocalComponent>);
    if ((aServerId && Utils::FindEntityByServerId(aServerId)) ||
        std::any_of(waiting.begin(), waiting.end(), [&](auto entity) { return WaitsInsteadOf(m_world, m_world.get<WaitingFor3D>(entity), aFormId); }) ||
        std::any_of(std::begin(replicas), std::end(replicas), [&](auto entity) { return replicas.get<NetworkReplica>(entity).StandsFor == aFormId && !replicas.get<NetworkReplica>(entity).Beside; }))
        return;
    RequestStandIn request;
    request.ServerId = aServerId;
    if (!aServerId && !m_world.GetModSystem().GetServerModId(aFormId, request.FormId))
        return;
    m_transport.Send(request);
}

// Whoever lies dead in this save may still live in a partner's, for example the target of the partner's job. The two can only
// fight together if this player sees the living one as well.
void CharacterService::ShowBesideBody(const uint32_t aServerId, const uint32_t aFormId, const bool aDeadThere) const noexcept
{
    const auto it = m_preserved.find(aFormId);
    if (aDeadThere || it == m_preserved.end())
        return;
    // This player's own one may have outlived the partner's and fallen since then.
    const auto* pOwn = Cast<Actor>(TESForm::GetById(aFormId));
    if (it->second == Gardner::Encounter::EarlierDeath && pOwn && pOwn->IsDead())
        m_preserved[aFormId] = Gardner::Encounter::LocalDeath;
    if (m_preserved[aFormId] == Gardner::Encounter::LocalDeath)
        AskForStandIn(aServerId, aFormId);
}

void CharacterService::RemoveStandIn(const entt::entity aEntity) noexcept
{
    const auto ref = m_world.get<NetworkReplica>(aEntity).RefId;
    m_weaponDrawUpdates.erase(ref);
    if (!DeleteReplica(aEntity, Cast<Actor>(TESForm::GetById(ref))))
        m_world.remove<NetworkReplica>(aEntity);
    DeleteRemoteEntityComponents(aEntity);
    if (!m_world.all_of<FormIdComponent>(aEntity) && m_world.orphan(aEntity))
        m_world.destroy(aEntity);
}

// When the spell ends, a raised body turns to ash in the game of whoever raised it, and everything that it carried is in there. Here
// the body stays where it has fallen, until this player goes away. Nobody can search it, or there would be two of each thing. Somebody
// who is looking into it right now would still take them, so it goes then.
bool CharacterService::KeepRemains(const entt::entity aEntity, Actor* apActor) const noexcept
{
    auto* pReplica = m_world.try_get<NetworkReplica>(aEntity);
    if (!pReplica || !apActor || pReplica->RefId != apActor->formID || !m_world.all_of<FormIdComponent>(aEntity) || apActor->IsDeleted() || !apActor->IsDead() ||
        UI::Get()->GetMenuOpen(BSFixedString("ContainerMenu")))
        return false;
    // Whoever it stood for can come here again.
    pReplica->StandsFor = 0;
    pReplica->Remains = true;
    apActor->GetExtension()->SetStocked(false);
    apActor->GetExtension()->SetStandIn(true);
    spdlog::info("Raised body {:X} stays here as it fell", apActor->formID);
    return true;
}

// The record from which a quest of this save has made somebody, for example a messenger or a soldier. A soldier whom a script has put
// in the world is there for a moment before he has the part.
static uint32_t MadeFrom(Actor* apActor) noexcept
{
    if (!apActor || !apActor->IsTemporary() || apActor->IsDeleted() || apActor->IsDisabled() || apActor->GetExtension()->IsReplica() ||
        apActor->GetExtension()->IsPlayer())
        return 0;
    const auto* pRecord = LeveledNpcSystem::GetOriginalBase(apActor);
    if (!pRecord)
        pRecord = Cast<TESNPC>(apActor->baseForm);
    const uint32_t record = pRecord && !pRecord->IsTemporary() ? pRecord->formID : 0;
    const auto* pSquad = Gardner::FindSquad(record);
    return apActor->extraData.Contains(ExtraDataType::AliasInstanceArray) || (pSquad && pSquad->Scripted) ? record : 0;
}

// Whether a quest of this save has made its own one, who can still play the same part. A soldier of a squad also counts for a while after
// he was here. Whoever replaces a fallen one comes after 15 to 30 seconds, and behind a gate the own ones come later than this player.
bool CharacterService::HasMade(const uint32_t aRecord, const bool aInScene) noexcept
{
    const bool squad = Gardner::FindSquad(aRecord);
    const auto view = m_world.view<FormIdComponent>(entt::exclude<NetworkReplica, ObjectComponent, PlayerComponent>);
    const bool here = std::any_of(view.begin(), view.end(), [&](auto entity)
    {
        const uint32_t id = view.get<FormIdComponent>(entity).Id;
        auto* pActor = id >= 0xFF000000 ? Cast<Actor>(TESForm::GetById(id)) : nullptr;
        if (MadeFrom(pActor) != aRecord || pActor->IsDead() || pActor->GetCommandingActor()) // Whoever was raised plays no part any more.
            return false;
        if (squad)
            return true;
        if (pActor->IsInCombat())
            return false;
        const auto* pScene = pActor->GetCurrentScene();
        return !aInScene || (pScene && pScene->isPlaying);
    });
    if (!squad)
        return here;
    const auto now = std::chrono::steady_clock::now();
    if (here)
        m_squads[aRecord] = now;
    const auto it = m_squads.find(aRecord);
    return it != m_squads.end() && now - it->second < 35s;
}

// Two saves on the same step of a quest have each made a messenger of their own. Only this save's one gets through his part
// here, and two of them would say everything twice. The partner sees theirs. That is about scenes only. Some come in peace and
// attack later, and the party fights them together, so the partner's one is back as soon as either of the two fights. After ten quiet
// seconds the scene can go on, and it belongs to this save's one again.
// The soldiers of a squad are on the same side in every save. Each player has their own ones, on the march and in the fight, and never sees
// two groups.
void CharacterService::HideDoubles() noexcept
{
    const auto now = std::chrono::steady_clock::now();
    if (!m_transport.IsOnline() || now < m_nextDoubleCheck)
        return;
    m_nextDoubleCheck = now + 500ms;

    Vector<uint32_t> back;
    for (const auto& [id, record] : m_doubles)
        if (record && !HasMade(record, false))
            back.push_back(id);
    for (const uint32_t id : back)
        ShowAgain(id);

    // While this player talks to somebody, the time stands still for them.
    for (const auto entity : m_world.view<NetworkReplica, LocalComponent>())
        m_world.get<NetworkReplica>(entity).QuietSince = {};

    const auto view = m_world.view<NetworkReplica, RemoteComponent, FormIdComponent>(entt::exclude<LocalComponent, WaitingFor3D>);
    Vector<entt::entity> doubles;
    for (const auto entity : view)
    {
        auto& replica = view.get<NetworkReplica>(entity);
        // Whoever has fallen stays where they lie.
        const auto* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id));
        const bool squad = Gardner::FindSquad(replica.MadeFrom);
        const bool quiet = replica.MadeFrom && !(pActor && pActor->IsDead()) && (squad || !view.get<RemoteComponent>(entity).WeaponDrawn) && HasMade(replica.MadeFrom, true);
        if (quiet && replica.Returned && !squad)
        {
            if (replica.QuietSince == std::chrono::steady_clock::time_point{})
                replica.QuietSince = now;
            if (now - replica.QuietSince < 10s || !pActor)
                continue;
        }
        replica.QuietSince = {};
        if (quiet)
            doubles.push_back(entity);
    }
    for (const auto entity : doubles)
    {
        spdlog::info("Copy {:X} goes away, a quest of this save has made its own one", m_world.get<FormIdComponent>(entity).Id);
        m_doubles[m_world.get<RemoteComponent>(entity).Id] = m_world.get<NetworkReplica>(entity).MadeFrom;
        RemoveStandIn(entity);
    }
}

void CharacterService::ShowAgain(const uint32_t aServerId) noexcept
{
    if (!m_doubles.contains(aServerId) || !std::exchange(m_doubles[aServerId], 0))
        return;
    spdlog::info("Actor {:X} is no double any more, asking for them", aServerId);
    RequestStandIn request;
    request.ServerId = aServerId;
    m_transport.Send(request);
}

bool CharacterService::SeeOff(const entt::entity aEntity, Actor* apActor) noexcept
{
    const auto* pReplica = m_world.try_get<NetworkReplica>(aEntity);
    if (!pReplica || !pReplica->Fades || pReplica->RefId != apActor->formID)
        return false;
    spdlog::info("Copy {:X} goes away instead of dying, their scripts would change this save", apActor->formID);
    if (pReplica->Named)
        m_world.GetStoryService().Tell(apActor, "died in a partner's game. Your own story stays as it is.");
    RemoveStandIn(aEntity);
    return true;
}

void CharacterService::OnCharacterSpawn(const CharacterSpawnRequest& acMessage) noexcept
{
    if (acMessage.OwnershipEpoch == 0)
    {
        spdlog::warn("Ignored spawn for actor {:X} because the ownership epoch is invalid", acMessage.ServerId);
        return;
    }

    if (OwnershipSystem::AcceptOwnerUpdate(m_world, acMessage.ServerId, acMessage.OwnershipEpoch))
        return;

    // Somebody whose body has never come about, or who has lost it, must not keep out the next one.
    if (const auto entity = acMessage.IsPlayer ? std::nullopt : Utils::FindEntityByServerId(acMessage.ServerId);
        entity && m_world.all_of<RemoteComponent, WaitingFor3D>(*entity) && !m_world.any_of<FormIdComponent, LocalComponent>(*entity) &&
        m_world.get<RemoteComponent>(*entity).OwnershipEpoch <= acMessage.OwnershipEpoch &&
        !Cast<Actor>(TESForm::GetById(m_world.get<RemoteComponent>(*entity).CachedRefId)))
    {
        spdlog::info("Actor {:X} has no body here yet and is announced anew", acMessage.ServerId);
        m_world.destroy(*entity);
    }

    auto remoteView = m_world.view<RemoteComponent>();
    const auto remoteItor = std::find_if(std::begin(remoteView), std::end(remoteView), [remoteView, Id = acMessage.ServerId](auto entity) { return remoteView.get<RemoteComponent>(entity).Id == Id; });

    if (remoteItor != std::end(remoteView))
    {
        auto& remoteComponent = remoteView.get<RemoteComponent>(*remoteItor);
        // Somebody who still has no body may have come through a door as well.
        if (auto* pPending = m_world.try_get<WaitingFor3D>(*remoteItor); pPending && !acMessage.IsPlayer)
        {
            pPending->SpawnRequest.CellId = acMessage.CellId;
            pPending->SpawnRequest.WorldSpaceId = acMessage.WorldSpaceId;
        }
        if (acMessage.OwnershipEpoch <= remoteComponent.OwnershipEpoch)
        {
            // A second door notification is a hint, never authority to
            // rewind a player's pose, inventory, equipment queue or health.
            if (acMessage.IsPlayer && !acMessage.IsPlayerSummon && !acMessage.FormId &&
                acMessage.OwnershipEpoch == remoteComponent.OwnershipEpoch &&
                m_world.all_of<RemoteAvatar, PlayerComponent>(*remoteItor) &&
                m_world.get<PlayerComponent>(*remoteItor).Id == acMessage.PlayerId)
            {
                auto& arrival = m_world.get<RemoteAvatar>(*remoteItor).Arrival;
                if (m_world.all_of<WaitingFor3D>(*remoteItor) && !m_world.any_of<FormIdComponent, LocalComponent>(*remoteItor) &&
                    Gardner::g_boundary.Current(arrival.Session) && !arrival.Hint)
                {
                    arrival.Hint = true;
                    spdlog::info("Player arrival pending {:X} epoch {} after repeat announcement", acMessage.ServerId, acMessage.OwnershipEpoch);
                }
                return;
            }
            spdlog::warn("Character with remote id {:X} is already spawned.", acMessage.ServerId);
            return;
        }

        if (const auto* pForm = m_world.try_get<FormIdComponent>(*remoteItor); pForm && !acMessage.IsPlayer &&
            m_world.GetStoryService().PartWays(*remoteItor, Cast<Actor>(TESForm::GetById(pForm->Id)), acMessage.IsDead))
            return;

        // A transfer was missed, so the updates relayed since then were dropped as stale. Catch up from the spawn state.
        spdlog::info("Adopting ownership epoch {} for spawned actor {:X}, the transfer from epoch {} was missed", acMessage.OwnershipEpoch, acMessage.ServerId, remoteComponent.OwnershipEpoch);
        remoteComponent.OwnershipEpoch = acMessage.OwnershipEpoch;
        remoteComponent.SummonerId = acMessage.IsPlayerSummon ? acMessage.PlayerId : 0;
        InterpolationSystem::Setup(m_world, *remoteItor).Position = acMessage.Position;
        AnimationSystem::Setup(m_world, *remoteItor);
        AnimationSystem::AddActionsForReplay(m_world.get<RemoteAnimationComponent>(*remoteItor), acMessage.ActionsToReplay);

        InventoryService::ApplyRemoteInventory(m_world, *remoteItor, acMessage.InventoryContent);
        if (remoteComponent.CachedRefId)
            m_weaponDrawUpdates[remoteComponent.CachedRefId] = {acMessage.IsWeaponDrawn};

        if (auto* pWaitingFor3D = m_world.try_get<WaitingFor3D>(*remoteItor))
        {
            if (auto* avatar = m_world.try_get<RemoteAvatar>(*remoteItor))
            {
                avatar->Arrival = {};
                avatar->Arrival.LastAttempt = m_world.GetTick();
            }
            pWaitingFor3D->SpawnRequest.ActionsToReplay = acMessage.ActionsToReplay;
            pWaitingFor3D->SpawnRequest.InitialActorValues = acMessage.InitialActorValues;
            pWaitingFor3D->SpawnRequest.FactionsContent = acMessage.FactionsContent;
            pWaitingFor3D->SpawnRequest.IsWeaponDrawn = acMessage.IsWeaponDrawn;
            pWaitingFor3D->SpawnRequest.IsDead = acMessage.IsDead;
            pWaitingFor3D->SpawnRequest.OwnershipEpoch = acMessage.OwnershipEpoch;
        }
        else if (const auto* pFormIdComponent = m_world.try_get<FormIdComponent>(*remoteItor))
        {
            if (Actor* pActor = Cast<Actor>(TESForm::GetById(pFormIdComponent->Id)))
            {
                pActor->SetActorValues(acMessage.InitialActorValues);
                if (!pActor->IsDead())
                    pActor->SetFactions(acMessage.FactionsContent);
                pActor->GetExtension()->SetRemoteCorpse(acMessage.IsDead);
                if (!acMessage.IsPlayer && pActor->IsDead() != acMessage.IsDead)
                    acMessage.IsDead ? pActor->Kill() : pActor->Respawn();
            }
        }

        return;
    }

    const auto prepare = [&](entt::entity aEntity, uint32_t aRef)
    {
        auto& replica = m_world.emplace_or_replace<RemoteComponent>(aEntity, acMessage.ServerId, aRef, acMessage.OwnershipEpoch);
        replica.SummonerId = acMessage.IsPlayerSummon ? acMessage.PlayerId : 0;
        auto& interpolation = InterpolationSystem::Setup(m_world, aEntity);
        if (acMessage.IsPlayer)
            interpolation.Position = glm::vec3{};
        else
            interpolation.Position = acMessage.Position;
        AnimationSystem::Setup(m_world, aEntity);
        auto& waiting = m_world.emplace_or_replace<WaitingFor3D>(aEntity, acMessage);
        waiting.PlacedAt = m_world.GetTick();
        AnimationSystem::AddActionsForReplay(m_world.get<RemoteAnimationComponent>(aEntity), acMessage.ActionsToReplay);
#if (!IS_MASTER)
        m_world.emplace_or_replace<ReplayedActionsDebugComponent>(aEntity, acMessage.ActionsToReplay);
#endif
    };

    if (acMessage.IsPlayer)
    {
        if (acMessage.FormId || acMessage.IsPlayerSummon || acMessage.PlayerId == m_transport.GetLocalPlayerId())
            return;
        // A reliable cell-change can carry the position from before the
        // transition. Keep identity and pending state, but do not ask Skyrim
        // to create a reference until movement confirms the destination.
        m_lostPlayers.erase(acMessage.ServerId);
        const auto queued = m_world.create();
        m_world.emplace<PlayerComponent>(queued, acMessage.PlayerId);
        auto& arrival = m_world.emplace<RemoteAvatar>(queued).Arrival;
        arrival.ReportAt = m_world.GetTick() + 3000;
        prepare(queued, 0);
        spdlog::info("Queued player arrival {:X} epoch {} awaiting live position", acMessage.ServerId, acMessage.OwnershipEpoch);
        return;
    }

    if (acMessage.FormId)
    {
        const uint32_t cActorId = m_world.GetModSystem().GetGameId(acMessage.FormId);
        if (!cActorId || cActorId == 0x14 || cActorId >= 0xFF000000)
            return;
        if (IsLocalOnly(cActorId))
        {
            ShowBesideBody(acMessage.ServerId, cActorId, acMessage.IsDead);
            return;
        }

        // This player's own one stays wherever their save has them. If they are here, or as soon as they are, this game asks
        // for the shared one. If they are somewhere else, the partner's one can come as a stand-in.
        m_world.ctx().at<DiscoveryService>().WatchArrival(cActorId, acMessage.ServerId, acMessage.OwnershipEpoch,
                                                          m_world.GetModSystem().GetGameId(acMessage.CellId));
        AskAgain(cActorId);
        return;
    }

    // Everybody in the new place is announced as soon as the server knows that this player is there.
    if (!AtPlayersPlace(m_world, acMessage.WorldSpaceId, acMessage.CellId))
    {
        spdlog::info("Ignored the arrival of actor {:X} in cell {:X}, this player isn't there any more", acMessage.ServerId, acMessage.CellId.BaseId);
        return;
    }

    const uint32_t cOwn = acMessage.StandsFor ? m_world.GetModSystem().GetGameId(acMessage.StandsFor) : 0;
    const auto* pOwn = cOwn ? Cast<Actor>(TESForm::GetById(cOwn)) : nullptr;
    // A body may lie beside somebody whom a partner has raised. Two players can have the same companion, and then both of them are here.
    if (acMessage.StandsFor && (!cOwn || (!acMessage.Beside && FindForm(m_world, cOwn) && !(pOwn && pOwn->IsDead()))))
    {
        spdlog::info("No stand-in for actor {:X}, their own one is here by now", cOwn);
        return;
    }

    const uint32_t cMade = acMessage.MadeFrom && !acMessage.StandsFor && !acMessage.IsPlayerSummon ? m_world.GetModSystem().GetGameId(acMessage.MadeFrom) : 0;
    const bool cKnown = m_doubles.contains(acMessage.ServerId);
    if (Gardner::FindSquad(cMade) ? HasMade(cMade, false) : cMade && !acMessage.IsWeaponDrawn && !acMessage.IsDead && (cKnown ? m_doubles[acMessage.ServerId] && HasMade(cMade, false) : HasMade(cMade, true)))
    {
        spdlog::info("Left out actor {:X} made from {:X}, a quest of this save has made its own one", acMessage.ServerId, cMade);
        m_doubles[acMessage.ServerId] = cMade;
        return;
    }
    if (cKnown)
        m_doubles[acMessage.ServerId] = 0;

    const auto entity = m_world.create();
    prepare(entity, 0);
    // A dragon is announced from far away, but the game deletes whoever is put into land that it has not loaded.
    if (!acMessage.IsPlayerSummon && PlayerCharacter::Get()->GetWorldSpace() && !InPlayerGrid(acMessage.Position))
    {
        spdlog::info("Actor {:X} base {:X} is still far away and gets a body on the way here, dead {}", acMessage.ServerId, acMessage.BaseId.BaseId, acMessage.IsDead);
        return;
    }
    auto* const pActor = CreateCharacterForEntity(entity);
    if (!pActor)
    {
        // Whoever only lost the body gets another try in a moment.
        if (!m_world.get<WaitingFor3D>(entity).BodyLost)
            m_world.destroy(entity);
        return;
    }
    m_world.get<RemoteComponent>(entity).CachedRefId = pActor->formID;
    m_world.get<NetworkReplica>(entity).MadeFrom = cMade;
    m_world.get<NetworkReplica>(entity).Returned = cKnown;

    spdlog::info("CharacterSpawnRequest, server id: {:X}, form id: {:X}, dead: {}, summon: {}, stands for: {:X}, beside it: {}", acMessage.ServerId, pActor->formID, acMessage.IsDead,
                 acMessage.IsPlayerSummon, cOwn, acMessage.Beside);
    if (!cOwn && !acMessage.IsPlayerSummon)
        spdlog::info("Temporary encounter arrival {:X} actor {:X} base {:X} pick {:X} cell {:X} dead {}", acMessage.ServerId,
                     pActor->formID, acMessage.BaseId.BaseId, acMessage.LeveledNpcPickId.BaseId, acMessage.CellId.BaseId, acMessage.IsDead);

    if (acMessage.IsPlayerSummon)
        m_nextSummonCheck = 0;
    if (acMessage.DiedInSession && acMessage.IsDead)
        ReviewWildCatchup(m_world, entity, pActor, acMessage.ServerId, acMessage.OwnershipEpoch,
                          acMessage.LeveledNpcPickId, acMessage.InventoryContent, false);
}

void CharacterService::OnReferencesMoveRequest(const ServerReferencesMoveRequest& acMessage) const noexcept
{
    // When it came off the network, not when this frame got to it. Otherwise a long frame on our side would look like
    // network jitter and make every remote actor play further behind for seconds.
    const double cArrivalTime = m_transport.GetMessageReceiveTime();

    auto view = m_world.view<RemoteComponent, InterpolationComponent>();

    for (const auto& [serverId, movement] : acMessage.Updates)
    {
        auto itor = std::find_if(std::begin(view), std::end(view), [serverId = serverId, view](entt::entity entity) { return view.get<RemoteComponent>(entity).Id == serverId; });

        if (itor == std::end(view))
        {
            auto missing = m_lostPlayers.find(serverId);
            if (missing != m_lostPlayers.end() && movement.IsValid() &&
                m_lostPlayers[serverId].Ask(m_world.GetTick(), acMessage.Tick, movement.OwnershipEpoch, Gardner::g_boundary.Capture()))
            {
                // Use the existing non-owner refresh. The server checks
                // player identity and range and returns the current state.
                RequestRespawn request;
                request.ActorId = serverId;
                m_transport.Send(request);
                spdlog::info("Requested player rediscovery {:X} after avatar loss", serverId);
            }
            continue;
        }

        if (!movement.IsValid() || view.get<RemoteComponent>(*itor).OwnershipEpoch != movement.OwnershipEpoch)
            continue;

        auto& interpolationComponent = view.get<InterpolationComponent>(*itor);
        if (auto* avatar = m_world.try_get<RemoteAvatar>(*itor); avatar && m_world.all_of<WaitingFor3D>(*itor))
        {
            const auto cell = movement.CellId ? m_world.GetModSystem().GetGameId(movement.CellId) : 0;
            const auto space = movement.WorldSpaceId ? m_world.GetModSystem().GetGameId(movement.WorldSpaceId) : 0;
            auto& arrival = avatar->Arrival;
            const bool transition = !arrival.Tick || arrival.Space != space || (!space && arrival.Cell != cell);
            if (!Gardner::g_boundary.Current(arrival.Session) || (movement.WorldSpaceId && !space) ||
                !arrival.Observe(m_world.GetTick(), acMessage.Tick, cell, space))
                continue;
            // No stale announcement or previous interior can become the first
            // rendered point after the model binds.
            if (transition)
            {
                interpolationComponent.TimePoints.clear();
                interpolationComponent.Position = movement.Position;
            }
            avatar->Position = movement.Position;
        }

        InterpolationComponent::TimePoint point;
        point.Tick = acMessage.Tick;
        point.Position = movement.Position;
        point.Rotation = {movement.Rotation.x, 0.f, movement.Rotation.y};
        point.Variables = movement.Variables;
        point.Direction = movement.Direction;
        point.Calm = movement.Calm;

        InterpolationSystem::AddPoint(interpolationComponent, std::move(point), cArrivalTime);
    }
}

void CharacterService::OnNotifyActionEvents(const NotifyActionEvents& acMessage) const noexcept
{
    auto view = m_world.view<RemoteComponent, RemoteAnimationComponent>();

    for (const auto& [serverId, actions] : acMessage.Actions)
    {
        auto itor = std::find_if(std::begin(view), std::end(view), [serverId = serverId, view](entt::entity entity) { return view.get<RemoteComponent>(entity).Id == serverId; });

        if (itor == std::end(view))
            continue;

        const auto epoch = acMessage.OwnershipEpochs.find(serverId);
        if (epoch == acMessage.OwnershipEpochs.end() || epoch->second != view.get<RemoteComponent>(*itor).OwnershipEpoch)
            continue;
        auto& animationComponent = view.get<RemoteAnimationComponent>(*itor);

        // Played once the actor's playback clock reaches their tick, in step with its movement
        for (const auto& action : actions)
        {
            animationComponent.TimePoints.push_back(action);
        }

        // Its body isn't there yet, or its clock stands still.
        const size_t waiting = animationComponent.TimePoints.size();
        if (waiting <= Gardner::kMostWaiting + animationComponent.ReplayCount)
            continue;
        const size_t dropped = Gardner::Shorten(animationComponent.TimePoints, animationComponent.ReplayCount, 0);
        static uint64_t nextReport{};
        if (dropped && m_world.GetTick() >= nextReport)
        {
            nextReport = m_world.GetTick() + 10000;
            const auto* pForm = m_world.try_get<FormIdComponent>(*itor);
            auto* pActor = pForm ? Cast<Actor>(TESForm::GetById(pForm->Id)) : nullptr;
            // Moves that are due by the clock of the copy wait for its body. If they are not, that clock waits for the owner.
            const auto* pMotion = m_world.try_get<InterpolationComponent>(*itor);
            const auto age = [](uint64_t aNow, uint64_t aThen) { return static_cast<int64_t>(aNow) - static_cast<int64_t>(aThen); };
            spdlog::info("{} moves waited for the copy of actor {:X}, {} of them are outdated, last action {:X}, graph ready {}, next one due for {} ms, "
                         "last position {} ms old", waiting, pForm ? pForm->Id : 0, dropped, animationComponent.TimePoints.back().ActionId,
                         pActor && pActor->animationGraphHolder.IsReady(),
                         pMotion ? age(InterpolationSystem::GetPlaybackTick(*pMotion), animationComponent.TimePoints.front().Tick) : 0,
                         pMotion && !pMotion->TimePoints.empty() ? age(m_world.GetTick(), pMotion->TimePoints.back().Tick) : -1);
        }
    }
}

void CharacterService::OnActionEvent(const ActionEvent& acActionEvent) const noexcept
{
    auto view = m_world.view<LocalAnimationComponent, FormIdComponent>();
    const auto itor = std::find_if(std::begin(view), std::end(view), [id = acActionEvent.ActorId, view](entt::entity entity) { return view.get<FormIdComponent>(entity).Id == id; });

    if (itor != std::end(view))
    {
        auto& localComponent = view.get<LocalAnimationComponent>(*itor);

        localComponent.Append(acActionEvent);
    }
    else if (m_transport.IsOnline())
    {
        // A `LocalAnimationComponent` is not attached yet, but the actor already exists and is running animations

        auto view = m_world.view<FormIdComponent, EarlyAnimationBufferComponent>();
        const auto itor = std::find_if(std::begin(view), std::end(view), [id = acActionEvent.ActorId, view](entt::entity entity) { return view.get<FormIdComponent>(entity).Id == id; });

        if (itor != std::end(view))
        {
            view.get<EarlyAnimationBufferComponent>(*itor).Actions.push_back(acActionEvent);
        }
    }
}

void CharacterService::OnFactionsChanges(const NotifyFactionsChanges& acEvent) const noexcept
{
    for (const auto& [id, factions] : acEvent.Changes)
    {
        const auto epoch = acEvent.OwnershipEpochs.find(id);
        const auto entity = epoch != acEvent.OwnershipEpochs.end() ? OwnershipSystem::AcceptRemoteUpdate(m_world, id, epoch->second) : std::nullopt;
        if (!entity)
            continue;

        if (auto* pWaitingFor3D = m_world.try_get<WaitingFor3D>(*entity))
        {
            pWaitingFor3D->SpawnRequest.FactionsContent = factions;
            continue;
        }

        const auto* pFormIdComponent = m_world.try_get<FormIdComponent>(*entity);
        auto* const pActor = pFormIdComponent ? Cast<Actor>(TESForm::GetById(pFormIdComponent->Id)) : nullptr;
        // A body takes no side any more, and what this game has settled about it stays.
        if (pActor && !pActor->IsDead())
            pActor->SetFactions(factions);
    }
}

void CharacterService::OnOwnershipTransfer(const NotifyOwnershipTransfer& acMessage) noexcept
{
    if (acMessage.OwnershipEpoch == 0)
    {
        spdlog::warn("Ignored ownership update for actor {:X} because the epoch is invalid", acMessage.ServerId);
        return;
    }

    auto entity = Utils::FindEntityByServerId(acMessage.ServerId);
    if (entity && !m_world.any_of<LocalComponent, RemoteComponent>(*entity))
        entity.reset();

    const uint32_t currentEpoch = entity ? OwnershipSystem::GetOwnershipEpoch(m_world, *entity) : 0;

    if (currentEpoch != 0 && acMessage.OwnershipEpoch <= currentEpoch)
    {
        spdlog::debug("Ignored stale ownership update for actor {:X} at epoch {}; current epoch is {}", acMessage.ServerId, acMessage.OwnershipEpoch, currentEpoch);
        return;
    }

    m_world.ctx().at<DiscoveryService>().RetireArrival(acMessage.ServerId, acMessage.OwnershipEpoch);
    const bool isLocalOwner = acMessage.OwnerPlayerId == m_transport.GetLocalPlayerId();
    if (!entity)
    {
        // A transfer does not contain enough form data to recreate an unknown actor. Decline so the server can try another loaded client.
        // An answer that is still on its way can bring this very actor, so it may be offered again soon.
        if (isLocalOwner)
            DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch,
                             m_world.view<WaitingForAssignmentComponent>().empty() ? OwnershipReleaseReason::HasNone : OwnershipReleaseReason::DeclineGrant);
        else
            spdlog::debug("Ignored ownership update for unknown actor {:X} at epoch {}", acMessage.ServerId, acMessage.OwnershipEpoch);
        return;
    }

    const entt::entity cEntity = *entity;
    const auto* pFormIdComponent = m_world.try_get<FormIdComponent>(cEntity);
    Actor* pActor = pFormIdComponent ? Cast<Actor>(TESForm::GetById(pFormIdComponent->Id)) : nullptr;

    // Preserve the accepted epoch's pick for actors that still need to be created.
    if (auto* pWaitingFor3D = m_world.try_get<WaitingFor3D>(cEntity))
        pWaitingFor3D->SpawnRequest.LeveledNpcPickId = acMessage.LeveledNpcPickId;

    // A horse goes where its rider wants, so the game of whoever sits on it has to run it, whatever its scripts do.
    if (auto* pHorse = m_world.try_get<NetworkReplica>(cEntity); isLocalOwner && pHorse && !pHorse->StandsFor && pActor && pActor->IsMount())
    {
        pHorse->Fades = false;
        pActor->GetExtension()->SetFades(false);
    }
    // An NPC dies in the game that runs them. One who must not die here can't be run here either, except while this player talks to
    // them, see ActorExtension::IsLent.
    const bool cTalks = pFormIdComponent && pFormIdComponent->Want.Kind == Gardner::Need::Story;
    if (const auto* pReplica = m_world.try_get<NetworkReplica>(cEntity); isLocalOwner && pReplica && (pReplica->StandsFor || (pReplica->Fades && !cTalks)))
    {
        DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch);
        return;
    }

    if (isLocalOwner)
    {
        if (!pFormIdComponent || !pActor || !pActor->GetNiNode())
        {
            uint32_t cachedRefId = pFormIdComponent ? pFormIdComponent->Id : 0;
            if (const auto* pRemoteComponent = m_world.try_get<RemoteComponent>(cEntity))
                cachedRefId = pRemoteComponent->CachedRefId;

            if (pActor)
                pActor->GetExtension()->SetRemote(true);

            m_world.remove<LocalAnimationComponent, LocalComponent>(cEntity);
            if (m_world.all_of<RemoteComponent>(cEntity))
                m_world.get<RemoteComponent>(cEntity).OwnershipEpoch = acMessage.OwnershipEpoch;
            else if (cachedRefId != 0)
                m_world.emplace<RemoteComponent>(cEntity, acMessage.ServerId, cachedRefId, acMessage.OwnershipEpoch);

            spdlog::warn("Declined ownership of actor {:X} at epoch {} because the actor is not ready", acMessage.ServerId, acMessage.OwnershipEpoch);
            DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch);
            return;
        }

        if (m_world.GetStoryService().PartWays(cEntity, pActor, acMessage.CurrentActorData.IsDead))
        {
            DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch, OwnershipReleaseReason::HasNone);
            return;
        }

        // Whoever goes for this player does not have to put away the weapon and draw it again.
        auto known = acMessage.CurrentActorData;
        known.IsWeaponDrawn |= (acMessage.Attacks || pFormIdComponent->Hunts) && pActor->IsInCombat() && pActor->actorState.IsWeaponDrawn();

        // Reconcile while hooks still treat the actor as remote/non-authoritative.
        pActor->GetExtension()->SetRemote(true);
        m_world.remove<LocalAnimationComponent, LocalComponent>(cEntity);
        m_world.emplace_or_replace<RemoteComponent>(cEntity, acMessage.ServerId, pFormIdComponent->Id, acMessage.OwnershipEpoch);

        KeepLook(pActor);
        ReconcileActorData(cEntity, pActor, acMessage.OwnershipEpoch, known, true, true);
        if (!InventoryService::TakeOverBody(m_world, cEntity, pActor))
        {
            spdlog::warn("Declined ownership of body {:X} at epoch {} because it does not hold the things of its owner's one", acMessage.ServerId, acMessage.OwnershipEpoch);
            DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch);
            return;
        }
        ApplyLeveledNpcPick(pActor, acMessage.LeveledNpcPickId);

        const auto away = WhereSent(cEntity, pActor);
        DeleteRemoteEntityComponents(cEntity);
        // The server still has the former owner's factions. RunFactionsUpdates sends those of this save.
        m_world.emplace_or_replace<CacheComponent>(cEntity);
        m_world.emplace_or_replace<LocalAnimationComponent>(cEntity);
        auto& localComponent = m_world.emplace_or_replace<LocalComponent>(cEntity, acMessage.ServerId, acMessage.OwnershipEpoch);
        localComponent.IsDead = acMessage.CurrentActorData.IsDead;
        localComponent.IsWeaponDrawn = acMessage.CurrentActorData.IsWeaponDrawn;
        // Its owner may have left before the body lay still, and then nobody has told where that is.
        if (localComponent.IsDead)
            localComponent.Body.Fall(m_world.GetTick());
        localComponent.RoutineCheck.Adopted = !acMessage.GuardHit;
        localComponent.Rise.Done = false;
        if (acMessage.Attacks || acMessage.CurrentActorData.IsWeaponDrawn)
            localComponent.Aim.Adopt(m_world.GetTick());
        // The previous owner's posture and health reports ended with its epoch. Report what this copy
        // really has, or the others keep a kneeling body and the server keeps a health nobody confirmed.
        localComponent.ConfirmHealth = true;
        localComponent.Pulse.Impact(m_world.GetTick());

        // LocalComponent is installed only after canonical reconciliation is complete.
        pActor->GetExtension()->SetRemote(false);
        // Corroborate the server's handoff with a direct, recent hit from
        // this player in this binding. Native crime and faction rules stay local.
        auto& form = m_world.get<FormIdComponent>(cEntity);
        form.OwnSince = std::chrono::steady_clock::now();
        // Somebody with plans in this save goes on with them. An enemy whom this player has woken from an ambush has slept on
        // until now, because the former owner's player has not come that far.
        if (form.Want.Kind >= Gardner::Need::Company || (Gardner::Fights(form.Want.Kind) && !pActor->IsInCombat()))
            form.RouseAt = m_world.GetTick() + 500;
        // Some hold a weapon at their post or practise with it, and that has nothing to do with a fight.
        const bool atWork = acMessage.CurrentActorData.IsWeaponDrawn && !acMessage.OldFight;
        form.ArmedAt = pActor->actorState.IsWeaponDrawn() && !atWork ? m_world.GetTick() : 0;
        const auto strike = std::exchange(form.Strike, {});
        auto* pPlayer = PlayerCharacter::Get();
        const bool ownFight = Gardner::OwnFight(std::exchange(form.OwnFightAt, 0), m_world.GetTick());
        // This player is under attack in this save, whatever the former owner's game made of it. The fight goes on here without
        // a pause. A guard has to be after a crime for that.
        const bool hunted = form.Hunts || (acMessage.Attacks && (form.Want.Kind == Gardner::Need::Fight ||
                            (form.Want.Kind == Gardner::Need::Grudge && !Gardner::GuardMember(pActor->GetFactions()))));
        // Combat never crosses the wire. If the previous owner had this actor calm and this player has not just
        // struck it, a player target left on this copy is only an observer's memory. Hostility can start again.
        // A fight this player was in when the actor went away, for example under an open map, is not such a memory.
        auto* pTarget = !acMessage.GuardHit && !pActor->IsDragon() && pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr;
        if (pTarget && pTarget->GetExtension()->IsPlayer() && !((ownFight || hunted) && pTarget == pPlayer) &&
            !Gardner::InFight(false, acMessage.CurrentActorData.IsWeaponDrawn, pTarget == pPlayer ? strike.At : 0, m_world.GetTick()))
        {
            pActor->StopCombat();
            spdlog::info("Ended leftover pursuit by actor {:X} at handoff", pActor->formID);
        }
        if (acMessage.GuardHit && !IsRecovering(m_transport.GetLocalPlayerId(), m_world.GetTick()) &&
            !m_pendingLeveledConforms.contains(pActor->formID) && CanPromptGuard(pActor, pPlayer))
        {
            const glm::vec3 diff = pActor->position - pPlayer->position;
            if (strike.Recent(currentEpoch, m_world.GetTick(), glm::dot(diff, diff)) && !pActor->IsInCombat())
                pActor->StartCombat(pPlayer);
        }
        if (acMessage.Attacks && hunted && !pActor->IsInCombat() && !pActor->IsDead() && pPlayer && pPlayer->parentCell && !pPlayer->IsStillLoading() &&
            !pPlayer->IsDead() && !pPlayer->actorState.IsBleedingOut() && !IsRecovering(m_transport.GetLocalPlayerId(), m_world.GetTick()) &&
            !m_pendingLeveledConforms.contains(pActor->formID))
        {
            // Whom it was fighting last keeps it busy, a companion or another player. Only without them here does it come for this one.
            auto* pVictim = acMessage.Victim ? Utils::GetByServerId<Actor>(acMessage.Victim) : nullptr;
            const bool there = pVictim && pVictim != pActor && !pVictim->IsDead() && !pVictim->IsDeleted() &&
                               !pVictim->IsDisabled() && !pVictim->IsStillLoading() && !pVictim->actorState.IsBleedingOut() && pVictim->GetNiNode();
            pActor->StartCombat(there ? pVictim : pPlayer);
        }
        spdlog::info("Gained ownership of actor {:X} at epoch {}", acMessage.ServerId, acMessage.OwnershipEpoch);
        GoWhereSent(pActor, away);
        return;
    }

    // Respawning this player's kill would let the body stand up, re-rolled, until the new owner confirms the death.
    const bool killed = KilledInLastTurn(cEntity, pActor, acMessage.CurrentActorData.IsDead);
    if (m_world.GetStoryService().PartWays(cEntity, pActor, acMessage.CurrentActorData.IsDead))
        return;
    if (pActor)
        pActor->GetExtension()->SetRemote(true);
    ActorData body{};
    if (killed)
    {
        body = acMessage.CurrentActorData;
        body.IsDead = true;
        body.InitialActorValues.ActorValuesList[ActorValueInfo::kHealth] = 0.f;
    }
    RememberOwnFight(cEntity, pActor);
    m_world.remove<LocalAnimationComponent, LocalComponent>(cEntity);

    if (pFormIdComponent)
    {
        auto& copy = m_world.emplace_or_replace<RemoteComponent>(cEntity, acMessage.ServerId, pFormIdComponent->Id, acMessage.OwnershipEpoch);
        copy.WeaponDrawn = acMessage.CurrentActorData.IsWeaponDrawn;
        copy.KilledAt = killed ? m_world.GetTick() : 0;
        copy.KnownBody = body.InitialInventory;

        // The new owner carries on from its own, older view of the actor and stamps snapshots with its own clock, so the
        // previous owner's snapshots and timing estimates would only drag the actor back. Start over from where it is now.
        const auto* pOldInterpolationComponent = m_world.try_get<InterpolationComponent>(cEntity);
        const glm::vec3 cPosition = pActor ? pActor->position : (pOldInterpolationComponent ? pOldInterpolationComponent->Position : glm::vec3{});
        InterpolationSystem::Setup(m_world, cEntity).Position = cPosition;

        AnimationSystem::Setup(m_world, cEntity);
    }
    else if (auto* pRemoteComponent = m_world.try_get<RemoteComponent>(cEntity))
    {
        pRemoteComponent->OwnershipEpoch = acMessage.OwnershipEpoch;
        AnimationSystem::Setup(m_world, cEntity);
    }
    if (auto* waiting = m_world.try_get<WaitingFor3D>(cEntity))
        waiting->SpawnRequest.ActionsToReplay = {};

    ReconcileActorData(cEntity, pActor, acMessage.OwnershipEpoch, killed ? body : acMessage.CurrentActorData,
                       pActor && (pActor->GetNiNode() || !pActor->IsTemporary()), false);
    // That list is from before the kill. Aligned with it, the body would lose its loot.
    if (killed)
        InventoryService::CancelPending(m_world, cEntity);
    if (pActor)
        ApplyLeveledNpcPick(pActor, acMessage.LeveledNpcPickId);

    spdlog::info("Actor {:X} is now owned by player {:X} at epoch {}", acMessage.ServerId, acMessage.OwnerPlayerId, acMessage.OwnershipEpoch);
}

void CharacterService::OnRemoveCharacter(const NotifyRemoveCharacter& acMessage) noexcept
{
    m_lostPlayers.erase(acMessage.ServerId);
    m_doubles.erase(acMessage.ServerId);
    // Ash takes about three seconds. Whoever goes through a door with their master falls and is gone here in the same moment.
    const auto risen = m_risen.find(acMessage.ServerId);
    const bool spent = acMessage.Retired && risen != m_risen.end() && risen->second && m_world.GetTick() - risen->second >= 1000;
    m_risen.erase(acMessage.ServerId);
    m_world.ctx().at<DiscoveryService>().RetireArrival(acMessage.ServerId);
    const auto entity = Utils::FindEntityByServerId(acMessage.ServerId);
    if (!entity || !m_world.any_of<LocalComponent, RemoteComponent>(*entity))
        return;

    const entt::entity cEntity = *entity;
    const auto* pFormIdComponent = m_world.try_get<FormIdComponent>(cEntity);
    Actor* pActor = pFormIdComponent ? Cast<Actor>(TESForm::GetById(pFormIdComponent->Id)) : nullptr;

    if (pFormIdComponent && m_world.all_of<RemoteComponent>(cEntity))
        m_weaponDrawUpdates.erase(pFormIdComponent->Id);
    if (m_world.all_of<LocalComponent>(cEntity))
    {
        if (!acMessage.Retired)
            return;
        // The server only drops an actor once nobody accepts it, so we can still be holding it as local when our assignment
        // request was answered after we had declined the same grant. Streaming it under the old id would sync nothing.
        spdlog::warn("Server removed actor {:X} while it is still owned locally", acMessage.ServerId);
        m_world.remove<LocalAnimationComponent, LocalComponent>(cEntity);
        // A partner's one goes with that. Asked for again, it would come back as somebody new.
        if (DeleteReplica(cEntity, pActor))
            pActor = nullptr;
    }
    else
    {
        const auto cached = m_world.get<RemoteComponent>(cEntity).CachedRefId;
        if (!pActor && cached)
            pActor = Cast<Actor>(TESForm::GetById(cached));
        if ((spent && KeepRemains(cEntity, pActor)) || DeleteReplica(cEntity, pActor))
            pActor = nullptr;
        else if (pActor)
            TakeBack(cEntity, pActor);

        DeleteRemoteEntityComponents(cEntity);
    }
    if (m_world.orphan(cEntity))
        m_world.destroy(cEntity);

    if (pActor && pFormIdComponent && Gardner::Rediscover(acMessage.Retired, pActor->GetNiNode() != nullptr,
                                                            pActor->GetExtension()->IsPlayer(), IsLocalOnly(pActor->formID)))
    {
        spdlog::info("Requesting assignment of actor {:X} after the server removed it, server id: {:X}", pActor->formID, acMessage.ServerId);
        ProcessNewEntity(cEntity);
    }
    else if (acMessage.Retired && pActor && pFormIdComponent && !pActor->GetNiNode() && !pActor->IsDeleted() &&
             !pActor->IsTemporary() && !pActor->GetExtension()->IsPlayer() && !IsLocalOnly(pActor->formID))
        // Its model is being rebuilt. Discovery keeps this form and never announces it again, so ask once it is ready.
        m_world.get<FormIdComponent>(cEntity).AwaitingReady = true;
    else if (!acMessage.Retired && pActor && pFormIdComponent && !pActor->IsDeleted() && !pActor->IsTemporary() &&
             !pActor->GetExtension()->IsPlayer() && !IsLocalOnly(pActor->formID))
    {
        // The partner's one is in another place now. This one goes on alone until the two can meet again.
        auto& form = m_world.get<FormIdComponent>(cEntity);
        form.AwaitingReady = true;
        form.Apart = !pActor->IsDead();
        form.ApartFrom = acMessage.ServerId;
        // Partners see a companion as soon as the server has a number for them.
        form.NextLifeCheck = std::chrono::steady_clock::now() + (form.Along ? 1s : 10s);
    }
}

void CharacterService::OnNotifyDrawWeapon(const NotifyDrawWeapon& acMessage) noexcept
{
    const auto entity = OwnershipSystem::AcceptRemoteUpdate(m_world, acMessage.Id, acMessage.OwnershipEpoch);
    if (!entity)
    {
        if (const auto it = m_doubles.find(acMessage.Id); acMessage.IsWeaponDrawn && it != m_doubles.end() && !Gardner::FindSquad(it->second))
            ShowAgain(acMessage.Id);
        return;
    }
    if (auto* pPending = m_world.try_get<WaitingFor3D>(*entity))
    {
        pPending->SpawnRequest.IsWeaponDrawn = acMessage.IsWeaponDrawn;
        return;
    }
    const auto* pForm = m_world.try_get<FormIdComponent>(*entity);
    if (pForm && pForm->Id != 0x14)
        m_weaponDrawUpdates[pForm->Id] = {acMessage.IsWeaponDrawn};
    m_world.get<RemoteComponent>(*entity).WeaponDrawn = acMessage.IsWeaponDrawn;
}

uint32_t CharacterService::BeginGuardRecovery(Actor* apPlayer) const noexcept
{
    const auto now = m_world.GetTick();
    if (apPlayer == PlayerCharacter::Get())
    {
        const auto id = m_transport.GetLocalPlayerId();
        m_guardRecovery[id] = {now};
        return id;
    }
    auto view = m_world.view<PlayerComponent, RemoteComponent, FormIdComponent, NetworkReplica>();
    for (auto entity : view)
    {
        if (view.get<FormIdComponent>(entity).Id != apPlayer->formID ||
            view.get<NetworkReplica>(entity).RefId != apPlayer->formID)
            continue;
        const auto id = view.get<PlayerComponent>(entity).Id;
        // The protection belongs to the player and has to reach the replacement avatar too.
        // Only a usable body lets the caller end the pursuits of this one.
        m_guardRecovery[id] = {now};
        return ResolveRemotePlayer(id) == apPlayer ? id : 0;
    }
    return 0;
}

void CharacterService::UpdateGuardRecovery() noexcept
{
    if (m_guardRecovery.empty() || !m_transport.IsOnline())
        return;
    const auto now = m_world.GetTick();
    if (now < m_nextGuardCheck)
        return;
    m_nextGuardCheck = now + 300;
    Vector<uint32_t> expired;
    for (const auto& [id, window] : m_guardRecovery)
        if (!window.Active(now))
            expired.push_back(id);
    for (auto id : expired)
        m_guardRecovery.erase(id);
    if (m_guardRecovery.empty())
        return;

    auto* pPlayer = PlayerCharacter::Get();
    auto* pUI = UI::Get();
    if (!pPlayer || !pPlayer->parentCell || pPlayer->IsStillLoading() || !pUI ||
        pUI->GetMenuOpen(BSFixedString("Loading Menu")) || pUI->GetMenuOpen(BSFixedString("Main Menu")))
        return;

    struct Target { uint32_t Ref, Player; };
    Vector<Target> protectedForms;
    if (m_guardRecovery.contains(m_transport.GetLocalPlayerId()))
        protectedForms.push_back({pPlayer->formID, m_transport.GetLocalPlayerId()});
    auto players = m_world.view<PlayerComponent, RemoteComponent, FormIdComponent, NetworkReplica>();
    for (auto e : players)
        if (m_guardRecovery.contains(players.get<PlayerComponent>(e).Id) &&
            players.get<FormIdComponent>(e).Id == players.get<NetworkReplica>(e).RefId)
            protectedForms.push_back({players.get<FormIdComponent>(e).Id, players.get<PlayerComponent>(e).Id});
    if (protectedForms.empty())
        return;

    // A remote NPC can still have a local combat controller. A handoff
    // must not turn a stale observer target into an authoritative pursuit.
    // One that only this game knows can be after this player as well.
    auto view = m_world.view<FormIdComponent>(entt::exclude<PlayerComponent>);
    Vector<entt::entity> candidates(view.begin(), view.end());
    for (auto e : candidates)
    {
        if (!m_world.valid(e) || !m_world.all_of<FormIdComponent>(e))
            continue;
        const auto ref = m_world.get<FormIdComponent>(e).Id;
        auto* actor = Cast<Actor>(TESForm::GetById(ref));
        if (!actor || actor->IsDeleted() || actor->IsDisabled() || actor->IsStillLoading() ||
            !actor->GetNiNode() || actor->GetExtension()->IsPlayer() || actor->IsDead() || !actor->IsInCombat())
            continue;
        auto* target = actor->GetCombatTarget();
        if (!target || !target->GetExtension()->IsPlayer())
            continue;
        for (const auto& entry : protectedForms)
        {
            if (entry.Ref != target->formID ||
                (entry.Player == m_transport.GetLocalPlayerId() ? pPlayer : ResolveRemotePlayer(entry.Player)) != target)
                continue;
            const auto window = m_guardRecovery.find(entry.Player);
            if (window == m_guardRecovery.end() || !window->second.Active(now) ||
                (!window->second.WasPursuing(ref) && !Gardner::GuardMember(actor->GetFactions())))
                break;
            actor->StopCombat();
            spdlog::info("Stopped renewed pursuit by actor {:X} after recovery", ref);
            break;
        }
    }
}

void CharacterService::RememberOwnFight(const entt::entity aEntity, Actor* apActor) const noexcept
{
    if (m_world.all_of<FormIdComponent, LocalComponent>(aEntity))
        m_world.get<FormIdComponent>(aEntity).OwnFightAt =
            apActor && apActor->IsInCombat() && apActor->GetCombatTarget() == PlayerCharacter::Get() ? m_world.GetTick() : 0;
}

// Did this player's game kill the actor in the turn that just ended, while the others still have it alive? That happens
// when the link stalls or a loading screen follows at once. The server passes the kill on to the new owner.
bool CharacterService::KilledInLastTurn(const entt::entity aEntity, Actor* apActor, const bool aDeadOnServer) const noexcept
{
    const auto* pLocal = m_world.try_get<LocalComponent>(aEntity);
    const auto* pRemote = m_world.try_get<RemoteComponent>(aEntity);
    if (aDeadOnServer || !apActor || !DepartedDead(apActor->formID) || !(pLocal || (pRemote && pRemote->KilledAt)))
        return false;
    // The death poll may not have come to it yet.
    if (pLocal && Gardner::ReportDepartingKill(true, pLocal->OwnershipEpoch, pLocal->IsDead, true))
        ReportDepartingKill(pLocal->Id, pLocal->OwnershipEpoch);
    return true;
}

// A copy's own fight never reaches the owner and nothing else ends it. It keeps this player in combat, turns a talk with
// the actor down, and becomes a real pursuit when the actor is handed over or released.
void CharacterService::SettleObserverFights() noexcept
{
    const auto now = m_world.GetTick();
    if (!m_transport.IsOnline() || now < m_nextObserverCheck)
        return;
    m_nextObserverCheck = now + 1000;
    auto* pPlayer = PlayerCharacter::Get();
    auto* pUI = UI::Get();
    if (!pPlayer || !pPlayer->parentCell || pPlayer->IsStillLoading() || !pUI ||
        pUI->GetMenuOpen(BSFixedString("Loading Menu")) || pUI->GetMenuOpen(BSFixedString("Main Menu")))
        return;

    auto view = m_world.view<RemoteComponent, FormIdComponent>(entt::exclude<LocalComponent, PlayerComponent, WaitingFor3D>);
    Vector<entt::entity> copies(view.begin(), view.end());
    for (auto entity : copies)
    {
        if (!m_world.valid(entity) || !m_world.all_of<RemoteComponent, FormIdComponent>(entity))
            continue;
        if (m_worldPaused)
        {
            // Under an open map the player's own fight stands still here, however long that takes. One that was over
            // before stays over.
            if (auto& ownFightAt = m_world.get<FormIdComponent>(entity).OwnFightAt; Gardner::OwnFight(ownFightAt, now))
                ownFightAt = now;
            continue;
        }
        const auto form = m_world.get<FormIdComponent>(entity);
        auto* pActor = Cast<Actor>(TESForm::GetById(form.Id));
        if (auto& copy = m_world.get<RemoteComponent>(entity); copy.KilledAt && now >= copy.KilledAt + 5000)
        {
            copy.KilledAt = 0;
            if (pActor && pActor->IsDead())
            {
                // Nobody confirmed it, so the others still have this actor alive.
                GameId pick{};
                if (const auto* pPick = pActor->GetLeveledPick())
                    m_world.GetModSystem().GetServerModId(pPick->formID, pick);
                spdlog::info("Took back the unconfirmed kill of actor {:X}", form.Id);
                pActor->Respawn();
                ApplyLeveledNpcPick(pActor, pick);
                continue;
            }
        }
        const bool fighting = pActor && !pActor->IsDeleted() && !pActor->IsDisabled() && !pActor->IsStillLoading() &&
                              pActor->GetNiNode() && !pActor->IsDead() && !pActor->IsDragon() && pActor->IsInCombat();
        const bool withPlayer = fighting && pActor->GetCombatTarget() == pPlayer;
        const bool struck = withPlayer && ((form.Strike.At && now >= form.Strike.At && now - form.Strike.At < Gardner::kStruckRecently) ||
                                           Gardner::OwnFight(form.OwnFightAt, now));
        // Only the owner's word counts for the weapon, because a copy that goes for somebody can draw its own. A guard who is
        // after a crime of this player means it, however calm a partner's one is.
        auto& copy = m_world.get<RemoteComponent>(entity);
        if (!copy.Leftover.Settle(fighting, withPlayer, copy.WeaponDrawn, struck || (withPlayer && form.Hunts), now))
            continue;
        pActor->StopCombat();
        spdlog::info("Ended a fight on the copy of actor {:X} that its owner keeps calm", form.Id);
    }
}

// A figure that stands there while it fights or walks at its owner's is only seen here. The other game knows nothing of it.
void CharacterService::WatchCopies() noexcept
{
    const auto now = m_world.GetTick();
    if (!m_transport.IsOnline() || m_worldPaused || now < m_nextCopyCheck)
        return;
    m_nextCopyCheck = now + 500;
    const auto* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || pPlayer->IsStillLoading())
        return;

    const auto view = m_world.view<RemoteComponent, FormIdComponent, InterpolationComponent, RemoteAnimationComponent>(entt::exclude<LocalComponent, PlayerComponent, WaitingFor3D>);
    for (auto entity : view)
    {
        auto& copy = view.get<RemoteComponent>(entity);
        const uint32_t id = view.get<FormIdComponent>(entity).Id;
        auto* pActor = Cast<Actor>(TESForm::GetById(id));
        if (!pActor || pActor->IsDeleted() || pActor->IsDisabled() || pActor->IsStillLoading() || !pActor->GetNiNode() || pActor->IsDead() ||
            pActor->actorState.IsBleedingOut())
        {
            copy.Watch = {};
            continue;
        }
        const bool armed = pActor->actorState.IsWeaponDrawn();
        if (copy.Watch.DrawAgain(copy.WeaponDrawn, armed, now))
        {
            m_weaponDrawUpdates[id] = {true};
            // An enemy that changed hands while it climbed out of its lair can hang in that pose and refuse every move from then on.
            const bool stuck = copy.Watch.Draws > 1 && !pActor->GetCurrentScene() && !pActor->IsMount();
            if (stuck)
                view.get<RemoteAnimationComponent>(entity).ResetAnimationGraphForReplay = true;
            spdlog::info("The copy of actor {:X} has no weapon in hand and its owner's one has, telling it again, try {}, from the start {}", id, copy.Watch.Draws, stuck);
        }

        const uint64_t stands = copy.Watch.Stands(pActor->position.x, pActor->position.y, pActor->position.z, now);
        if (stands < 4000 || now < m_nextCopyReport || now < copy.Watch.NextReport || !Gardner::WithinReach(pActor->position, pPlayer->position, 3000.f))
            continue;
        // One line tells where it got stuck: on the way here, in the queue, in the body or not at all.
        const auto& motion = view.get<InterpolationComponent>(entity);
        const auto& moves = view.get<RemoteAnimationComponent>(entity);
        const bool any = !motion.TimePoints.empty();
        const double shown = motion.Clock.GetRenderTick();
        const double age = any ? shown - static_cast<double>(motion.TimePoints.back().Tick) : -1.0;
        const bool walks = any && Gardner::MovingOnFoot(motion.TimePoints.back().Variables);
        const glm::vec3 apart = any ? motion.TimePoints.back().Position - glm::vec3(pActor->position) : glm::vec3{};
        const float away = std::sqrt(glm::dot(apart, apart));
        // Whoever has just struck or shot from there fights on the spot, like at the owner's.
        const double moved = shown - static_cast<double>(moves.LastRanAction.Tick);
        const bool fights = armed && moves.LastRanAction.ActionId && moved < 4000.0;
        if ((!copy.WeaponDrawn || fights) && !walks && away < 128.f && age < 5000.0)
            continue;
        // One of them must not use up the lines of all others.
        copy.Watch.NextReport = now + 20000;
        m_nextCopyReport = now + 2000;
        spdlog::info("The copy of actor {:X} stands for {} ms at epoch {}, news {:.0f} ms old and {:.0f} units away, walks {}, weapon there {} here {}, combat {}, "
                     "queue {}, last move {:X} {:.0f} ms ago, refused {}, held {}",
                     id, stands, copy.OwnershipEpoch, age, away, walks, copy.WeaponDrawn, armed, pActor->IsInCombat(), moves.TimePoints.size(),
                     moves.LastRanAction.ActionId, moved, moves.Refused,
                     copy.Posture.Holding(copy.OwnershipEpoch, now));
    }
}

// Players of another party stay visible. The people of this world must not mind them. Nobody here notices them any more,
// but a fight from before, for example when a party parts in the middle of one, has to be ended.
void CharacterService::SettleOutsiders() noexcept
{
    const auto now = m_world.GetTick();
    if (!m_transport.IsOnline() || now < m_nextOutsiderCheck)
        return;
    m_nextOutsiderCheck = now + 1000;

    auto& party = m_world.GetPartyService();
    const bool separate = m_world.GetServerSettings().SeparateWorlds;
    bool any = false;
    Vector<uint32_t> met;
    auto players = m_world.view<RemoteAvatar, PlayerComponent, FormIdComponent>();
    for (auto entity : players)
    {
        auto* pActor = Cast<Actor>(TESForm::GetById(players.get<FormIdComponent>(entity).Id));
        if (!players.get<RemoteAvatar>(entity).Matches(pActor))
            continue;
        const auto id = players.get<PlayerComponent>(entity).Id;
        const bool outsider = separate && !party.IsMember(id);
        if (outsider != pActor->GetExtension()->IsOutsider())
        {
            // Followers help a member of the party, and those who hate this player hate them too. Neither goes for a stranger.
            pActor->GetExtension()->SetOutsider(outsider);
            pActor->SetPlayerRespawnMode();
        }
        any |= outsider;
        if (outsider && pActor->GetNiNode())
            met.push_back(id);
    }
    for (const auto id : met)
        party.Introduce(id);
    if (!any)
        return;

    const auto view = m_world.view<FormIdComponent>(entt::exclude<ObjectComponent, PlayerComponent>);
    const Vector<entt::entity> actors(view.begin(), view.end());
    for (auto entity : actors)
    {
        const auto* pForm = m_world.valid(entity) ? m_world.try_get<FormIdComponent>(entity) : nullptr;
        auto* pActor = pForm ? Cast<Actor>(TESForm::GetById(pForm->Id)) : nullptr;
        if (!pActor || pActor->IsDeleted() || pActor->IsDisabled() || pActor->IsStillLoading() || !pActor->GetNiNode() ||
            pActor->GetExtension()->IsPlayer() || pActor->IsDead() || !pActor->IsInCombat())
            continue;
        if (auto* pTarget = pActor->GetCombatTarget(); pTarget && pTarget->GetExtension()->IsOutsider())
        {
            pActor->StopCombat();
            spdlog::info("Ended a fight of actor {:X} with a player of another party", pActor->formID);
        }
    }
}

// When a house is locked for the night, its people send everybody out who does not belong to them. Whether a partner may be there
// is a matter of the partner's own save, and that game tells them. The people of this save let the figure be, as if it lived with
// them. The way the game sends somebody out is not safe either: it leaves one setting of that errand to chance, and with some
// values it ends right there. Nobody can live with a single owner like that, nor join people who stand up for each other without
// having them fight at the figure's side. Those take no notice of it instead.
void CharacterService::SettleGuests() noexcept
{
    using Cell = TESObjectCELL;
    using Faction = TESFaction;

    if (!m_transport.IsOnline())
        return;

    PAPYRUS_FUNCTION(TESFaction*, Cell, GetFactionOwner);
    PAPYRUS_FUNCTION(TESNPC*, Cell, GetActorOwner);
    PAPYRUS_FUNCTION(int32_t, Faction, GetReaction, TESFaction*);
    PAPYRUS_FUNCTION(bool, Actor, IsInFaction, TESFaction*);
    PAPYRUS_FUNCTION(bool, Actor, IsTrespassing);
    PAPYRUS_FUNCTION(void, Actor, RemoveFromFaction, TESFaction*);

    auto players = m_world.view<RemoteAvatar, PlayerComponent, FormIdComponent>();
    for (auto entity : players)
    {
        auto& avatar = players.get<RemoteAvatar>(entity);
        auto* pActor = Cast<Actor>(TESForm::GetById(players.get<FormIdComponent>(entity).Id));
        if (!avatar.Matches(pActor))
            continue;

        const auto* pCell = pActor->parentCell;
        const bool isPrivate = pCell && pCell->IsPrivatePlace();
        auto* pOwners = isPrivate ? s_pGetFactionOwner(pCell) : nullptr;
        auto* pHosts = pOwners && pOwners->IsHousehold() ? pOwners : nullptr;

        const uint32_t former = std::exchange(avatar.Household, pHosts ? pHosts->formID : 0);
        if (former && former != avatar.Household)
        {
            if (auto* pFormer = Cast<TESFaction>(TESForm::GetById(former)))
                s_pRemoveFromFaction(pActor, pFormer);
        }
        // Joining or leaving a party clears all memberships of the figure, so ask instead of relying on what was done before.
        if (pHosts && !s_pIsInFaction(pActor, pHosts))
        {
            pActor->SetFactionRank(pHosts, 0);
            if (former != avatar.Household)
                spdlog::info("Player figure {:X} is a guest of household {:X} in cell {:X}", pActor->formID, pHosts->formID, pCell->formID);
        }

        bool overlooked = false;
        if (pHosts) // only if the game still takes the guest for an intruder, and it knows nobody who has no body yet
            overlooked = pActor->GetNiNode() && s_pIsTrespassing(pActor);
        else if (pOwners)
        {
            // Who has friends or enemies elsewhere can have guards and fight strangers. They must see whoever comes in.
            constexpr int32_t kAlly = 2;
            const auto relations = pOwners->reactionForm.reactions.Size();
            overlooked = !relations || (relations == 1 && s_pGetReaction(pOwners, pOwners) == kAlly);
        }
        else if (isPrivate) // a cave belongs to nobody, and what lives there may well be an enemy
            overlooked = s_pGetActorOwner(pCell) != nullptr;
        if (overlooked == pActor->GetExtension()->IsOverlooked())
            continue;
        pActor->GetExtension()->SetOverlooked(overlooked);
        if (overlooked)
            spdlog::info("Nobody takes notice of player figure {:X} in cell {:X}, household {:X}", pActor->formID, pCell->formID, avatar.Household);
    }
}

namespace
{
// Somebody rolled from a list has three records: the one the game has made for them, the one it was drawn from, and the one that was
// placed in the world. The last one has the script.
bool MadeByOneLike(const Gardner::Brood& acBrood, const Actor* apActor) noexcept
{
    const auto* pBase = Cast<TESNPC>(apActor->baseForm);
    if (pBase && pBase->IsTemporary())
        pBase = pBase->GetTemplateBase();
    const auto* pPick = apActor->GetLeveledPick();
    const auto* pPlaced = LeveledNpcSystem::GetOriginalBase(apActor);
    return (pBase && acBrood.MadeBy(pBase->formID)) || (pPick && acBrood.MadeBy(pPick->formID)) || (pPlaced && acBrood.MadeBy(pPlaced->formID));
}

Gardner::Brood BroodOf(const Actor* apActor) noexcept
{
    const auto* pBase = apActor->IsTemporary() ? Cast<TESNPC>(apActor->baseForm) : nullptr;
    if (pBase && pBase->IsTemporary())
        pBase = pBase->GetTemplateBase();
    return pBase ? Gardner::BroodOf(pBase->formID) : Gardner::Brood{};
}

// The nearest one of whom this one can be. One who is dead only counts if nobody else is there.
Actor* FindMother(World& aWorld, const Gardner::Brood& acBrood, const Actor* apActor, const float aReach) noexcept
{
    Actor* pMother = nullptr;
    float nearest = 0.f;
    const auto view = aWorld.view<FormIdComponent>(entt::exclude<ObjectComponent, PlayerComponent>);
    for (const auto entity : view)
    {
        auto* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id));
        if (!pActor || pActor == apActor || pActor->IsDeleted() || !MadeByOneLike(acBrood, pActor))
            continue;
        const glm::vec3 between = pActor->position - apActor->position;
        const float distance = glm::dot(between, between);
        if (distance > aReach * aReach)
            continue;
        if (!pMother || (pMother->IsDead() != pActor->IsDead() ? pMother->IsDead() : distance < nearest))
        {
            pMother = pActor;
            nearest = distance;
        }
    }
    return pMother;
}
}

// Another save can have somebody else under the same number.
void CharacterService::KeepBroodsOf(const uint64_t aSave) noexcept
{
    if (std::exchange(m_broodsOf, aSave) == aSave)
        return;
    m_broods.clear();
    m_surplus.clear();
}

// True if a script has just made somebody whom nobody needs, see Gardner/Brood.h.
bool CharacterService::NoteBrood(Actor* apActor) noexcept
{
    KeepBroodsOf(Gardner::g_boundary.Load());
    // What the partner's game shows here has been counted there.
    if (!m_transport.IsOnline() || apActor->IsDead() || apActor->GetExtension()->IsPlayer() || apActor->GetExtension()->IsReplica())
        return false;
    const auto brood = BroodOf(apActor);
    // They appear right where their mother is.
    auto* pMother = brood ? FindMother(m_world, brood, apActor, 2048.f) : nullptr;
    if (!pMother || pMother->IsDead())
        return false;

    const auto living = ListBroods();
    const auto alive = static_cast<size_t>(std::count_if(living.begin(), living.end(), [&](const Actor* apOne)
    {
        const auto it = m_broods.find(apOne->formID);
        return apOne != apActor && it != m_broods.end() && it->second == pMother->formID;
    }));
    const bool copy = pMother->GetExtension()->IsRemote();
    if (Gardner::TooMany(brood, copy, alive))
    {
        spdlog::info("Actor {:X} made by the script of {:X} is one too many, copy {} alive {}", apActor->formID, pMother->formID, copy, alive);
        m_surplus[apActor->formID] = 0;
        return true;
    }
    m_broods[apActor->formID] = pMother->formID;
    return false;
}

// Everybody alive who was made by somebody else's script, each with their mother in m_broods as far as she is known
Vector<Actor*> CharacterService::ListBroods() noexcept
{
    Vector<Actor*> children;
    const auto view = m_world.view<FormIdComponent>(entt::exclude<ObjectComponent, PlayerComponent>);
    for (const auto entity : view)
        if (auto* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id)); pActor && !pActor->IsDead() && !pActor->IsDeleted() && BroodOf(pActor))
            children.push_back(pActor);
    // The partner's ones can arrive before their mother, or far away from her.
    for (const auto* pActor : children)
    {
        const auto* pMother = m_broods.contains(pActor->formID) ? nullptr : FindMother(m_world, BroodOf(pActor), pActor, 65536.f);
        if (pMother)
            m_broods[pActor->formID] = pMother->formID;
    }
    return children;
}

void CharacterService::TendBroods() noexcept
{
    using ObjectReference = TESObjectREFR;
    PAPYRUS_FUNCTION(void, ObjectReference, DisableNoWait, bool);

    KeepBroodsOf(Gardner::g_boundary.Load());
    const auto now = m_world.GetTick();
    Vector<uint32_t> surplus;
    for (const auto& [id, next] : m_surplus)
        if (now >= next)
            surplus.push_back(id);
    for (const auto id : surplus)
    {
        m_surplus[id] = now + 500;
        auto* pActor = Cast<Actor>(TESForm::GetById(id));
        if (!pActor || pActor->IsDeleted())
            continue;
        // Two scripts hold somebody whom one of them has just made, and the game deletes nobody before they let go. Until then these
        // are switched off, so nobody can see them or be hurt by them. The game's own scripts do it in the same way.
        if (!pActor->IsDisabled())
            s_pDisableNoWait(pActor, false);
        // Somebody may have gone for them at once, see TakeAway.
        if (EndFightsWith(pActor, true))
            continue;
        pActor->Delete();
        if (pActor->IsDisabled())
            m_surplus[id] = UINT64_MAX; // the game does the rest
    }

    if (!m_transport.IsOnline() || now < m_nextBroodCheck)
        return;
    m_nextBroodCheck = now + 500;

    // Her script only remembers the last ones it made. The others would stay behind when she dies. Each game ends those that it runs,
    // and one that has changed hands in the meantime is still on the list.
    for (auto* pActor : ListBroods())
    {
        const auto it = m_broods.find(pActor->formID);
        const auto* pMother = it != m_broods.end() ? Cast<Actor>(TESForm::GetById(it->second)) : nullptr;
        if (pMother && pMother->IsDead() && pActor->GetExtension()->IsLocal())
            pActor->Kill();
    }
}

// The civil war can stand differently in two saves of a party. The soldiers whom this save has switched off then come as stand-ins
// from the partner's game, right beside this save's own guards of the other side. No blow of the own ones reaches a stand-in, but
// every blow of the partner's ones is real here, so nothing good comes of that fight. The two take no notice of each other
// instead. This player, whoever travels with them, enemies and animals can fight both as before. Once this save switches the own
// one on, the stand-in goes away, and the mark with it. Somebody can also be switched off here because only the partner's mission
// has sent them. They keep their fight, see Gardner::SentByMission.
void CharacterService::SettleGarrisons() noexcept
{
    const auto now = m_world.GetTick();
    if (!m_transport.IsOnline() || now < m_nextGarrisonCheck)
        return;
    m_nextGarrisonCheck = now + 250;

    using Gardner::WarSide;
    const auto sideOf = [](Actor* apActor)
    {
        const auto factions = apActor->GetFactions();
        // Whoever has been raised fights for their master, and a companion for this player.
        if (apActor->GetCommandingActor() || Gardner::PlayerFollower(factions))
            return WarSide::None;
        return Gardner::SideOf([&factions](const uint32_t aFaction) { return Gardner::BaseFaction(factions, aFaction); });
    };
    const auto enlist = [](Actor* apActor, const WarSide aSide, const bool aTheirs)
    {
        apActor->GetExtension()->SetSoldier(aSide == WarSide::Imperial, aSide == WarSide::Sons, aTheirs);
    };

    bool any = false;
    const auto replicas = m_world.view<NetworkReplica>();
    for (auto entity : replicas)
    {
        const auto& replica = replicas.get<NetworkReplica>(entity);
        auto* pActor = replica.StandsFor ? Cast<Actor>(TESForm::GetById(replica.RefId)) : nullptr;
        if (!pActor || pActor->IsDeleted() || !pActor->GetExtension()->IsStandIn())
            continue;
        // Somebody who is only somewhere else may be on their way to a battle that both saves have.
        const auto* pOwn = Cast<Actor>(TESForm::GetById(replica.StandsFor));
        const auto side = pOwn && pOwn->IsDisabled() && !Gardner::SentByMission(replica.StandsFor) ? sideOf(pActor) : WarSide::None;
        const bool theirs = side != WarSide::None;
        if (theirs && !pActor->GetExtension()->IsTheirSoldier())
            spdlog::info("Actor {:X} stands for soldier {:X} of side {}, who is switched off in this save", pActor->formID, replica.StandsFor,
                         static_cast<uint32_t>(side));
        enlist(pActor, side, theirs);
        any |= theirs;
    }
    if (!any)
        return;

    const auto view = m_world.view<FormIdComponent>(entt::exclude<ObjectComponent, PlayerComponent>);
    Vector<uint32_t> present;
    for (auto entity : view)
    {
        const auto id = view.get<FormIdComponent>(entity).Id;
        auto* pActor = Cast<Actor>(TESForm::GetById(id));
        if (!pActor || pActor->IsDeleted() || pActor->IsDisabled() || pActor->IsStillLoading() || !pActor->GetNiNode() ||
            pActor->GetExtension()->IsPlayer() || pActor->IsDead())
            continue;
        // Soldiers on the road whom only the partner's game has meet everybody as before.
        if (!pActor->GetExtension()->IsReplica())
            enlist(pActor, sideOf(pActor), false);
        present.push_back(id);
    }
    for (const auto id : present)
    {
        auto* pActor = Cast<Actor>(TESForm::GetById(id));
        auto* pTarget = pActor && pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr;
        if (!pTarget || !pActor->GetExtension()->KeepsApart(*pTarget->GetExtension()))
            continue;
        pActor->StopCombat();
        spdlog::info("Ended a fight of actor {:X} with a soldier of the other save", id);
    }
}

void CharacterService::DisengageAttackers(Actor* apRecovered) const noexcept
{
    if (!apRecovered || !apRecovered->GetExtension()->IsPlayer() || !m_transport.IsOnline())
        return;
    const auto recoveredId = BeginGuardRecovery(apRecovered);
    if (!recoveredId)
        return;
    auto view = m_world.view<FormIdComponent>(entt::exclude<PlayerComponent>);
    Vector<entt::entity> actors(view.begin(), view.end());
    size_t stopped = 0;
    for (auto entity : actors)
    {
        if (!m_world.valid(entity) || !m_world.all_of<FormIdComponent>(entity))
            continue;
        auto& form = m_world.get<FormIdComponent>(entity);
        const auto ref = form.Id;
        // A fight remembered from before the knockdown is over as well.
        if (apRecovered == PlayerCharacter::Get())
            form.OwnFightAt = 0;
        auto* pActor = Cast<Actor>(TESForm::GetById(ref));
        if (!pActor || pActor == apRecovered || pActor->IsDeleted() || pActor->IsDisabled() || pActor->IsStillLoading() ||
            !pActor->GetNiNode() || pActor->GetExtension()->IsPlayer() || pActor->IsDead())
            continue;
        if (pActor->IsInCombat() && pActor->GetCombatTarget() == apRecovered)
        {
            if (!m_guardRecovery.contains(recoveredId))
                break;
            m_guardRecovery[recoveredId].Remember(ref);
            pActor->StopCombat();
            ++stopped;
        }
    }
    if (apRecovered == PlayerCharacter::Get() && apRecovered->IsInCombat())
        apRecovered->StopCombat();
    spdlog::info("Recovery ended {} local pursuits of player {:X}", stopped, apRecovered->formID);
}

void CharacterService::OnNotifyRespawn(const NotifyRespawn& acMessage) const noexcept
{
    auto view = m_world.view<PlayerComponent, RemoteComponent, RemoteAvatar>(entt::exclude<LocalComponent>);
    const auto it = std::find_if(view.begin(), view.end(), [view, id = acMessage.ActorId](auto e)
                                 { return view.get<RemoteComponent>(e).Id == id; });
    if (it == view.end())
        return;
    const auto entity = *it;
    auto& avatar = view.get<RemoteAvatar>(entity);
    if (!Gardner::g_boundary.Current(avatar.Arrival.Session))
        return;

    const auto& remote = view.get<RemoteComponent>(entity);
    const auto ref = remote.CachedRefId;
    const auto session = avatar.Arrival.Session;
    const uint64_t now = m_world.GetTick();
    // Count the immediate read below as the first attempt. If the viewer
    // and owner are still crossing cells the server may decline it. Only
    // fresh motion for this binding can authorize the remaining attempt.
    if (m_lostPlayers.size() < 32)
        m_lostPlayers[remote.Id] = {remote.OwnershipEpoch, now, now, session, 1};

    auto* actor = ref ? Cast<Actor>(TESForm::GetById(ref)) : nullptr;
    const auto* replica = m_world.try_get<NetworkReplica>(entity);
    if (acMessage.Recovered)
    {
        if (replica && replica->RefId == ref && avatar.Matches(actor) && m_world.all_of<FormIdComponent>(entity))
            DisengageAttackers(actor);
        else
            m_guardRecovery[view.get<PlayerComponent>(entity).Id] = {m_world.GetTick()};
    }
    // Handle a recovery even while the previous avatar is still queued.
    // Teardown must not let old death/appearance data win over the new spawn.
    InventoryService::CancelPending(m_world, entity);
    if (ref && replica)
        DeleteReplica(entity, actor);
    m_world.remove<FormIdComponent, EarlyAnimationBufferComponent, NetworkReplica>(entity);
    DeleteRemoteEntityComponents(entity);
    if (m_world.orphan(entity))
        m_world.destroy(entity);

    if (m_transport.IsOnline() && Gardner::g_boundary.Current(session))
    {
        RequestRespawn request;
        request.ActorId = acMessage.ActorId;
        m_transport.Send(request);
    }
}

void CharacterService::OnBeastFormChange(const BeastFormChangeEvent& acEvent) const noexcept
{
    auto view = m_world.view<FormIdComponent>();

    const auto it = std::find_if(view.begin(), view.end(), [view](auto entity) { return view.get<FormIdComponent>(entity).Id == 0x14; });

    if (it == view.end() || !m_world.all_of<LocalComponent>(*it))
        return;
    std::optional<uint32_t> serverIdRes = Utils::GetServerId(*it);
    if (!serverIdRes.has_value())
    {
        spdlog::error("{}: failed to find server id", __FUNCTION__);
        return;
    }

    uint32_t serverId = serverIdRes.value();

    RequestRespawn request;
    request.ActorId = serverId;

    Actor* pActor = Utils::GetByServerId<Actor>(serverId);
    if (!pActor)
    {
        spdlog::warn(__FUNCTION__ ": could not find actor for server id {:X}", serverId);
        return;
    }

    TESNPC* pNpc = Cast<TESNPC>(pActor->baseForm);
    if (!pNpc)
    {
        spdlog::warn(__FUNCTION__ ": could not find actor baseform for server id {:X}", serverId);
        return;
    }

    pNpc->Serialize(&request.AppearanceBuffer);
    request.ChangeFlags = pNpc->GetChangeFlags();

    m_transport.Send(request);
}

void CharacterService::RecordMountImpact(uint32_t aVictim, uint32_t aHitter) noexcept
{
    if (!m_ride.Horse || m_ride.Horse != aVictim)
        return;
    auto* pAttacker = aHitter ? Cast<Actor>(TESForm::GetById(aHitter)) : nullptr;
    // A deliberate player hit ends the exception, including one from a guest.
    if (!pAttacker || pAttacker == PlayerCharacter::Get() || pAttacker->GetExtension()->IsPlayer() ||
        pAttacker->IsMount() || pAttacker->GetCommandingActor())
    {
        m_ride = {};
        return;
    }
    m_ride.Struck(pAttacker->GetHandle().handle.iBits, aHitter, m_world.GetTick());
}

void CharacterService::UpdateLastRide() noexcept
{
    if (!m_ride.Horse || !m_transport.IsOnline())
        return;
    const auto now = m_world.GetTick();
    if (m_ride.Expired(now))
    {
        m_ride = {};
        return;
    }
    if (now < m_ride.NextCheck)
        return;
    m_ride.NextCheck = now + 500;

    auto* pPlayer = PlayerCharacter::Get();
    auto* pUI = UI::Get();
    if (!pUI || !pPlayer || !pPlayer->parentCell || pPlayer->IsStillLoading() || pPlayer->IsDead() ||
        pUI->GetMenuOpen(BSFixedString("Loading Menu")) || pUI->GetMenuOpen(BSFixedString("Main Menu")))
        return;

    const auto entity = Utils::FindEntityByServerId(m_ride.NetworkId);
    const auto* pLocal = entity ? m_world.try_get<LocalComponent>(*entity) : nullptr;
    const auto* pForm = entity ? m_world.try_get<FormIdComponent>(*entity) : nullptr;
    if (!pLocal || !pForm || pForm->Id != m_ride.Horse || (m_ride.Authority && m_ride.Authority != pLocal->OwnershipEpoch))
    {
        if (m_ride.Authority || now - m_ride.Began > 5000)
            m_ride = {};
        return;
    }
    m_ride.Authority = pLocal->OwnershipEpoch;

    AnimationVariables variables;
    pPlayer->SaveAnimationVariables(variables);
    const auto pose = Gardner::ReadPose(variables);
    if (pose == Gardner::Pose::Unknown)
        return;
    m_ride.Observe(pose == Gardner::Pose::Mounted, now);
    if (!m_ride.Dismounted || !m_ride.AttackerHandle)
        return;

    auto* pHorse = Cast<Actor>(TESForm::GetById(m_ride.Horse));
    if (!pHorse || !pHorse->race || pHorse->race->formID != 0x131FD || pHorse->IsDead() || pHorse->IsDisabled() ||
        pHorse->IsDeleted() || pHorse->IsStillLoading() || !pHorse->GetNiNode() || !pHorse->parentCell ||
        pHorse->GetExtension()->IsRemote() || pHorse->GetExtension()->IsPlayer() || pHorse->GetCommandingActor())
    {
        m_ride = {};
        return;
    }
    auto* pAttacker = Cast<Actor>(TESObjectREFR::GetByHandle(m_ride.AttackerHandle));
    const bool finished = pAttacker && pAttacker->formID == m_ride.AttackerForm && !pAttacker->IsDeleted() && pAttacker->IsDead();
    auto* pTarget = pHorse->IsInCombat() ? pHorse->GetCombatTarget() : nullptr;
    bool friendly = pTarget && pTarget == pPlayer;
    if (!friendly && pTarget && pTarget->GetExtension()->IsRemotePlayer() && m_world.GetPartyService().IsInParty())
    {
        const auto& members = m_world.GetPartyService().GetPartyMembers();
        auto view = m_world.view<PlayerComponent, FormIdComponent, RemoteComponent>();
        friendly = std::any_of(view.begin(), view.end(), [&](auto remote)
        {
            return view.get<FormIdComponent>(remote).Id == pTarget->formID &&
                   std::find(members.begin(), members.end(), view.get<PlayerComponent>(remote).Id) != members.end();
        });
    }
    if (m_ride.ShouldDisengage(now, friendly ? pTarget->formID : 0, finished))
    {
        m_ride = {};
        pHorse->StopCombat();
        spdlog::info("Released recent horse {:X} after its attacker died and it pursued its rider or companion", pHorse->formID);
    }
}

void CharacterService::OnMountEvent(const MountEvent& acEvent) noexcept
{
    auto view = m_world.view<FormIdComponent>();

    const auto riderIt = std::find_if(std::begin(view), std::end(view), [id = acEvent.RiderID, view](auto entity) { return view.get<FormIdComponent>(entity).Id == id; });

    if (riderIt == std::end(view))
    {
        spdlog::warn("Rider not found, form id: {:X}", acEvent.RiderID);
        return;
    }

    const entt::entity cRiderEntity = *riderIt;
    const auto* pRiderLocalComponent = m_world.try_get<LocalComponent>(cRiderEntity);
    if (!pRiderLocalComponent)
        return;

    const auto mountIt = std::find_if(std::begin(view), std::end(view), [id = acEvent.MountID, view](auto entity) { return view.get<FormIdComponent>(entity).Id == id; });

    if (mountIt == std::end(view))
    {
        spdlog::warn("Mount not found, form id: {:X}", acEvent.MountID);
        return;
    }

    const entt::entity cMountEntity = *mountIt;

    uint32_t mountServerId = 0;
    uint32_t mountOwnershipEpoch = 0;
    if (const auto* pMountLocalComponent = m_world.try_get<LocalComponent>(cMountEntity))
    {
        mountServerId = pMountLocalComponent->Id;
        mountOwnershipEpoch = pMountLocalComponent->OwnershipEpoch;
    }
    else if (const auto* pMountRemoteComponent = m_world.try_get<RemoteComponent>(cMountEntity))
    {
        mountServerId = pMountRemoteComponent->Id;
        mountOwnershipEpoch = pMountRemoteComponent->OwnershipEpoch;
    }
    else
        return;

    MountRequest request{};
    request.RiderId = pRiderLocalComponent->Id;
    request.RiderOwnershipEpoch = pRiderLocalComponent->OwnershipEpoch;
    request.MountId = mountServerId;
    request.MountOwnershipEpoch = mountOwnershipEpoch;
    if (acEvent.RiderID == 0x14)
    {
        m_ride = {};
        auto* pMount = Cast<Actor>(TESForm::GetById(acEvent.MountID));
        if (pMount && pMount->race && pMount->race->formID == 0x131FD && !pMount->IsDead())
        {
            m_ride.Horse = acEvent.MountID;
            m_ride.NetworkId = mountServerId;
            m_ride.Began = m_world.GetTick();
        }
    }

    // The engine asks in every frame while the player waits beside a horse.
    const auto now = m_world.GetTick();
    const std::array asked{request.RiderId, request.RiderOwnershipEpoch, request.MountId, request.MountOwnershipEpoch};
    if (asked == m_mountAsked && now >= m_mountAskedAt && now - m_mountAskedAt < 1000)
        return;
    m_mountAsked = asked;
    m_mountAskedAt = now;
    m_transport.Send(request);
}

// Whether another player sits on this horse. They keep the reins, and Skyrim would still put this player into the same saddle.
bool CharacterService::HasRider(const Actor* apHorse) const noexcept
{
    return std::any_of(m_saddles.begin(), m_saddles.end(), [&](const auto& acSaddle)
    {
        const auto horse = Utils::FindEntityByServerId(acSaddle.first);
        const auto* pForm = horse && m_world.all_of<RemoteComponent>(*horse) ? m_world.try_get<FormIdComponent>(*horse) : nullptr;
        if (!pForm || pForm->Id != apHorse->formID)
            return false;
        const auto rider = Utils::FindEntityByServerId(acSaddle.second.Rider);
        const auto* pMotion = rider && m_world.all_of<PlayerComponent, RemoteComponent>(*rider) ? m_world.try_get<InterpolationComponent>(*rider) : nullptr;
        return pMotion && !pMotion->TimePoints.empty() && Gardner::ReadPose(pMotion->TimePoints.back().Variables) == Gardner::Pose::Mounted;
    });
}

// Nobody has two horses. What the announcement of a horse said counts only until there is newer news.
void CharacterService::SetRider(const uint32_t aHorseId, const uint32_t aRiderId) noexcept
{
    const auto waiting = m_world.view<WaitingFor3D>();
    for (const auto entity : waiting)
        if (auto& request = waiting.get<WaitingFor3D>(entity).SpawnRequest; request.RiderId == aRiderId || request.ServerId == aHorseId)
            request.RiderId = 0;
    for (auto it = m_saddles.begin(); it != m_saddles.end();)
        it = it->second.Rider == aRiderId ? m_saddles.erase(it) : std::next(it);
    m_saddles[aHorseId] = {aRiderId};
}

// The step out of the saddle is a move like any other, and a body here can miss it. Then the game holds the rider on the horse while
// the two follow their owners apart, and both of them jerk to and fro.
void CharacterService::LetDown(Saddle& aSaddle, Actor* apRider, const InterpolationComponent* apMotion, const uint64_t aNow) const noexcept
{
    const auto pose = apMotion && !apMotion->TimePoints.empty() ? Gardner::ReadPose(apMotion->TimePoints.back().Variables) : Gardner::Pose::Unknown;
    aSaddle.Rode |= pose == Gardner::Pose::Mounted;
    // Whoever is only about to get on still stands beside the horse.
    if (pose == Gardner::Pose::Unknown || pose == Gardner::Pose::Mounted || !aSaddle.Rode)
    {
        aSaddle.OffAt = 0;
        return;
    }
    if (!aSaddle.OffAt)
        aSaddle.OffAt = aNow;
    // Getting off takes a moment.
    if (aNow < aSaddle.OffAt + 3000 || aSaddle.Told >= 3)
        return;
    const auto& papyrus = m_world.ctx().at<PapyrusService>();
    const auto* pMounted = papyrus.Get("Actor", "IsOnMount");
    const auto* pDismount = papyrus.Get("Actor", "Dismount");
    aSaddle.OffAt = aNow;
    if (!pMounted || !pDismount || !PapyrusFunction<bool, Actor>(pMounted)(apRider))
        return;
    ++aSaddle.Told;
    const bool gets = PapyrusFunction<bool, Actor>(pDismount)(apRider);
    spdlog::info("Rider {:X} is still in the saddle here and has got off in their own game, getting off {}, try {}", apRider->formID, gets, aSaddle.Told);
}

// A horse and its rider seldom appear in the same moment, and either of them can get another body on the way. Each pair is put
// together once.
void CharacterService::SeatRiders() noexcept
{
    // The clock of the next server can be behind this one.
    if (!m_transport.IsOnline())
    {
        m_saddles.clear();
        m_nextSaddleCheck = 0;
        return;
    }
    const auto now = m_world.GetTick();
    if (m_saddles.empty() || now < m_nextSaddleCheck)
        return;
    m_nextSaddleCheck = now + 250;

    const auto body = [this](const std::optional<entt::entity>& acEntity) -> Actor*
    {
        const auto* pForm = acEntity && m_world.all_of<RemoteComponent>(*acEntity) && !m_world.all_of<WaitingFor3D>(*acEntity) ?
                            m_world.try_get<FormIdComponent>(*acEntity) : nullptr;
        auto* pActor = pForm ? Cast<Actor>(TESForm::GetById(pForm->Id)) : nullptr;
        return pActor && !pActor->IsDeleted() && !pActor->IsDisabled() && !pActor->IsStillLoading() && pActor->GetNiNode() &&
               pActor->parentCell && !pActor->IsDead() ? pActor : nullptr;
    };
    for (auto it = m_saddles.begin(); it != m_saddles.end();)
    {
        const auto horse = Utils::FindEntityByServerId(it->first);
        if (!horse || !m_world.all_of<RemoteComponent>(*horse))
        {
            it = m_saddles.erase(it);
            continue;
        }
        auto& saddle = it.value();
        ++it;
        const auto rider = Utils::FindEntityByServerId(saddle.Rider);
        Actor* const pHorse = body(horse);
        Actor* const pRider = body(rider);
        if (!pHorse || !pRider || !pHorse->IsMount())
            continue;
        const auto* pMotion = m_world.try_get<InterpolationComponent>(*rider);
        if (pRider->formID == saddle.RiderRef && pHorse->formID == saddle.HorseRef)
        {
            LetDown(saddle, pRider, pMotion, now);
            continue;
        }
        // They may have got off long ago.
        if (!pMotion || pMotion->TimePoints.empty() || Gardner::ReadPose(pMotion->TimePoints.back().Variables) != Gardner::Pose::Mounted ||
            !Gardner::WithinReach(pHorse->position, pRider->position, 300.f))
            continue;
        saddle.RiderRef = pRider->formID;
        saddle.HorseRef = pHorse->formID;
        const bool seated = pRider->InitiateMountPackage(pHorse);
        spdlog::info("Put rider {:X} on horse {:X} that has only now appeared, accepted: {}", pRider->formID, pHorse->formID, seated);
    }
}

void CharacterService::OnNotifyMount(const NotifyMount& acMessage) noexcept
{
    // Whoever has no body yet is put into the saddle as soon as they do.
    SetRider(acMessage.MountId, acMessage.RiderId);

    auto remoteView = m_world.view<RemoteComponent, FormIdComponent>();

    const auto riderIt = std::find_if(std::begin(remoteView), std::end(remoteView), [remoteView, Id = acMessage.RiderId](auto entity) { return remoteView.get<RemoteComponent>(entity).Id == Id; });

    if (riderIt == std::end(remoteView))
    {
        spdlog::warn("Rider with remote id {:X} not found.", acMessage.RiderId);
        return;
    }

    auto& riderFormIdComponent = remoteView.get<FormIdComponent>(*riderIt);
    TESForm* pRiderForm = TESForm::GetById(riderFormIdComponent.Id);
    Actor* pRider = Cast<Actor>(pRiderForm);
    if (!pRider)
        return;

    const auto mountIt = std::find_if(std::begin(remoteView), std::end(remoteView), [remoteView, Id = acMessage.MountId](auto entity) { return remoteView.get<RemoteComponent>(entity).Id == Id; });
    if (mountIt == std::end(remoteView))
    {
        spdlog::warn("Cannot apply mount update because mount {:X} is unavailable", acMessage.MountId);
        return;
    }

    const auto& mountFormIdComponent = remoteView.get<FormIdComponent>(*mountIt);
    Actor* pMount = Cast<Actor>(TESForm::GetById(mountFormIdComponent.Id));
    if (!pMount || !pMount->IsMount() || pMount->IsDead() || pRider->IsDead() ||
        remoteView.get<RemoteComponent>(*riderIt).OwnershipEpoch != acMessage.RiderOwnershipEpoch ||
        remoteView.get<RemoteComponent>(*mountIt).OwnershipEpoch != acMessage.MountOwnershipEpoch ||
        m_world.any_of<WaitingFor3D>(*riderIt) || m_world.any_of<WaitingFor3D>(*mountIt))
        return;

    m_saddles[acMessage.MountId] = {acMessage.RiderId, pRider->formID, pMount->formID};
    pRider->InitiateMountPackage(pMount);
}

void CharacterService::OnAddExperienceEvent(const AddExperienceEvent& acEvent) noexcept
{
    m_cachedExperience += acEvent.Experience;
}

void CharacterService::OnNotifySyncExperience(const NotifySyncExperience& acMessage) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();

    if (PlayerCharacter::LastUsedCombatSkill == -1)
        return;

    pPlayer->AddSkillExperience(PlayerCharacter::LastUsedCombatSkill, acMessage.Experience);
}

// Whether the phase waits on a package of an NPC remote here. Packages only complete on the client running the NPC's AI,
// so this copy of the scene can't get past the phase on its own.
static bool IsPhaseStuckOnRemotePackage(BGSScene* apScene, uint32_t aPhaseIndex) noexcept
{
    // A phase with completion conditions ends once they pass, even mid-action, so this copy catches up within milliseconds.
    const BGSScenePhase* pPhase = apScene->phases[aPhaseIndex];
    if (!pPhase || pPhase->HasCompletionConditions())
        return false;

    for (BGSSceneAction* pAction : apScene->actions)
    {
        if (!pAction || pAction->GetType() != BGSSceneAction::Type::kPackage || !pAction->BlocksPhase(aPhaseIndex))
            continue;

        Actor* pActor = Cast<Actor>(apScene->owningQuest ? apScene->owningQuest->GetAliasedRef(pAction->actorId) : nullptr);
        ActorExtension* pExtension = pActor ? pActor->GetExtension() : nullptr;
        if (pExtension && pExtension->IsRemote())
            return true;
    }

    return false;
}

static BGSScene* PlayingScene(Actor* apActor) noexcept
{
    auto* player = PlayerCharacter::Get();
    if (!apActor || !player || !player->parentCell || player->IsDead() || player->actorState.IsBleedingOut() ||
        player->IsStillLoading() || player->IsInCombat() || apActor == player || apActor->IsDeleted() || apActor->IsDisabled() ||
        apActor->IsTemporary() || !apActor->parentCell || apActor->IsStillLoading() || !apActor->GetNiNode() ||
        apActor->GetExtension()->IsPlayer() || apActor->IsDead() || apActor->IsInCombat() || apActor->actorState.IsWeaponDrawn() ||
        apActor->IsMount() || apActor->IsDragon() || apActor->GetCommandingActor() || apActor->GetLeveledPick())
        return nullptr;
    const glm::vec3 diff = apActor->position - player->position;
    const float distance = glm::dot(diff, diff);
    if (!std::isfinite(distance) || distance > 768.f * 768.f)
        return nullptr;
    auto* scene = apActor->GetCurrentScene();
    return scene && scene->isPlaying && scene->currentPhaseIndex < scene->phases.length ? scene : nullptr;
}

void CharacterService::UpdateScenePause() noexcept
{
    auto* ui = UI::Get();
    if (!m_transport.IsOnline() || !ui)
        return;
    // While this game stands still, the server gives its NPCs to a partner. SettleObserverFights keeps this player's own
    // fights for the time after that.
    m_worldPaused = ui->numPausesGame != 0;
    // Never unfreeze a journal save or alter map controls. Offer only an
    // already playing scene. No listener means this is just a local pause.
    const bool paused = ui->numPausesGame && (ui->GetMenuOpen(BSFixedString("Journal Menu")) || ui->GetMenuOpen(BSFixedString("MapMenu")));
    if (paused == m_menuPaused)
        return;
    m_menuPaused = paused;
    if (!paused)
    {
        for (const auto& key : m_offers)
        {
            RequestSceneHandoff withdraw;
            withdraw.Intent = SceneIntent::Withdraw;
            withdraw.Key = key;
            m_transport.Send(withdraw);
        }
        m_offers.clear();
        return;
    }
    if (!m_world.GetPartyService().IsInParty() || ui->GetMenuOpen(BSFixedString("Main Menu")))
        return;

    if (!++m_offerSequence)
        ++m_offerSequence;
    auto view = m_world.view<LocalComponent, FormIdComponent>(entt::exclude<PlayerComponent, ObjectComponent, WaitingFor3D>);
    for (auto entity : view)
    {
        if (m_offers.size() >= 16)
            break;
        const auto id = view.get<FormIdComponent>(entity).Id;
        if (!id || id == 0x14 || id >= 0xff000000u || IsLocalOnly(id))
            continue;
        const auto* scene = PlayingScene(Cast<Actor>(TESForm::GetById(id)));
        RequestSceneHandoff request;
        if (!scene || !m_world.GetModSystem().GetServerModId(scene->formID, request.Key.Scene))
            continue;
        const auto& local = view.get<LocalComponent>(entity);
        request.Intent = SceneIntent::Offer;
        request.Key.Actor = local.Id;
        request.Key.Epoch = local.OwnershipEpoch;
        request.Key.Sequence = m_offerSequence;
        request.Key.Phase = scene->currentPhaseIndex;
        m_offers.push_back(request.Key);
        m_transport.Send(request);
        spdlog::info("Offering paused scene {:X} phase {} for actor {:X}", scene->formID, request.Key.Phase, id);
    }
}

void CharacterService::OnSceneOffer(const NotifySceneOffer& acMessage) noexcept
{
    const auto& key = acMessage.Key;
    auto* ui = UI::Get();
    if (!m_transport.IsOnline() || !ui || ui->numPausesGame || !m_world.GetPartyService().IsInParty() || !key.Scene ||
        ui->GetMenuOpen(BSFixedString("Loading Menu")) || ui->GetMenuOpen(BSFixedString("Main Menu")) ||
        !OwnershipSystem::AcceptRemoteUpdate(m_world, key.Actor, key.Epoch))
        return;
    auto* actor = Utils::GetByServerId<Actor>(key.Actor);
    const auto* scene = PlayingScene(actor);
    if (!scene || IsLocalOnly(actor->formID) || scene->formID != m_world.GetModSystem().GetGameId(key.Scene) ||
        scene->currentPhaseIndex != key.Phase)
        return;
    RequestSceneHandoff request;
    request.Intent = SceneIntent::Accept;
    request.Key = key;
    m_transport.Send(request);
    spdlog::info("Ready for shared scene {:X} phase {} on actor {:X}", scene->formID, key.Phase, actor->formID);
}

// Whether the local copy of the line's scene voices it itself or already did, so the sender's would cut it off and end the
// phase early. A copy stuck in an earlier phase on a remote NPC's package never reaches the line, so it plays the sender's.
static bool IsLineVoicedByLocalScene(BGSScene* pScene, const GameId& acSceneId, uint32_t aScenePhase) noexcept
{
    if (!acSceneId || !pScene || !pScene->isPlaying || pScene->formID != World::Get().GetModSystem().GetGameId(acSceneId))
        return false;

    // At or past the sender's phase. A phase index past the end means the scene is starting or ending here.
    const uint32_t cPhase = pScene->currentPhaseIndex;
    if (cPhase >= aScenePhase || cPhase >= pScene->phases.length)
        return true;

    return !IsPhaseStuckOnRemotePackage(pScene, cPhase);
}

// Whether somebody of this save can speak in this part of the scene
static bool HasOwnSpeaker(BGSScene* apScene, const uint32_t aPhase) noexcept
{
    for (const BGSSceneAction* pAction : apScene->actions)
    {
        if (!pAction || pAction->GetType() != BGSSceneAction::Type::kDialogue || !pAction->IsInPhase(aPhase))
            continue;
        auto* pActor = Cast<Actor>(apScene->owningQuest ? apScene->owningQuest->GetAliasedRef(pAction->actorId) : nullptr);
        if (pActor && !pActor->IsDead() && !pActor->IsDeleted() && !pActor->IsDisabled() && !pActor->IsStillLoading() && pActor->GetNiNode() &&
            !pActor->GetExtension()->IsRemote())
            return true;
    }
    return false;
}

// Whether this save's quest is at another part of its story than a partner's line. The same role can't be in two scenes at once, so
// guards who mourn a comrade here don't storm a tower with the partner's ones. Scenes of other people in the same quest go on
// beside each other. One that waits for a partner's step does not count, because the partner is already past it.
static bool PlaysAnotherPart(BGSScene* apScene) noexcept
{
    auto* pQuest = apScene && !apScene->isPlaying ? apScene->owningQuest : nullptr;
    if (!pQuest)
        return false;
    for (BGSScene* pOther : pQuest->scenes)
    {
        if (!pOther || pOther == apScene || !pOther->isPlaying || (pOther->currentPhaseIndex < pOther->phases.length && IsPhaseStuckOnRemotePackage(pOther, pOther->currentPhaseIndex)))
            continue;
        for (const uint32_t role : pOther->actorIds)
            for (const uint32_t wanted : apScene->actorIds)
                if (role == wanted)
                    return true;
    }
    return false;
}

// Whether this save's own quest gives somebody a part in a scene that it has not come to yet, or that is over here. The quest runs, but the
// scene does not play. A partner's words from there would be the wrong ones out of this mouth. Small talk belongs to quests without a story.
static bool HasPartLater(BGSScene* apScene, const Actor* apActor) noexcept
{
    auto* pQuest = apScene && !apScene->isPlaying ? apScene->owningQuest : nullptr;
    if (!pQuest || !pQuest->IsRunning() || pQuest->stages.Size() < 2)
        return false;
    return std::any_of(apScene->actorIds.begin(), apScene->actorIds.end(), [&](const uint32_t aRole) { return pQuest->GetAliasedRef(aRole) == apActor; });
}

// The body that shows somebody of a partner's game here, which can also be a stand-in
static Actor* FindSpeaker(const World& aWorld, const std::optional<entt::entity> aEntity) noexcept
{
    const auto* pForm = aEntity ? aWorld.try_get<FormIdComponent>(*aEntity) : nullptr;
    auto* pActor = pForm ? Cast<Actor>(TESForm::GetById(pForm->Id)) : nullptr;
    return pActor && !pActor->IsDeleted() && !pActor->IsDisabled() && !pActor->IsStillLoading() && pActor->GetNiNode() ? pActor : nullptr;
}

// While two saves need the same person, each game goes on with its own one. This is the one here.
static std::optional<entt::entity> FindOwnVersion(const World& aWorld, const uint32_t aServerId) noexcept
{
    const auto view = aWorld.view<const FormIdComponent>(entt::exclude<LocalComponent, RemoteComponent, ObjectComponent>);
    const auto it = std::find_if(view.begin(), view.end(), [&](auto entity)
    {
        const auto& form = view.get<const FormIdComponent>(entity);
        return form.Apart && form.ApartFrom == aServerId;
    });
    return it != view.end() ? std::optional(*it) : std::nullopt;
}

// Whether a partner stands close enough to talk to somebody here
static bool HasPartnerBeside(const World& aWorld, const Actor* apActor) noexcept
{
    const auto view = aWorld.view<const PlayerComponent, const RemoteComponent, const FormIdComponent>();
    return std::any_of(view.begin(), view.end(), [&](auto entity)
    {
        const auto* pPartner = FindSpeaker(aWorld, entity);
        return pPartner && Gardner::WithinReach(pPartner->position, apActor->position, 768.f);
    });
}

static Gardner::Listener ListenTo(World& aWorld, const entt::entity aEntity, Actor* apActor, const GameId& acSceneId, uint32_t aScenePhase, bool aApart) noexcept
{
    using Stage = Gardner::Listener::Stage;
    const auto* pTopics = MenuTopicManager::Get();
    const auto* pCopy = aWorld.try_get<RemoteComponent>(aEntity);
    const auto* pScene = apActor->GetCurrentScene();
    Gardner::Listener here{};
    here.Copy = pCopy && apActor->GetExtension()->IsRemote();
    here.Apart = aApart && HasPartnerBeside(aWorld, apActor);
    here.Talking = MenuTopicManager::IsPlayerDialogueSpeaker(apActor);
    here.Busy = pTopics && pTopics->menuOpen;
    here.Fighting = (pCopy && pCopy->WeaponDrawn) || apActor->IsInCombat() || apActor->IsDead();
    if (pScene && pScene->isPlaying)
    {
        const bool cSame = acSceneId && pScene->formID == aWorld.GetModSystem().GetGameId(acSceneId);
        here.Scene = cSame && !IsLineVoicedByLocalScene(apActor->GetCurrentScene(), acSceneId, aScenePhase) ? Stage::Stuck : Stage::Own;
    }
    // A partner's companion has no part in the scenes of this save. If the same one plays here, this save's own companion has the line.
    else if (acSceneId && apActor->GetExtension()->IsBeside() &&
             IsLineVoicedByLocalScene(Cast<BGSScene>(TESForm::GetById(aWorld.GetModSystem().GetGameId(acSceneId))), acSceneId, aScenePhase))
        here.Scene = Stage::Own;
    // The same goes for a guard whom each save has made. If the one of this save has fallen, nobody here says it, and the partner's one does.
    else if (auto* pSame = acSceneId ? Cast<BGSScene>(TESForm::GetById(aWorld.GetModSystem().GetGameId(acSceneId))) : nullptr;
             IsLineVoicedByLocalScene(pSame, acSceneId, aScenePhase) && HasOwnSpeaker(pSame, aScenePhase))
        here.Scene = Stage::Own;
    else if (acSceneId && PlaysAnotherPart(Cast<BGSScene>(TESForm::GetById(aWorld.GetModSystem().GetGameId(acSceneId)))))
        here.Scene = Stage::Own;
    // The two games keep somebody apart because their stories differ.
    else if (acSceneId && aApart && !here.Copy && HasPartLater(Cast<BGSScene>(TESForm::GetById(aWorld.GetModSystem().GetGameId(acSceneId))), apActor))
        here.Scene = Stage::Own;
    return here;
}

void CharacterService::OnDialogueEvent(const DialogueEvent& acEvent) noexcept
{
    if (!m_transport.IsConnected())
        return;

    auto view = m_world.view<FormIdComponent>(entt::exclude<ObjectComponent>);
    auto entityIt = std::find_if(view.begin(), view.end(), [view, formId = acEvent.ActorID](auto entity) { return view.get<FormIdComponent>(entity).Id == formId; });

    if (entityIt == view.end())
        return;

    const auto cLine = Gardner::IdentifyLine(acEvent.VoiceFile);
    const auto cWords = Gardner::WordsOf(acEvent.MenuSpeaker, acEvent.SceneID != 0);
    const auto cNow = m_world.GetTick();
    auto& form = view.get<FormIdComponent>(*entityIt);
    auto& speech = form.Spoken;
    const bool cRepeated = speech.Repeats(cLine, cWords, cNow);
    speech.Begin(cLine, cWords, false, acEvent.Length, cNow);
    // Somebody whom only this save has is of no concern to the other games either. But the partners listen to a talk or a scene,
    // from the ones that they have.
    auto serverIdRes = Utils::GetServerId(*entityIt);
    if (!serverIdRes && (acEvent.MenuSpeaker || acEvent.SceneID) && form.Apart && form.ApartFrom)
        serverIdRes = form.ApartFrom;
    if (cRepeated || !acEvent.Shared || !serverIdRes)
        return;

    DialogueRequest request{};
    request.ServerId = serverIdRes.value();
    request.SoundFilename = acEvent.VoiceFile;
    request.OwnershipEpoch = OwnershipSystem::GetOwnershipEpoch(m_world, *entityIt);
    request.MenuSpeaker = acEvent.MenuSpeaker;
    if (request.MenuSpeaker || acEvent.SceneID)
        spdlog::info("Dialogue actor {:X}, epoch {}, menu {}, scene {:X}, phase {}, length {}", acEvent.ActorID,
                     request.OwnershipEpoch, request.MenuSpeaker, acEvent.SceneID, acEvent.ScenePhase, acEvent.Length);
    if (acEvent.SceneID && m_world.GetModSystem().GetServerModId(acEvent.SceneID, request.SceneId))
        request.ScenePhase = acEvent.ScenePhase;

    m_transport.Send(request);
}

void CharacterService::OnNotifyDialogue(const NotifyDialogue& acMessage) noexcept
{
    SpeakLine(acMessage, false);
}

void CharacterService::SpeakLine(const NotifyDialogue& acMessage, const bool aAgain) noexcept
{
    const auto shared = Utils::FindEntityByServerId(acMessage.ServerId);
    const auto entity = shared ? shared : FindOwnVersion(m_world, acMessage.ServerId);
    Actor* pActor = FindSpeaker(m_world, entity);
    if (!pActor)
        return;

    const auto cLine = Gardner::IdentifyLine(acMessage.SoundFilename);
    const auto cWords = Gardner::WordsOf(acMessage.MenuSpeaker, static_cast<bool>(acMessage.SceneId));
    const auto cNow = m_world.GetTick();
    const auto cHere = ListenTo(m_world, *entity, pActor, acMessage.SceneId, acMessage.ScenePhase, acMessage.Apart || !shared);
    auto& speech = m_world.get<FormIdComponent>(*entity).Spoken;
    if (!Gardner::Hears(cWords, cLine, cHere, speech, cNow))
    {
        // Skyrim starts every line twice, and only the second start tells that it belongs to a scene.
        if (Gardner::TakesBack(cLine, cHere, speech, cNow))
        {
            pActor->StopCurrentDialogue(true);
            speech.Until = cNow;
        }
        // The first start may still wait for its lips.
        if (cHere.Scene == Gardner::Listener::Stage::Own)
            std::erase_if(m_unspoken, [&](const auto& acUnspoken) { return acUnspoken.Line.ServerId == acMessage.ServerId && acUnspoken.Line.SoundFilename == acMessage.SoundFilename; });
        speech.RefusedAt = cNow;
        if (Gardner::TakesBackText(speech, cNow) && m_texts.erase(pActor->formID))
            HideText(pActor->formID);
        spdlog::info("Left out a partner's line of actor {:X}, menu {}, scene {:X} phase {}, talking {}, busy {}, own scene {}, copy {}, file: {}",
                     pActor->formID, acMessage.MenuSpeaker, acMessage.SceneId.BaseId, acMessage.ScenePhase, cHere.Talking, cHere.Busy,
                     static_cast<uint8_t>(cHere.Scene), cHere.Copy, acMessage.SoundFilename);
        return;
    }

    if (acMessage.SceneId || cHere.Apart)
        spdlog::info("Playing shared scene {:X}:{:X} phase {} on actor {:X}, menu {}, apart {}, own words {}, file: {}", acMessage.SceneId.ModId, acMessage.SceneId.BaseId, acMessage.ScenePhase,
                     pActor->formID, acMessage.MenuSpeaker, cHere.Apart, speech.Speaking(cNow) && !speech.Relayed, acMessage.SoundFilename);
    std::erase_if(m_unspoken, [&](const auto& acUnspoken) { return acUnspoken.Line.ServerId == acMessage.ServerId; });
    pActor->StopCurrentDialogue(true);
    const float cLength = pActor->SpeakSound(acMessage.SoundFilename.c_str());
    // The game itself starts such a line a second time.
    if (cLength < 0.f && !aAgain)
    {
        m_unspoken.push_back({acMessage, cNow + 100});
        spdlog::info("Trying a partner's line of actor {:X} once more, the lips were not loaded", pActor->formID);
    }
    speech.Begin(cLine, cWords, true, cLength, cNow);
}

void CharacterService::UpdateLines() noexcept
{
    const auto cNow = m_world.GetTick();
    for (size_t i = 0; i < m_unspoken.size();)
    {
        if (cNow < m_unspoken[i].At)
        {
            ++i;
            continue;
        }
        const auto line = std::move(m_unspoken[i].Line);
        m_unspoken.erase(m_unspoken.begin() + i);
        SpeakLine(line, true);
    }

    const auto* pTopics = MenuTopicManager::Get();
    const bool cBusy = pTopics && pTopics->menuOpen;
    for (auto it = m_texts.begin(); it != m_texts.end();)
    {
        // Once the time is up, nothing would find a body any more that is taken away now.
        const auto* pActor = Cast<Actor>(TESForm::GetById(it->first));
        if (cNow < it->second && !cBusy && pActor && !pActor->IsDeleted() && !pActor->IsDisabled())
        {
            ++it;
            continue;
        }
        HideText(it->first);
        it = m_texts.erase(it);
    }
}

void CharacterService::HideText(const uint32_t aFormId) const noexcept
{
    auto* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    if (auto* pManager = SubtitleManager::Get(); pManager && pActor)
        pManager->HideSubtitle(pActor);
}

void CharacterService::EndLines(const DisconnectedEvent& acEvent) noexcept
{
    m_unspoken.clear();
    // Another save has other people behind the same numbers, and nothing of this on its screen.
    if (!acEvent.ChangedSave)
        for (const auto& [formId, until] : m_texts)
            HideText(formId);
    m_texts.clear();
}

void CharacterService::OnSubtitleEvent(const SubtitleEvent& acEvent) noexcept
{
    // The game takes its own text away itself.
    m_texts.erase(acEvent.SpeakerID);
    if (!m_transport.IsConnected() || !acEvent.Shared)
        return;

    auto view = m_world.view<FormIdComponent>(entt::exclude<ObjectComponent>);
    auto entityIt = std::find_if(view.begin(), view.end(), [view, formId = acEvent.SpeakerID](auto entity) { return view.get<FormIdComponent>(entity).Id == formId; });

    if (entityIt == view.end())
        return;

    auto serverIdRes = Utils::GetServerId(*entityIt);
    if (const auto& form = view.get<FormIdComponent>(*entityIt); !serverIdRes && (acEvent.MenuSpeaker || acEvent.SceneID) && form.Apart && form.ApartFrom)
        serverIdRes = form.ApartFrom;
    if (!serverIdRes)
        return;

    SubtitleRequest request{};
    request.ServerId = serverIdRes.value();
    request.OwnershipEpoch = OwnershipSystem::GetOwnershipEpoch(m_world, *entityIt);
    request.MenuSpeaker = acEvent.MenuSpeaker;
    request.Text = acEvent.Text;
    // Skyrim subtitles do not use a topic pointer. A local form ID cannot be resolved on a peer.
    request.TopicFormId = 0;
    if (acEvent.SceneID && m_world.GetModSystem().GetServerModId(acEvent.SceneID, request.SceneId))
        request.ScenePhase = acEvent.ScenePhase;

    m_transport.Send(request);
}

void CharacterService::OnNotifySubtitle(const NotifySubtitle& acMessage) noexcept
{
    const auto shared = Utils::FindEntityByServerId(acMessage.ServerId);
    const auto entity = shared ? shared : FindOwnVersion(m_world, acMessage.ServerId);
    Actor* pActor = FindSpeaker(m_world, entity);
    const auto* pPlayer = PlayerCharacter::Get();
    auto* pManager = SubtitleManager::Get();
    if (!pActor || !pPlayer || !pManager || acMessage.Text.empty() || !Gardner::WithinReach(pActor->position, pPlayer->position, 2048.f))
        return;

    const auto cWords = Gardner::WordsOf(acMessage.MenuSpeaker, static_cast<bool>(acMessage.SceneId));
    const auto cNow = m_world.GetTick();
    auto& speech = m_world.get<FormIdComponent>(*entity).Spoken;
    if (!Gardner::Reads(cWords, ListenTo(m_world, *entity, pActor, acMessage.SceneId, acMessage.ScenePhase, acMessage.Apart || !shared), speech, cNow))
        return;

    pManager->ShowSubtitle(pActor, acMessage.Text.c_str(), nullptr);
    speech.ReadAt = cNow;
    // Only the end of the voice takes a text away, so one without a voice or behind it would stay.
    m_texts[pActor->formID] = cNow + Gardner::ReadingTime(acMessage.Text.size(), speech.Speaking(cNow) ? speech.Until - cNow : 0);
}

// The server takes back every NPC of the old world on its own, and this game then asks for them again. Nobody would ask
// again for those kept apart because this save disagreed with the old world. The new one may well agree with it.
void CharacterService::OnWorldChangedEvent(const WorldChangedEvent&) noexcept
{
    for (auto it = m_preserved.begin(); it != m_preserved.end();)
        it = it->second == Gardner::Encounter::PreexistingTemporary ? std::next(it) : m_preserved.erase(it);
    auto view = m_world.view<FormIdComponent>(entt::exclude<ObjectComponent, LocalComponent, RemoteComponent, WaitingForAssignmentComponent>);
    for (auto entity : view)
    {
        auto& form = view.get<FormIdComponent>(entity);
        if (form.Id == 0x14 || IsLocalOnly(form.Id))
            continue;
        form.AwaitingReady = true;
        form.Apart = false;
        form.PendingLifeSamples = 0;
        form.NextLifeCheck = {};
    }
    m_nextOutsiderCheck = 0;
}

void CharacterService::MoveActor(const Actor* apActor, const GameId& acWorldSpaceId, const GameId& acCellId, const Vector3_NetQuantize& acPosition) const noexcept
{
    TESObjectCELL* pCell = nullptr;
    if (!acWorldSpaceId)
    {
        const uint32_t cCellId = m_world.GetModSystem().GetGameId(acCellId);
        pCell = Cast<TESObjectCELL>(TESForm::GetById(cCellId));
    }
    // In case of lazy-loading of exterior cells
    else
    {
        const uint32_t cWorldSpaceId = m_world.GetModSystem().GetGameId(acWorldSpaceId);
        TESWorldSpace* const pWorldSpace = Cast<TESWorldSpace>(TESForm::GetById(cWorldSpaceId));
        if (pWorldSpace)
        {
            GridCellCoords coordinates = GridCellCoords::CalculateGridCellCoords(acPosition);
            pCell = pWorldSpace->LoadCell(coordinates.X, coordinates.Y);
        }
    }

    if (!pCell)
    {
        spdlog::error(__FUNCTION__ ": failed to fetch cell to teleport, actor: {:X}, worldspace: {:X}, cell: {:X}, position: {}, {}, {}", apActor->formID, acWorldSpaceId.BaseId, acCellId.BaseId, acPosition.x, acPosition.y, acPosition.z);
        return;
    }

    apActor->MoveTo(pCell, acPosition);
}

void CharacterService::RetryReadyActors() const noexcept
{
    if (!m_transport.IsOnline())
        return;
    static std::chrono::steady_clock::time_point last;
    const auto now = std::chrono::steady_clock::now();
    if (now - last < std::chrono::milliseconds(250))
        return;
    last = now;
    auto view = m_world.view<FormIdComponent>(entt::exclude<ObjectComponent, LocalComponent, RemoteComponent, WaitingForAssignmentComponent>);
    Vector<entt::entity> ready;
    for (auto entity : view)
    {
        auto& form = view.get<FormIdComponent>(entity);
        if (!form.AwaitingReady || now < form.NextLifeCheck)
            continue;
        auto* pActor = Cast<Actor>(TESForm::GetById(form.Id));
        if (!pActor || pActor->IsDeleted() || IsLocalOnly(form.Id))
            form.AwaitingReady = false;
        else if (!pActor->IsDisabled() && !pActor->IsStillLoading() && pActor->parentCell && pActor->GetNiNode())
        {
            form.AwaitingReady = false;
            ready.push_back(entity);
        }
    }
    for (auto entity : ready)
        ProcessNewEntity(entity);
}

void CharacterService::ProcessNewEntity(entt::entity aEntity) const noexcept
{
    if (!m_transport.IsOnline())
        return;

    auto& formIdComponent = m_world.get<FormIdComponent>(aEntity);

    if (IsLocalOnly(formIdComponent.Id))
        return;
    // What is left of a partner's raised body is only here to be seen.
    if (const auto* pReplica = m_world.try_get<NetworkReplica>(aEntity); pReplica && pReplica->Remains)
        return;

    Actor* const pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
    if (!pActor || pActor->IsDeleted() || pActor->IsDisabled() || pActor->IsStillLoading() || !pActor->parentCell)
    {
        formIdComponent.AwaitingReady = pActor && !pActor->IsDeleted() && !pActor->IsTemporary();
        return;
    }

    formIdComponent.AwaitingReady = false;
    // Nobody else hears of a mannequin. What this player dresses it with stays in this game. Only a server tells whether it
    // shares homes, and a place is full of people before there is one.
    if (!m_world.GetServerSettings().SyncPlayerHomes && Gardner::IsMannequin(pActor))
    {
        m_world.remove<EarlyAnimationBufferComponent>(aEntity); // no assignment will ever pick these up
        return;
    }
    if (const auto* pRemoteComponent = m_world.try_get<RemoteComponent>(aEntity))
        spdlog::info("New entity remotely managed, form id: {:X}, server id: {:X}", pActor->formID, pRemoteComponent->Id);
    if (m_world.any_of<RemoteComponent, LocalComponent, WaitingForAssignmentComponent>(aEntity))
        return;

    CacheSystem::Setup(World::Get(), aEntity, pActor);

    RequestServerAssignment(aEntity);
}

// Nobody knows whether a player can get off a horse that is deleted under them, and the next save would hold them like that. So a
// partner's horse outlives the session for as long as this player rides it. No save holds the horse itself.
bool CharacterService::KeepHorse(Actor* apHorse) noexcept
{
    if (!apHorse || !apHorse->IsMount() || RiddenHorse(m_world) != apHorse)
        return false;
    m_lentHorse = {apHorse->GetHandle().handle.iBits, Gardner::g_boundary.Load()};
    spdlog::info("Partner's horse {:X} stays until this player gets off", apHorse->formID);
    return true;
}

void CharacterService::ReturnHorse() noexcept
{
    const auto now = std::chrono::steady_clock::now();
    if (!m_lentHorse.Handle || now < m_lentHorse.NextLook)
        return;
    m_lentHorse.NextLook = now + 1s;
    auto* pHorse = m_lentHorse.Load == Gardner::g_boundary.Load() ? Cast<Actor>(TESObjectREFR::GetByHandle(m_lentHorse.Handle)) : nullptr;
    if (!pHorse || pHorse->IsDeleted() || !pHorse->GetExtension()->IsReplica())
    {
        m_lentHorse = {};
        return;
    }
    const auto* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || pPlayer->IsStillLoading())
        return;
    AnimationVariables variables;
    pPlayer->SaveAnimationVariables(variables);
    const auto pose = Gardner::ReadPose(variables);
    // Getting off takes a moment.
    const bool afoot = pose != Gardner::Pose::Mounted && pose != Gardner::Pose::Unknown;
    if (!std::exchange(m_lentHorse.Afoot, afoot) || !afoot)
        return;
    spdlog::info("Removing partner's horse {:X} that this player has left", pHorse->formID);
    m_lentHorse = {};
    TakeAway(pHorse);
}

// Whoever gets on before the server has said whose horse this is could not report it, and a partner's game would go on running
// the horse under them. Each state of a horse is asked for once.
void CharacterService::TakeReins() noexcept
{
    if (!m_transport.IsOnline())
    {
        m_reins = {};
        m_nextReinsCheck = 0;
        return;
    }
    const auto now = m_world.GetTick();
    if (now < m_nextReinsCheck)
        return;
    m_nextReinsCheck = now + 500;
    const auto* pHorse = RiddenHorse(m_world);
    if (!pHorse || pHorse->formID >= 0xFF000000)
        return;
    // Two players can get on in the same moment, and the first one keeps the reins. The horse stands still under the other one, so
    // this game asks again as soon as the first one has got off. The server can take them for a rider for three seconds longer.
    if (now >= m_reinsAt + 3000 && !HasRider(pHorse))
        m_reins = {};
    const auto copies = m_world.view<FormIdComponent, RemoteComponent>();
    for (const auto entity : copies)
    {
        if (copies.get<FormIdComponent>(entity).Id != pHorse->formID)
            continue;
        const auto& copy = copies.get<RemoteComponent>(entity);
        if (std::exchange(m_reins, {copy.Id, copy.OwnershipEpoch}) != std::pair(copy.Id, copy.OwnershipEpoch))
        {
            m_reinsAt = now;
            OnMountEvent(MountEvent(0x14, pHorse->formID));
        }
        return;
    }
}

void CharacterService::RequestServerAssignment(const entt::entity aEntity) const noexcept
{
    if (!m_transport.IsOnline())
        return;

    static uint32_t sCookieSeed = 0;

    auto& formIdComponent = m_world.get<FormIdComponent>(aEntity);

    auto* pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
    if (!pActor || !pActor->parentCell || IsLocalOnly(formIdComponent.Id))
        return;
    const auto seen = std::chrono::steady_clock::now();
    if (formIdComponent.OwnSince == std::chrono::steady_clock::time_point{})
        formIdComponent.OwnSince = seen;

    TESNPC* pNpc = Cast<TESNPC>(pActor->baseForm);
    if (!pNpc)
        return;

    AssignCharacterRequest message{};

    message.Cookie = sCookieSeed;

    if (!m_world.GetModSystem().GetServerModId(formIdComponent.Id, message.ReferenceId))
    {
        spdlog::error("Server reference id not found for form id {:X}", formIdComponent.Id);
        return;
    }

    if (!m_world.GetModSystem().GetServerModId(pActor->parentCell->formID, message.CellId))
    {
        spdlog::error("Server cell id not found for cell id {:X}", pActor->parentCell->formID);
        return;
    }

    if (const auto pWorldSpace = pActor->GetWorldSpace())
    {
        if (!m_world.GetModSystem().GetServerModId(pWorldSpace->formID, message.WorldSpaceId))
            return;
    }

    message.Position = pActor->position;
    message.Rotation.x = pActor->rotation.x;
    message.Rotation.y = pActor->rotation.z;

    // Serialize the base form
    const auto isPlayer = (formIdComponent.Id == 0x14);
    const auto isTemporary = pActor->formID >= 0xFF000000;

    if (isPlayer)
    {
        pNpc->MarkChanged(0x2000800);
    }

    const auto changeFlags = pNpc->GetChangeFlags();

    if (isPlayer || changeFlags != 0)
    {
        message.ChangeFlags = changeFlags;
        pNpc->Serialize(&message.AppearanceBuffer);
    }

    if (isPlayer)
    {
        auto& entries = message.FaceTints.Entries;

        const auto& tints = PlayerCharacter::Get()->GetTints();

        entries.resize(tints.length);

        for (auto i = 0u; i < tints.length; ++i)
        {
            entries[i].Alpha = tints[i]->alpha;
            entries[i].Color = tints[i]->color;
            entries[i].Type = tints[i]->type;

            if (tints[i]->texture)
                entries[i].Name = tints[i]->texture->name.AsAscii();
        }
    }

    // Keep the legacy wire slot empty. A personal journal is never an entitlement.
    message.CurrentActorData = BuildActorData(pActor);

    // A player replica already receives PlayerFaction in SetPlayerRespawnMode.
    // Importing another save's alliances can recruit unrelated locals.
    if (!isPlayer)
        message.FactionsContent = pActor->GetFactions();
    message.IsDragon = pActor->IsDragon();
    message.IsMount = pActor->IsMount();
    message.Ridden = message.IsMount && RiddenHorse(m_world) == pActor;
    message.IsPlayerSummon = pActor->GetCommandingActor() && pActor->GetCommandingActor()->formID == 0x14;

    if (const TESNPC* pPick = pActor->GetLeveledPick())
    {
        const uint32_t pickFormId = pPick->formID;
        if (m_world.GetModSystem().GetServerModId(pickFormId, message.LeveledNpcPickId))
            spdlog::info("Captured leveled NPC pick {:X} for actor {:X} (base {:X})", pickFormId, pActor->formID, pNpc->formID);
        else
            spdlog::warn("Leveled NPC pick {:X} has no server id, identity sync skipped", pickFormId);
    }
    else if (pNpc->IsTemporary())
    {
        spdlog::info("No leveled pick recoverable for temp base {:X} (actor {:X}), identity sync unavailable", pNpc->formID, pActor->formID);
    }

    if (pNpc->IsTemporary())
        pNpc = pNpc->GetTemplateBase();

    // Whoever has their own one somewhere else sees a stand-in, and so do players of another party with a ridden horse. They
    // need to know its kind.
    if (!isPlayer && pNpc && (isTemporary || !pNpc->IsTemporary()) && !m_world.GetModSystem().GetServerModId(pNpc->formID, message.FormId))
    {
        spdlog::error("Server NPC form id not found for form id {:X}", pNpc->formID);
        if (isTemporary)
            return;
        message.FormId = {};
    }

    if (isTemporary && !isPlayer && !message.IsPlayerSummon)
        spdlog::info("Temporary encounter offer {:X} base {:X} pick {:X} cell {:X} dead {}", pActor->formID, message.FormId.BaseId,
                     message.LeveledNpcPickId.BaseId, message.CellId.BaseId, message.CurrentActorData.IsDead);

    if (!isPlayer)
    {
        message.Need = m_world.GetStoryService().NeedOf(aEntity, pActor);
        message.Errand = formIdComponent.Want.What;
        message.Apart = formIdComponent.Apart;
        message.Settled = seen - formIdComponent.OwnSince >= 10s;
        message.Along = formIdComponent.Along;
        // The party fights all enemies together, also those of two saves. A soldier at this player's side stays one, even if he has been
        // hit by accident or still has a fine to collect.
        const auto* pPlaced = isTemporary ? nullptr : LeveledNpcSystem::GetOriginalBase(pActor);
        const uint32_t made = message.IsPlayerSummon ? 0 : MadeFrom(pActor);
        if (const uint32_t record = pPlaced ? pPlaced->formID : Gardner::Fights(message.Need) && !Gardner::FindSquad(made) ? 0 : made)
            m_world.GetModSystem().GetServerModId(record, message.MadeFrom);
        // The server hears of this fight only with the next list of needs. Whoever gets the NPC before that has to know as well
        // that the weapon is not for its post.
        message.OldFight = formIdComponent.ArmedAt != 0 || pActor->IsInCombat();
    }

    // Serialize actions
    auto* const pExtension = pActor->GetExtension();

    message.OrdinaryEncounter = !isTemporary && !isPlayer &&
        Gardner::CommonKill(pActor->formID, !message.WorldSpaceId, static_cast<bool>(message.LeveledNpcPickId)) && EligibleEncounter(pActor);
    message.Returned = !message.CurrentActorData.IsDead && m_bodiesOf == Gardner::g_boundary.Load() && m_bodies.contains(pActor->formID);
    if (!isTemporary && !isPlayer && !message.CurrentActorData.IsDead && !message.IsPlayerSummon && !message.IsMount)
        message.Outlasts = m_world.GetStoryService().FallsLate(pActor, formIdComponent) ? Gardner::Outlasts::FallsToo :
            Gardner::OutlastsOf(message.Need, m_world.GetStoryService().TooEarly(pActor), EligibleEncounter(pActor), formIdComponent.Waited);
    if (!isTemporary && !isPlayer)
        message.HeldFor = m_world.GetStoryService().HeldFor(pActor);
    message.LatestAction = pExtension->LatestAnimation;
    AnimationSystem::EncodeTarget(m_world, message.LatestAction);
    pActor->SaveAnimationVariables(message.LatestAction.Variables);

    spdlog::info("Request id: {:X}, cookie: {:X}, entity: {:X}", formIdComponent.Id, sCookieSeed, to_integral(aEntity));

    if (m_transport.Send(message))
    {
        m_world.emplace<WaitingForAssignmentComponent>(aEntity, sCookieSeed).Ridden = message.Ridden;

        sCookieSeed++;
    }
}

void CharacterService::CancelServerAssignment(const entt::entity aEntity, const uint32_t aFormId) const noexcept
{
    if (m_world.all_of<RemoteComponent>(aEntity))
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));

        if (pActor && !DeleteReplica(aEntity, pActor))
            TakeBack(aEntity, pActor);

        DeleteRemoteEntityComponents(aEntity);

        return;
    }

    // Keep the cookie until the server response arrives so awarded ownership can be relinquished.
    if (m_world.all_of<WaitingForAssignmentComponent>(aEntity))
    {
        auto& waitingComponent = m_world.get<WaitingForAssignmentComponent>(aEntity);
        waitingComponent.LeftDead |= DepartedDead(aFormId);
        waitingComponent.Cancelled = true;
        return;
    }

    if (m_world.all_of<LocalComponent>(aEntity))
    {
        auto& localComponent = m_world.get<LocalComponent>(aEntity);

        if (Gardner::ReportDepartingKill(true, localComponent.OwnershipEpoch, localComponent.IsDead, DepartedDead(aFormId)))
            ReportDepartingKill(localComponent.Id, localComponent.OwnershipEpoch);

        RequestOwnershipTransfer request{};
        request.ServerId = localComponent.Id;
        request.OwnershipEpoch = localComponent.OwnershipEpoch;
        request.Reason = OwnershipReleaseReason::Relinquish;

        Actor* const pActor = Cast<Actor>(TESForm::GetById(aFormId));
        if (pActor)
        {
            if (!pActor->IsTemporary())
            {
                auto& modSystem = m_world.GetModSystem();

                if (TESWorldSpace* pWorldSpace = pActor->GetWorldSpace())
                {
                    if (!modSystem.GetServerModId(pWorldSpace->formID, request.WorldSpaceId))
                        spdlog::error("World space id not found, despite having a world space, {:X}", pWorldSpace->formID);
                }

                if (TESObjectCELL* pCell = pActor->GetParentCellEx())
                {
                    if (!modSystem.GetServerModId(pCell->formID, request.CellId))
                        spdlog::error("Cell id not found, despite having a cell, {:X}", pCell->formID);
                }

                request.Position = pActor->position;
            }
        }

        spdlog::info(
            "Transferring ownership of local actor, server id: {:X}, epoch: {}, worldspace: {:X}, cell: {:X}, position: "
            "({}, {}, {})",
            request.ServerId, request.OwnershipEpoch, request.WorldSpaceId.BaseId, request.CellId.BaseId, request.Position.x, request.Position.y, request.Position.z);

        m_transport.Send(request);

        m_world.remove<LocalAnimationComponent, LocalComponent>(aEntity);
        // A partner's one whom this game has run last does not wait here for this player. It would come back as somebody new, and
        // the partner would have it twice.
        DeleteReplica(aEntity, pActor);
        return;
    }

    if (const auto* pReplica = m_world.try_get<NetworkReplica>(aEntity); pReplica && pReplica->Remains)
        DeleteReplica(aEntity, Cast<Actor>(TESForm::GetById(aFormId)));
}

Actor* CharacterService::CreateCharacterForEntity(entt::entity aEntity) const noexcept
{
    auto* pWaitingFor3D = m_world.try_get<WaitingFor3D>(aEntity);
    auto* pInterpolationComponent = m_world.try_get<InterpolationComponent>(aEntity);

    if (!pWaitingFor3D || !pInterpolationComponent)
    {
        spdlog::error(__FUNCTION__ ": could not find WaitingFor3D or InterpolationComponent");
        return nullptr;
    }

    auto& acMessage = pWaitingFor3D->SpawnRequest;
    const uint32_t cOwn = acMessage.StandsFor ? m_world.GetModSystem().GetGameId(acMessage.StandsFor) : 0;

    Actor* pActor = nullptr;
    GamePtr<Actor> created;
    Gardner::CopyPlan plan{};
    bool named = false;

    // Custom forms
    if (acMessage.FormId == GameId{})
    {
        TESNPC* pNpc = nullptr;

        if (acMessage.BaseId != GameId{})
        {
            auto* pPick = acMessage.LeveledNpcPickId ? Cast<TESNPC>(TESForm::GetById(m_world.GetModSystem().GetGameId(acMessage.LeveledNpcPickId))) : nullptr;
            auto* pBase = Cast<TESNPC>(TESForm::GetById(m_world.GetModSystem().GetGameId(acMessage.BaseId)));
            // A quest often lends a quiet traveler the body of a bandit from a list. What they are called and whom they attack on sight is
            // in the record of the quest. Made from the bandit alone, they would go for this player, and every guard for them.
            auto* pMade = pPick && acMessage.MadeFrom && !cOwn && !acMessage.IsPlayerSummon ? Cast<TESNPC>(TESForm::GetById(m_world.GetModSystem().GetGameId(acMessage.MadeFrom))) : nullptr;
            // The guards of a city take their bodies from a list of soldiers. This player's own one knows which guard it is.
            if (cOwn && pPick)
            {
                pMade = LeveledNpcSystem::GetOriginalBase(Cast<Actor>(TESForm::GetById(cOwn)));
                // The game forgets who stands far away, but the partner's one was made from the same record.
                if (!pMade && acMessage.MadeFrom)
                    pMade = Cast<TESNPC>(TESForm::GetById(m_world.GetModSystem().GetGameId(acMessage.MadeFrom)));
            }
            if (pMade && !Gardner::LendsBody(pMade->formID, pPick->formID))
                pMade = nullptr;
            plan = Gardner::PlanCopy(pBase ? pBase->formID : 0, pPick ? pPick->formID : 0, cOwn != 0);
            // Creatures that a spell calls come and go, and the horse of another party has nothing to do with this player.
            named = pBase && pBase->actorData.IsUnique() && !acMessage.IsPlayerSummon && !acMessage.StandIn;
            if (!plan.Here || (plan.Fades && acMessage.IsDead))
            {
                spdlog::info("Left out actor {:X} base {:X}:{:X} dead {}, their scripts would change this save", acMessage.ServerId, acMessage.BaseId.BaseId,
                             acMessage.BaseId.ModId, acMessage.IsDead);
                return nullptr;
            }
            // This is the record every NPC of its kind in this save is made from. A quest in the other game may have
            // renamed or changed it there. That must not carry over. Prefer the owner's resolved leveled pick over the
            // lossy template base.
            if (plan.Instead)
                pNpc = LeveledNpcSystem::CreateOwnRecord(Cast<TESNPC>(TESForm::GetById(plan.Instead)), nullptr);
            else
                pNpc = cOwn || pMade ? LeveledNpcSystem::CreateOwnRecord(pMade ? pMade : pBase, pPick) : pPick ? pPick : pBase;
            if (pMade && !plan.Instead)
                spdlog::info("Actor {:X} gets the record {:X} with the body of {:X}", acMessage.ServerId, pMade->formID, pPick->formID);

            if (!pNpc)
            {
                spdlog::error("Failed to retrieve NPC, it will not be spawned, possibly missing mod, base: {:X}:{:X}", acMessage.BaseId.BaseId, acMessage.BaseId.ModId);
                return nullptr;
            }
        }
        else
        {
            pNpc = TESNPC::Create(acMessage.AppearanceBuffer, acMessage.ChangeFlags);
            FaceGenSystem::Setup(m_world, aEntity, acMessage.FaceTints);
        }

        if (!pNpc)
            return nullptr;
        created = Actor::Create(pNpc, acMessage.IsPlayer ? &pInterpolationComponent->Position : nullptr);
        pActor = created;
    }

    auto& remoteComponent = m_world.get<RemoteComponent>(aEntity);

    if (!pActor)
    {
        spdlog::error(__FUNCTION__ ": could not spawn actor for remote server id {:X}.", remoteComponent.Id);
        return nullptr;
    }

    m_world.emplace_or_replace<NetworkReplica>(aEntity, pActor->formID, cOwn, plan.Fades, named).Beside = acMessage.Beside;
    pActor->GetExtension()->SetReplica();
    pActor->GetExtension()->SetRemote(true);
    pActor->GetExtension()->SetStandIn(cOwn != 0);
    pActor->GetExtension()->SetBeside(acMessage.Beside);
    pActor->GetExtension()->SetFades(plan.Fades);
    pActor->rotation.x = acMessage.Rotation.x;
    pActor->rotation.z = acMessage.Rotation.y;
    if (auto* pCell = PlayerCharacter::Get()->parentCell; pCell && !acMessage.IsPlayer)
        pActor->MoveTo(pCell, pInterpolationComponent->Position);
    if (!acMessage.IsPlayer && (!pActor->formID || pActor->IsDeleted()))
    {
        spdlog::warn("The game has deleted the new body of actor {:X}", remoteComponent.Id);
        m_world.remove<NetworkReplica>(aEntity);
        remoteComponent.CachedRefId = 0;
        m_world.get<WaitingFor3D>(aEntity).BodyLost = true;
        return nullptr;
    }
    pActor->SetActorValues(acMessage.InitialActorValues);

    pActor->GetExtension()->SetPlayer(acMessage.IsPlayer);
    pActor->GetExtension()->SetOutsider(acMessage.StandIn || acMessage.IsPlayerSummon);
    if (acMessage.IsPlayer)
    {
        pActor->SetIgnoreFriendlyHit(true);
        pActor->GetExtension()->SetOutsider(m_world.GetServerSettings().SeparateWorlds &&
                                            !m_world.GetPartyService().IsMember(acMessage.PlayerId));
        pActor->SetPlayerRespawnMode();
        m_world.get<RemoteAvatar>(aEntity).Attach(pActor);
    }

    pActor->GetExtension()->SetRemoteCorpse(acMessage.IsDead);
    if (!acMessage.IsPlayer && pActor->IsDead() != acMessage.IsDead)
        acMessage.IsDead ? pActor->Kill() : pActor->Respawn();

    spdlog::info("Spawned character for entity, server id: {:X}", remoteComponent.Id);

    return pActor;
}

ActorData CharacterService::BuildActorData(Actor* apActor) const noexcept
{
    ActorData actorData{};
    actorData.InitialActorValues = apActor->GetEssentialActorValues();
    actorData.InitialInventory = (apActor == PlayerCharacter::Get() || apActor->formID == 0x14)
        ? apActor->GetEquipment() : Gardner::CommonStacks(apActor->GetActorInventory());
    actorData.IsDead = apActor->IsDead();
    actorData.IsWeaponDrawn = apActor->actorState.IsWeaponDrawn();

    return actorData;
}

// Whoever has a part in a quest of this save keeps the face this game gave them, so that no save can ever lack them. It is still the
// same enemy for both games. Only somebody who has none yet, or whose body moves in another way, has to be rebuilt all the same.
static bool KeepsOwnPick(Actor* apActor, const TESNPC* apPick) noexcept
{
    if (!apActor->extraData.Contains(ExtraDataType::AliasInstanceArray) && !apActor->extraData.HasQuestObjectAlias() &&
        !apActor->GetExtension()->KeepsLook())
        return false;
    const auto* pBase = Cast<TESNPC>(apActor->baseForm);
    const auto* pOwn = apActor->GetLeveledPick();
    return pBase && pBase->IsTemporary() && pOwn && pOwn->raceForm.race && apPick->raceForm.race &&
           Gardner::MovesAlike(pOwn->raceForm.race->formID, apPick->raceForm.race->formID);
}

void CharacterService::ApplyLeveledNpcPick(Actor* apActor, const GameId& acPickId) const noexcept
{
    if (acPickId == GameId{} || apActor->IsDead())
        return;

    TESNPC* pBase = Cast<TESNPC>(apActor->baseForm);
    if (!pBase)
        return;

    if (!LeveledNpcSystem::GetOriginalBase(apActor))
    {
        spdlog::warn("Leveled pick {:x}:{:x} received for actor {:X} without an original leveled base, keeping local base", acPickId.ModId, acPickId.BaseId, apActor->formID);
        return;
    }

    const uint32_t cPickId = World::Get().GetModSystem().GetGameId(acPickId);
    if (cPickId == 0)
    {
        spdlog::warn("Leveled NPC pick {:X}:{:X} not resolvable, possibly missing mod, keeping local pick", acPickId.ModId, acPickId.BaseId);
        return;
    }

    TESNPC* pPick = Cast<TESNPC>(TESForm::GetById(cPickId));
    if (!pPick)
    {
        spdlog::warn("Leveled NPC pick {:X} is not an NPC, keeping local pick", cPickId);
        return;
    }

    const TESNPC* pLocalPick = apActor->GetLeveledPick();
    const uint32_t localPickId = pLocalPick ? pLocalPick->formID : 0;

    // Even a pick matching the current base must supersede pending work.
    if (pBase->IsTemporary() && localPickId == cPickId && m_pendingLeveledConforms.find(apActor->formID) == m_pendingLeveledConforms.end())
    {
        spdlog::info("Leveled actor {:X} already matches owner's pick {:X}", apActor->formID, cPickId);
        return;
    }

    if (KeepsOwnPick(apActor, pPick) && !m_pendingLeveledConforms.contains(apActor->formID))
    {
        spdlog::info("Leveled actor {:X} {}, keeping local pick {:X} instead of {:X}", apActor->formID,
                     apActor->GetExtension()->KeepsLook() ? "has been set off here" : "has a part in a quest here", localPickId, cPickId);
        return;
    }

    spdlog::info("Queued leveled NPC reconciliation for actor {:X}, base: {:X}, local pick: {:X}, owner's pick: {:X}",
        apActor->formID, pBase->formID, localPickId, cPickId);

    // Defer reference changes to the service update: cell attach may still own the actor here.
    // Queueing to the runner from a drained task would re-lock its drain mutex.
    // Preserve the stage when a newer pick arrives during a disable or rebuild.
    m_pendingLeveledConforms[apActor->formID] = cPickId;
}

// Somebody whom a partner runs has struck an enemy that still sleeps in this game, and only this one can wake it. A partner's own
// blow costs it health here without a sound. Their companion fights the copy, and that one tells nobody. Both would go on
// with it until this player comes and strikes as well.
void CharacterService::Wake(Actor* apSleeper, Actor* apStriker) const noexcept
{
    if (!apStriker || apStriker->IsDead() || apStriker->IsDeleted() || apSleeper->GetExtension()->IsRemote() || apSleeper->GetExtension()->IsPlayer() ||
        apSleeper->IsDead() || apSleeper->IsDeleted() || apSleeper->IsDisabled() || apSleeper->IsInCombat() || !SleepsInLair(m_world, apSleeper))
        return;
    spdlog::info("Actor {:X} wakes from a blow by {:X} of a partner's game", apSleeper->formID, apStriker->formID);
    apSleeper->StartCombat(apStriker);
}

void CharacterService::WakeStruck(Actor* apStriker) const noexcept
{
    const auto* pReaction = m_world.ctx().at<PapyrusService>().Get("Actor", "GetFactionReaction");
    if (!pReaction)
        return;
    const float ahead = std::cos(apStriker->rotation.z), aside = std::sin(apStriker->rotation.z);
    const auto view = m_world.view<LocalComponent, FormIdComponent>(entt::exclude<PlayerComponent, ObjectComponent>);
    const Vector<entt::entity> entities(view.begin(), view.end());
    for (const auto entity : entities)
    {
        auto* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id));
        if (!pActor || !pActor->GetNiNode() || pActor->parentCell != apStriker->parentCell)
            continue;
        const glm::vec3 way = pActor->position - apStriker->position;
        if (!Gardner::Lair::Struck(way.x * aside + way.y * ahead, way.x * ahead - way.y * aside, way.z) ||
            pActor->GetExtension()->KeepsApart(*apStriker->GetExtension()))
            continue;
        // One draugr that strikes past another one doesn't count. Allies are 2 and friends 3.
        if (PapyrusFunction<int32_t, Actor, Actor*>(pReaction)(pActor, apStriker) < 2)
            Wake(pActor, apStriker);
    }
}

// A sleeping enemy who looks different at the partner's changes as soon as it has got up. If this game runs it before that, getting up
// is the beginning of its fight, and another body would forget whom it is after. So it stays as it is. It can have at once what the
// partner's one carries.
void CharacterService::KeepLook(Actor* apActor) noexcept
{
    const auto it = m_pendingLeveledConforms.find(apActor->formID);
    if (it == m_pendingLeveledConforms.end() || apActor->GetExtension()->Reconciliation != ActorExtension::ReconciliationStage::None ||
        !SleepsInLair(m_world, apActor))
        return;
    apActor->GetExtension()->SetKeepsLook(true);
    if (const auto* pPick = Cast<TESNPC>(TESForm::GetById(it->second)); pPick && KeepsOwnPick(apActor, pPick))
        m_pendingLeveledConforms.erase(it);
}

// Brings back whoever a rebuild has switched off, however it ended. The connection can break, somebody can die, or their cell can
// go away and take a request with it. Every save made from then on would lack them.
void CharacterService::SwitchOnAgain(const bool aPaused) noexcept
{
    using ReconciliationStage = ActorExtension::ReconciliationStage;
    constexpr uint32_t cPatience = 300;
    constexpr uint32_t cUpdatesPerCall = 60;
    constexpr uint32_t cMostCalls = 30;

    for (auto it = m_switchedOff.begin(); it != m_switchedOff.end();)
    {
        const uint32_t cFormId = it->first;
        auto* pActor = Cast<Actor>(TESForm::GetById(cFormId));
        // Unloaded, or just being loaded. The game keeps them switched off until they are here again.
        if (pActor ? pActor->IsStillLoading() : cFormId < 0xFF000000)
        {
            ++it;
            continue;
        }
        if (!pActor || pActor->IsDeleted())
        {
            it = m_switchedOff.erase(it);
            continue;
        }

        auto& person = m_switchedOff[cFormId];
        auto& stage = pActor->GetExtension()->Reconciliation;
        const bool off = pActor->IsDisabled();
        person.Off |= off;
        if (!aPaused)
            ++person.Updates;

        if (stage == ReconciliationStage::WaitingForDisable)
        {
            if (person.Updates < cPatience)
            {
                ++it;
                continue;
            }
            spdlog::warn("Gave up the rebuild of leveled actor {:X}, disabled: {}, has 3D: {}", cFormId, off, pActor->GetNiNode() != nullptr);
            stage = ReconciliationStage::None;
            m_pendingLeveledConforms.erase(cFormId);
        }

        if (!off)
        {
            // Not carried out yet, or never.
            if (!person.Off && person.Updates < cPatience)
                ++it;
            else
                it = m_switchedOff.erase(it);
            continue;
        }

        if (person.Calls && person.Updates < cUpdatesPerCall)
        {
            ++it;
            continue;
        }
        // Something in the game keeps them off by now, for example the parent they are enabled with.
        if (person.Calls == cMostCalls)
        {
            spdlog::error("Could not switch leveled actor {:X} on again", cFormId);
            it = m_switchedOff.erase(it);
            continue;
        }
        pActor->EnableImpl();
        ++person.Calls;
        person.Updates = 0;
        ++it;
    }
}

void CharacterService::ProcessLeveledConforms() noexcept
{
    using ReconciliationStage = ActorExtension::ReconciliationStage;

    // Another save has its own people.
    if (const uint64_t save = Gardner::g_boundary.Load(); m_switchedOffIn != save)
    {
        m_switchedOff.clear();
        m_switchedOffIn = save;
    }

    if (m_pendingLeveledConforms.empty() && m_switchedOff.empty())
        return;

    // Never touch references while the loading screen is up - the cell attach
    // owns them and mutating mid-stream crashes the loader
    UI* pUI = UI::Get();
    if (pUI && pUI->GetMenuOpen(BSFixedString("Loading Menu")))
        return;

    const bool paused = pUI && pUI->numPausesGame;

    for (auto it = m_pendingLeveledConforms.begin(); it != m_pendingLeveledConforms.end();)
    {
        const uint32_t cPickFormId = it->second;

        Actor* pActor = Cast<Actor>(TESForm::GetById(it->first));
        TESNPC* pPick = Cast<TESNPC>(TESForm::GetById(cPickFormId));
        if (!pActor || pActor->IsDeleted() || !pPick)
        {
            if (pActor)
                pActor->GetExtension()->Reconciliation = ReconciliationStage::None;

            it = m_pendingLeveledConforms.erase(it);
            continue;
        }

        auto& stage = pActor->GetExtension()->Reconciliation;
        // A live actor can die while the native disable is queued. Never
        // reroll the corpse or leave it hidden by our own disable.
        if (pActor->IsDead())
        {
            if (stage == ReconciliationStage::WaitingForDisable && !pActor->IsDisabled())
            {
                ++it;
                continue;
            }
            stage = ReconciliationStage::None;
            it = m_pendingLeveledConforms.erase(it);
            continue;
        }
        if (stage == ReconciliationStage::WaitingFor3D)
        {
            const auto* pCell = pActor->GetParentCellEx();
            if (!pCell || !pCell->IsAttached())
            {
                spdlog::info("Abandoning leveled NPC reconciliation for actor {:X} because its cell is not attached, pick: {:X}, cell state: {}, disabled: {}",
                    it->first, cPickFormId, pCell ? static_cast<int>(pCell->cellState) : -1, pActor->IsDisabled());
                stage = ReconciliationStage::None;
                it = m_pendingLeveledConforms.erase(it);
                continue;
            }

            if (pActor->IsDisabled() || !pActor->GetNiNode())
            {
                ++it;
                continue;
            }

            if (pActor->baseForm && pActor->baseForm->IsTemporary() && pActor->GetLeveledPick() == pPick)
            {
                InventoryService::RepairOutfit(pActor, nullptr);
                // The body before may have followed its owner's one in a fight already. This one has nothing in its hand yet.
                const auto entity = FindForm(m_world, it->first);
                if (const auto* pCopy = entity ? m_world.try_get<RemoteComponent>(*entity) : nullptr)
                {
                    pActor->GetExtension()->Stance = ActorExtension::WeaponStance::Unknown;
                    pActor->actorState.flags2 &= ~(7u << 5);
                    m_weaponDrawUpdates[it->first] = {pCopy->WeaponDrawn};
                }
                spdlog::info("Completed leveled NPC reconciliation for actor {:X}, base: {:X}, pick: {:X}", it->first, pActor->baseForm->formID, cPickFormId);
                stage = ReconciliationStage::None;
                it = m_pendingLeveledConforms.erase(it);
                continue;
            }

            // A newer pick arrived during the rebuild; start its disable now.
            stage = ReconciliationStage::None;
        }

        if (stage == ReconciliationStage::WaitingForDisable)
        {
            if (!pActor->IsDisabled() || pActor->GetNiNode())
            {
                spdlog::debug("Waiting for leveled actor {:X} to finish disabling before applying pick {:X}, disabled: {}, has 3D: {}",
                    it->first, cPickFormId, pActor->IsDisabled(), pActor->GetNiNode() != nullptr);
                ++it;
                continue;
            }

            if (!LeveledNpcSystem::ApplyPick(pActor, pPick))
            {
                spdlog::warn("Could not rebuild leveled actor {:X} from its original base and pick {:X}, keeping local base", it->first, cPickFormId);
                stage = ReconciliationStage::None;
                it = m_pendingLeveledConforms.erase(it);
                continue;
            }

            // Recompute the graph descriptor after changing picks; stale variable indices can cause out-of-bounds writes.
            pActor->GetExtension()->GraphDescriptorHash = 0;

            // Enable can return before the rebuilt 3D is available to discovery.
            stage = ReconciliationStage::WaitingFor3D;
            spdlog::info("Re-enabling conformed leveled actor {:X}, base: {:X}, pick: {:X}, waiting for 3D",
                it->first, pActor->baseForm->formID, cPickFormId);
            ++it;
            continue;
        }

        if (!pActor->loadedState && !LeveledNpcSystem::IsLeveledNpcBase(Cast<TESNPC>(pActor->baseForm)))
        {
            // Wait for distant actors to load 3D; newer picks replace pending work and disconnects clear it.
            // Unresolved shells bypass this wait because they need a pick before they can load a model.
            ++it;
            continue;
        }

        // The last request for them is still on its way, for example right after a new connection. Or the game or a quest has
        // switched them off by now, and then nobody may bring them back.
        if (m_switchedOff.contains(it->first) || pActor->IsDisabled())
        {
            ++it;
            continue;
        }

        // The part in a quest can have come while they were too far away.
        if (KeepsOwnPick(pActor, pPick))
        {
            spdlog::info("Leveled actor {:X} has a part in a quest by now, keeping local pick", it->first);
            it = m_pendingLeveledConforms.erase(it);
            continue;
        }

        // To switch off a sleeping enemy takes it out of its lair as well. It changes as soon as it has got up.
        if (SleepsInLair(m_world, pActor))
        {
            ++it;
            continue;
        }

        // Players save from a menu, and nobody knows whether the game can finish this while one stops it.
        if (paused)
        {
            ++it;
            continue;
        }

        // DisableImpl() is asynchronous: it only queues a request to disable this actor.
        // Wait for the disabled flag and old 3D removal before changing the base.
        pActor->DisableImpl();
        stage = ReconciliationStage::WaitingForDisable;
        m_switchedOff[it->first] = {};
        ++it;
    }

    SwitchOnAgain(paused);
}

void CharacterService::RunLocalUpdates() const noexcept
{
    // Remote clients show actors about one snapshot interval late, so players, mounts and actors in combat get every snapshot
    // and the rest every few. Assumes 60+ fps: 30ms keeps 60 fps gaps at two frames, with 33ms most were three (~25 Hz).
    constexpr auto cDelayBetweenSnapshots = 30ms;
    constexpr uint32_t cLowPrioritySnapshotDivider = 3;
    // After a fight every snapshot goes on for a moment. The others need it to fall back a little without running out of them.
    constexpr uint64_t cCalmNotice = 800;
    // Movement is unreliable, keeping each message around a single packet (~120 bytes per humanoid) means a lost packet
    // only drops a few actors
    constexpr size_t cMaxActorsPerMovementMessage = 8;

    static std::chrono::steady_clock::time_point lastSnapshotTimePoint;
    static uint32_t snapshotCount = 0;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSnapshotTimePoint < cDelayBetweenSnapshots)
        return;

    lastSnapshotTimePoint = now;
    const bool cIsFullSnapshot = ++snapshotCount % cLowPrioritySnapshotDivider == 0;

    RequestActionEvents actionsMessage;

    ClientReferencesMoveRequest movementMessage;
    movementMessage.Tick = m_world.GetTick();
    const auto* pUI = UI::Get();
    movementMessage.Paused = pUI && pUI->numPausesGame != 0;

    const auto* pPlayer = PlayerCharacter::Get();
    auto animatedLocalView = m_world.view<LocalComponent, LocalAnimationComponent, FormIdComponent>();

    for (auto entity : animatedLocalView)
    {
        auto& localComponent = animatedLocalView.get<LocalComponent>(entity);
        auto& animationComponent = animatedLocalView.get<LocalAnimationComponent>(entity);
        auto& formIdComponent = animatedLocalView.get<FormIdComponent>(entity);

        auto* pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
        if (!pActor)
            continue;

        if (pActor != pPlayer && (localComponent.IsDead || pActor->IsDead() || pActor->actorState.IsBleedingOut()))
        {
            animationComponent.Actions.clear();
            continue;
        }
        // Remote clients play actions on the same timeline as movement, by the time playback reaches an action it waits
        // for the snapshot after it anyway, so sending actions along with that snapshot doesn't delay them
        AnimationSystem::SerializeActions(actionsMessage, localComponent, animationComponent);

        const bool cFights = pActor->IsInCombat();
        if (cFights)
            localComponent.FoughtAt = movementMessage.Tick;
        const bool cIsCalm = pActor != pPlayer && !pActor->IsMount() && !cFights;
        if (!cIsFullSnapshot && cIsCalm && !(localComponent.FoughtAt && movementMessage.Tick < localComponent.FoughtAt + cCalmNotice))
            continue;

        if (movementMessage.Updates.size() == cMaxActorsPerMovementMessage)
        {
            m_transport.Send(movementMessage, TiltedPhoques::kUnreliable);
            movementMessage.Updates.clear();
        }

        auto& sample = movementMessage.Updates[localComponent.Id];
        sample.OwnershipEpoch = localComponent.OwnershipEpoch;
        sample.Calm = cIsCalm;
        AnimationSystem::SerializeMovement(m_world, pActor, sample);
        if (!sample.IsValid())
        {
            movementMessage.Updates.erase(localComponent.Id);
            continue;
        }
        if (localComponent.Rise.Observe(movementMessage.Tick, Gardner::AtStation(Gardner::ReadPose(sample.Variables)), pActor->GetExtension()->Attempts.Tried))
        {
            // As an idle the others see it too. The event alone frees at least this body. This is ResetRoot, which has no condition.
            const bool played = pActor->PlayIdle(Cast<TESIdleForm>(TESForm::GetById(0xE6538)));
            if (!played)
            {
                BSFixedString event("IdleForceDefaultState");
                pActor->SendAnimationEvent(&event);
            }
            spdlog::info("Actor {:X} walked on in the pose of the former owner and stands up, idle {}", pActor->formID, played);
        }
        if (pActor == pPlayer || pActor->IsTemporary() || pActor->GetExtension()->IsPlayer() ||
            pActor->GetExtension()->IsRemote() || !Gardner::HasMotionSlots(sample.Variables))
            continue;
        const bool speaking = MenuTopicManager::IsPlayerDialogueSpeaker(pActor);
        if (speaking && !pActor->IsInCombat())
            Gardner::SettleFeet(sample.Variables);
        auto& routine = localComponent.RoutineCheck;
        if (!cIsFullSnapshot)
            continue;
        const bool free = !speaking && !pActor->IsInCombat() && !pActor->actorState.IsWeaponDrawn() &&
                          !pActor->IsDisabled() && !pActor->IsDeleted() && !pActor->IsStillLoading() &&
                          pActor->parentCell && pActor->GetNiNode() && !pActor->actorState.IsBleedingOut();
        if (!routine.Observe(movementMessage.Tick, sample.Position.x, sample.Position.y, sample.Position.z,
                             Gardner::MovingOnFoot(sample.Variables), free))
            continue;
        if (pActor->IsEssential() || pActor->GetCommandingActor() || pActor->GetCurrentScene() ||
            pActor->extraData.Contains(ExtraDataType::AliasInstanceArray) || pActor->extraData.HasQuestObjectAlias())
        {
            routine.Defer();
            continue;
        }
        const auto* vm = m_world.ctx().at<PapyrusService>().Get("Actor", "EvaluatePackage");
        const auto* sit = m_world.ctx().at<PapyrusService>().Get("Actor", "GetSitState");
        if (vm && sit && PapyrusFunction<int32_t, Actor>(sit)(pActor) == 0)
        {
            spdlog::info("Rechecking daily routine for {:X} after handoff {}", pActor->formID, routine.Adopted);
            PapyrusFunction<void, Actor>{vm}(pActor);
        }
        else
            routine.Defer();
    }

    if (!actionsMessage.Actions.empty())
        m_transport.Send(actionsMessage);

    // NoNagle on the last message sends everything queued this frame right away, in as few packets as possible
    if (!movementMessage.Updates.empty())
        m_transport.Send(movementMessage, TiltedPhoques::kUnreliableNoNagle);
}

bool CharacterService::SleepsOn(const entt::entity aEntity, Actor* apActor) noexcept
{
    auto* pAnimation = m_world.try_get<RemoteAnimationComponent>(aEntity);
    if (!pAnimation || apActor->GetExtension()->IsPlayer())
        return false;
    auto& lair = pAnimation->Lair;
    if (!lair.Known && apActor->GetNiNode())
    {
        lair.Look(SleepsInLair(m_world, apActor), m_world.GetTick());
        if (lair.Sleeps)
        {
            const auto* pFirst = pAnimation->TimePoints.empty() ? nullptr : &pAnimation->TimePoints.front();
            spdlog::info("Copy of actor {:X} sleeps on, seen {} ms before, {} moves to replay, next one {:X} {} state {:X}", apActor->formID,
                         m_world.GetTick() - lair.SeenAt, pAnimation->ReplayCount, pFirst ? pFirst->ActionId : 0,
                         pFirst ? pFirst->EventName.c_str() : "", pFirst ? pFirst->State1 : 0);
        }
    }
    if (lair.Sleeps)
        apActor->GetExtension()->LairAt = std::chrono::steady_clock::now();
    const auto& motion = m_world.get<InterpolationComponent>(aEntity);
    if (!lair.Sleeps || motion.TimePoints.empty())
        return lair.Sleeps;

    // The clock of what the copy shows stands still while nothing is heard of the owner's one. This one never does.
    const auto tick = m_world.GetTick();
    const auto& position = motion.TimePoints.back().Position;
    const float distance = glm::distance(glm::vec3(apActor->position), position);
    lair.See(distance, tick);
    if (!lair.LeftBehind(tick))
        return Gardner::Lair::SameSpot(distance);

    // Out of the furniture for the engine and the script, and out of the pose for the eye
    spdlog::info("Actor {:X} is up in the owner's game and asleep here, {} away", apActor->formID, distance);
    if (apActor->parentCell)
        apActor->MoveTo(apActor->parentCell, position);
    pAnimation->ResetAnimationGraphForReplay = true;
    m_weaponDrawUpdates[apActor->formID] = {m_world.get<RemoteComponent>(aEntity).WeaponDrawn};
    return false;
}

void CharacterService::RunRemoteUpdates() noexcept
{
    // Each remote actor is played back on its owner's timeline, only as far behind as its snapshots need, see PlaybackClock.
    // Playback can only rely on snapshots that have been handled, so it runs on the time they were last picked up at.
    const double cNow = m_transport.GetLastPollTime();
    const uint64_t tick = m_world.GetTick();
    const auto held = [tick](Actor* apActor, RemoteComponent& aRemote)
    {
        const auto* ext = apActor->GetExtension();
        if (!ext || ext->IsRemoteCorpse() || ext->IsPlayer())
            return ext && ext->IsRemoteCorpse();
        const bool down = apActor->actorState.IsBleedingOut();
        aRemote.Posture.TrackBody(down);
        return apActor->IsDead() || down || aRemote.Posture.Holding(aRemote.OwnershipEpoch, tick);
    };

    const auto resolve = [this](entt::entity aEntity, uint32_t aId) -> Actor*
    {
        auto* actor = Cast<Actor>(TESForm::GetById(aId));
        auto* avatar = m_world.try_get<RemoteAvatar>(aEntity);
        if (avatar && (!Gardner::g_boundary.Current(avatar->Arrival.Session) || !avatar->Matches(actor)))
            return nullptr;
        return actor;
    };

    // Interpolation has to keep running even if the actor is not in view, otherwise we will never know if we need to spawn it
    auto interpolatedEntities = m_world.view<RemoteComponent, InterpolationComponent>();

    for (auto entity : interpolatedEntities)
    {
        auto* pFormIdComponent = m_world.try_get<FormIdComponent>(entity);
        auto& interpolationComponent = interpolatedEntities.get<InterpolationComponent>(entity);

        Actor* pActor = pFormIdComponent ? resolve(entity, pFormIdComponent->Id) : nullptr;

        // Keep consuming the remote clock without forcing a position, graph or
        // rotation over the engine's death animation.
        if (pActor && (held(pActor, interpolatedEntities.get<RemoteComponent>(entity)) || SleepsOn(entity, pActor)))
            pActor = nullptr;
        InterpolationSystem::Update(pActor, interpolationComponent, cNow);
    }

    auto animatedView = m_world.view<RemoteComponent, RemoteAnimationComponent, InterpolationComponent, FormIdComponent>();

    for (auto entity : animatedView)
    {
        auto& animationComponent = animatedView.get<RemoteAnimationComponent>(entity);
        auto& formIdComponent = animatedView.get<FormIdComponent>(entity);

        auto* pActor = resolve(entity, formIdComponent.Id);
        if (!pActor)
            continue;

        // Actions run on the clock the interpolation pass above just advanced, so the body and its animations stay in step
        const auto cTick = InterpolationSystem::GetPlaybackTick(animatedView.get<InterpolationComponent>(entity));

        if (held(pActor, animatedView.get<RemoteComponent>(entity)))
        {
            // Do not play queued swings in a burst when the actor stands.
            // Keep LastProcessedAction for decoding the next wire difference.
            animationComponent.TimePoints.clear();
            animationComponent.ReplayCount = 0;
            animationComponent.ResetAnimationGraphForReplay = false;
            continue;
        }
        AnimationSystem::Update(m_world, pActor, animationComponent, cTick);
        AnimationSystem::StartWalking(pActor, animationComponent, animatedView.get<InterpolationComponent>(entity), tick);
    }

    auto facegenView = m_world.view<FormIdComponent, FaceGenComponent>();

    for (auto entity : facegenView)
    {
        auto& formIdComponent = facegenView.get<FormIdComponent>(entity);
        auto& faceGenComponent = facegenView.get<FaceGenComponent>(entity);

        auto* pActor = resolve(entity, formIdComponent.Id);
        if (!pActor)
            continue;

        FaceGenSystem::Update(m_world, pActor, faceGenComponent);
    }

    auto waitingView = m_world.view<FormIdComponent, WaitingFor3D>();

    const Vector<entt::entity> arrivals(waitingView.begin(), waitingView.end());
    Vector<entt::entity> readyEntities;
    for (auto entity : arrivals)
    {
        auto& formIdComponent = waitingView.get<FormIdComponent>(entity);
        auto& waitingFor3D = waitingView.get<WaitingFor3D>(entity);

        Actor* pActor = resolve(entity, formIdComponent.Id);
        if (!pActor || !pActor->GetNiNode() || pActor->IsStillLoading() || pActor->IsDeleted() || pActor->IsDisabled() ||
            !pActor->parentCell || !pActor->parentCell->IsAttached() ||
            pActor->GetExtension()->Reconciliation != ActorExtension::ReconciliationStage::None)
            continue;

        // By now, the actor has materialized in the world and is ready for further setup

        if (!waitingFor3D.SpawnRequest.IsPlayer && m_world.GetStoryService().PartWays(entity, pActor, waitingFor3D.SpawnRequest.IsDead))
            continue;

        const auto* pReplica = m_world.try_get<NetworkReplica>(entity);
        InventoryService::BindInventory(m_world, entity, pActor, waitingFor3D.SpawnRequest.InventoryContent, pReplica && pReplica->RefId == pActor->formID);
        pActor->SetFactions(waitingFor3D.SpawnRequest.FactionsContent);

        const auto& inventoryEntries = waitingFor3D.SpawnRequest.InventoryContent.Entries;
        for (const auto& change : waitingFor3D.PendingEquipmentChanges)
        {
            if (!formIdComponent.SharedInventory)
                break;
            // Items removed again before the 3D loaded are gone from the inventory, don't equip them back
            const bool isInventoryItem = !change.IsSpell && !change.IsShout;
            if (isInventoryItem && std::none_of(inventoryEntries.begin(), inventoryEntries.end(), [&change](const auto& acEntry) { return acEntry.BaseId == change.ItemId && acEntry.Count > 0; }))
                continue;

            InventoryService::ApplyEquipmentChange(pActor, change);
        }

        if (!waitingFor3D.SpawnRequest.IsDead && !waitingFor3D.SpawnRequest.ActionsToReplay.Actions.empty())
        {
            pActor->LoadAnimationVariables(waitingFor3D.SpawnRequest.ActionsToReplay.Actions[0].Variables);
        }

        m_weaponDrawUpdates[pActor->formID] = {waitingFor3D.SpawnRequest.IsWeaponDrawn};
        if (auto* pCopy = m_world.try_get<RemoteComponent>(entity))
            pCopy->WeaponDrawn = waitingFor3D.SpawnRequest.IsWeaponDrawn;

        if (waitingFor3D.SpawnRequest.RiderId)
            SetRider(waitingFor3D.SpawnRequest.ServerId, waitingFor3D.SpawnRequest.RiderId);

        pActor->GetExtension()->SetRemoteCorpse(waitingFor3D.SpawnRequest.IsDead);
        if (!waitingFor3D.SpawnRequest.IsPlayer && pActor->IsDead() != waitingFor3D.SpawnRequest.IsDead)
            waitingFor3D.SpawnRequest.IsDead ? pActor->Kill() : pActor->Respawn();

        if (pActor->IsVampireLord())
            pActor->FixVampireLordModel();

        readyEntities.push_back(entity);

        spdlog::info("Applied 3D for actor, form id: {:X}, dead: {}", pActor->formID, pActor->IsDead());
    }

    for (auto entity : readyEntities)
    {
        m_world.remove<WaitingFor3D>(entity);

        // Reprocess the remote actor now that an ownership grant can be accepted without immediately declining it.
        ProcessNewEntity(entity);
        if (auto* avatar = m_world.try_get<RemoteAvatar>(entity); avatar && avatar->Handle)
            avatar->Pin.Release();
    }
    SeatRiders();
}

void CharacterService::RunFactionsUpdates() const noexcept
{
    static std::chrono::steady_clock::time_point lastSendTimePoint;
    constexpr auto cDelayBetweenSnapshots = 2000ms;
    // A whole town can change hands at once, and the message counts no further than 255. The rest comes with the next one.
    constexpr size_t cMaxActorsPerMessage = 64;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSendTimePoint < cDelayBetweenSnapshots)
        return;

    lastSendTimePoint = now;

    RequestFactionsChanges message;

    auto factionedActors = m_world.view<LocalComponent, CacheComponent, FormIdComponent>();
    for (auto entity : factionedActors)
    {
        auto& formIdComponent = factionedActors.get<FormIdComponent>(entity);
        auto& localComponent = factionedActors.get<LocalComponent>(entity);
        auto& cacheComponent = factionedActors.get<CacheComponent>(entity);

        const auto* pForm = TESForm::GetById(formIdComponent.Id);
        const auto* pActor = Cast<Actor>(pForm);
        if (!pActor || formIdComponent.Id == 0x14 || m_world.all_of<PlayerComponent>(entity))
            continue;

        // Check if cached factions and current factions are identical
        auto factions = pActor->GetFactions();

        if (cacheComponent.FactionsContent == factions)
            continue;

        cacheComponent.FactionsContent = factions;

        // If not send the current factions and replace the cached factions
        message.OwnershipEpochs[localComponent.Id] = localComponent.OwnershipEpoch;
        message.Changes[localComponent.Id] = factions;
        if (message.Changes.size() == cMaxActorsPerMessage)
            break;
    }

    if (!message.Changes.empty())
        m_transport.Send(message);
}

void CharacterService::UpdateSummoners() noexcept
{
    const uint64_t now = m_world.GetTick();
    if (now < m_nextSummonCheck || !m_transport.IsOnline())
        return;
    m_nextSummonCheck = now + 500;

    // A caster can arrive after the effect, or get a new handle on recovery.
    // Resolve the player afresh without borrowing the observing player's handle.
    auto actors = m_world.view<RemoteComponent, FormIdComponent>(entt::exclude<PlayerComponent>);
    auto players = m_world.view<RemoteComponent, FormIdComponent, PlayerComponent, NetworkReplica>();
    for (auto entity : actors)
    {
        const auto& remote = actors.get<RemoteComponent>(entity);
        if (!remote.SummonerId || remote.SummonerId == m_transport.GetLocalPlayerId())
            continue;
        const auto form = actors.get<FormIdComponent>(entity).Id;
        auto* pSummon = Cast<Actor>(TESForm::GetById(form));
        if (!pSummon || pSummon->IsDeleted() || pSummon->IsDisabled() || pSummon->IsStillLoading() ||
            !pSummon->GetExtension()->IsRemote() || pSummon->GetExtension()->IsPlayer() || pSummon->IsDead())
            continue;
        bool master = false;
        for (auto player : players)
        {
            if (players.get<PlayerComponent>(player).Id != remote.SummonerId)
                continue;
            const auto id = players.get<FormIdComponent>(player).Id;
            if (players.get<NetworkReplica>(player).RefId != id || id == 0x14)
                continue;
            auto* pCaster = Cast<Actor>(TESForm::GetById(id));
            if (!pCaster || !pCaster->GetExtension()->IsRemotePlayer() || pCaster->IsDeleted() || pCaster->IsDisabled() || pCaster->IsStillLoading())
                break;
            if (pSummon->GetCommandingActor() != pCaster)
            {
                pSummon->SetCommandingActor(pCaster->GetHandle());
                if (pSummon->GetCommandingActor() == pCaster)
                    spdlog::info("Bound summon {:X} to its remote caster", form);
            }
            master = pSummon->GetCommandingActor() == pCaster;
            break;
        }
        // Without its master it would be a wild creature to everybody here.
        pSummon->GetExtension()->SetOutsider(!master);
    }
}

void CharacterService::RunSpawnUpdates() const noexcept
{
    auto* player = PlayerCharacter::Get();
    auto* ui = UI::Get();
    if (!m_transport.IsOnline() || !player || !player->parentCell || !player->parentCell->IsAttached() ||
        player->IsStillLoading() || !ui || ui->GetMenuOpen(BSFixedString("Loading Menu")) ||
        ui->GetMenuOpen(BSFixedString("Main Menu")))
        return;

    auto invisibleView = m_world.view<RemoteComponent, InterpolationComponent, RemoteAnimationComponent, WaitingFor3D>(entt::exclude<FormIdComponent>);
    Vector<entt::entity> entities(invisibleView.begin(), invisibleView.end());
    const uint64_t now = m_world.GetTick();
    for (auto it = m_lostPlayers.begin(); it != m_lostPlayers.end();)
    {
        const auto& lost = it->second;
        if (now < lost.LostAt || now - lost.LostAt > 20000 || !Gardner::g_boundary.Current(lost.Session))
            it = m_lostPlayers.erase(it);
        else
            ++it;
    }
    for (auto entity : entities)
    {
        auto& remote = m_world.get<RemoteComponent>(entity);
        auto& pending = m_world.get<WaitingFor3D>(entity);
        const auto& spawn = pending.SpawnRequest;
        if (spawn.IsPlayer)
        {
            if (spawn.FormId || spawn.IsPlayerSummon || remote.Id != spawn.ServerId || remote.OwnershipEpoch != spawn.OwnershipEpoch ||
                !m_world.all_of<RemoteAvatar, PlayerComponent>(entity) || m_world.all_of<LocalComponent>(entity) ||
                m_world.get<PlayerComponent>(entity).Id != spawn.PlayerId)
                continue;

            auto& avatar = m_world.get<RemoteAvatar>(entity);
            auto& arrival = avatar.Arrival;
            const auto* space = player->GetWorldSpace();
            const auto cell = player->parentCell->formID;
            const uint32_t world = space ? space->formID : 0;
            const bool inGrid = space && InPlayerGrid(avatar.Position);
            const auto stamp = Gardner::g_boundary.Capture();
            const bool nearby = arrival.Nearby(now, stamp, cell, world, inGrid);
            if (arrival.ReportAt && now >= arrival.ReportAt)
            {
                spdlog::info("Player arrival review {:X} sample {} sameWorld {} nearby {} created {} attempts {}", remote.Id,
                             !!arrival.Tick, arrival.Space == world, nearby, !!remote.CachedRefId, arrival.Attempts);
                arrival.ReportAt = 0;
            }

            if (!remote.CachedRefId)
            {
                if (m_world.all_of<NetworkReplica>(entity) || !arrival.CanCreate(now, nearby))
                    continue;
                m_world.get<InterpolationComponent>(entity).Position = avatar.Position;
                if (auto* actor = CreateCharacterForEntity(entity))
                {
                    remote.CachedRefId = actor->formID;
                    spdlog::info("Placed player arrival {:X} form {:X} at live cell {:X} world {:X}", remote.Id,
                                 remote.CachedRefId, arrival.Cell, arrival.Space);
                    arrival.ReportAt = now + 3000;
                }
                continue;
            }

            // An own body without a model cannot follow this player through a door, and after the last
            // try it only blocks the friend. Retire it. The next live samples create a fresh one here.
            auto* body = Cast<Actor>(TESForm::GetById(remote.CachedRefId));
            if (nearby && arrival.CanReplace(now) && avatar.Matches(body) && !body->IsDisabled() && !body->IsStillLoading())
            {
                const bool stranded = space ? body->GetWorldSpace() != space : body->parentCell != player->parentCell;
                if ((stranded || (arrival.Spent() && !body->GetNiNode())) && DeleteReplica(entity, body))
                {
                    spdlog::info("Retired unfinished player arrival {:X} form {:X} stranded {}", remote.Id, remote.CachedRefId, stranded);
                    avatar.Pin.Release();
                    avatar.Handle = 0;
                    remote.CachedRefId = 0;
                    arrival.Attempts = 0;
                    continue;
                }
            }

            if (!m_world.all_of<NetworkReplica>(entity) || m_world.get<NetworkReplica>(entity).RefId != remote.CachedRefId ||
                !arrival.Ready(now, stamp, cell, world, inGrid))
                continue;
            auto* actor = Cast<Actor>(TESForm::GetById(remote.CachedRefId));
            if (!avatar.Matches(actor))
            {
                // Never delete a replacement object or clone a live original.
                Actor* original = avatar.Pin;
                auto* handleRef = avatar.Handle ? TESObjectREFR::GetByHandle(avatar.Handle) : nullptr;
                if ((original && !original->IsDeleted()) || (handleRef && handleRef != original) ||
                    !arrival.TryPlace(now, true))
                    continue;
                m_world.get<InterpolationComponent>(entity).Position = avatar.Position;
                if (auto* replacement = CreateCharacterForEntity(entity))
                {
                    remote.CachedRefId = replacement->formID;
                    spdlog::info("Recreated lost player arrival {:X} as {:X}", remote.Id, remote.CachedRefId);
                }
                continue;
            }
            if (actor->IsDisabled() || actor->IsStillLoading() || (actor->GetNiNode() && NearPlayer(actor, player)) ||
                !arrival.TryPlace(now, false))
                continue;
            spdlog::info("Retry player arrival {:X} form {:X} cell {:X} attempt {}", remote.Id, remote.CachedRefId,
                         arrival.Cell, arrival.Attempts);
            // A second immediate MoveTo on an uninitialized reference can
            // delete it. Use the normal remote movement and model paths.
            actor->ForcePosition(avatar.Position);
            if (arrival.Attempts == 2 && !actor->GetNiNode() && NearPlayer(actor, player))
                actor->QueueUpdate();
            continue;
        }
        // Nothing moves somebody without a body, so only the news from the owner tell where they are by now.
        auto& motion = m_world.get<InterpolationComponent>(entity);
        const bool bodiless = !remote.CachedRefId && !m_world.all_of<NetworkReplica>(entity);
        if (bodiless && !motion.TimePoints.empty())
            motion.Position = motion.TimePoints.back().Position;
        // From further away there are no news, not even of a death. The server announces them once more when this player comes back.
        // Their own one may be here by now as well.
        const uint32_t own = bodiless && spawn.StandsFor ? m_world.GetModSystem().GetGameId(spawn.StandsFor) : 0;
        if (const auto* pOwn = own ? Cast<Actor>(TESForm::GetById(own)) : nullptr;
            bodiless && (!AtPlayersPlace(m_world, spawn.WorldSpaceId, spawn.CellId) || (player->GetWorldSpace() && !InPlayerGrid(motion.Position, spawn.IsDragon)) ||
                         (WaitsInsteadOf(m_world, pending, own) && FindForm(m_world, own) && !(pOwn && pOwn->IsDead()))))
        {
            spdlog::info("Actor {:X} gets no body here, they are out of sight or this player's own one has come", remote.Id);
            m_world.destroy(entity);
            continue;
        }
        // In a room nobody announces them again, so whoever keeps losing the body gets some more tries over the next minute.
        const bool spent = pending.PlacementAttempts >= 3;
        if (pending.PlacementAttempts >= (bodiless && pending.BodyLost ? 15u : 3u) || remote.Id != spawn.ServerId || remote.OwnershipEpoch != spawn.OwnershipEpoch ||
            now < pending.PlacedAt || now - pending.PlacedAt < (spent ? 5000u : 1000u))
            continue;
        const auto& position = motion.Position;
        if (!AtPlayersPlace(m_world, spawn.WorldSpaceId, spawn.CellId) || (player->GetWorldSpace() && !InPlayerGrid(position)))
            continue;
        if (bodiless)
        {
            pending.PlacedAt = now;
            ++pending.PlacementAttempts;
            if (auto* pMade = CreateCharacterForEntity(entity))
            {
                remote.CachedRefId = pMade->formID;
                auto& replica = m_world.get<NetworkReplica>(entity);
                replica.MadeFrom = spawn.MadeFrom && !spawn.StandsFor ? m_world.GetModSystem().GetGameId(spawn.MadeFrom) : 0;
                replica.Returned = m_doubles.contains(remote.Id);
                spdlog::info("Actor {:X} has come near and gets the body {:X}, dead {}", remote.Id, pMade->formID, spawn.IsDead);
                if (spawn.DiedInSession && spawn.IsDead)
                    ReviewWildCatchup(m_world, entity, pMade, remote.Id, remote.OwnershipEpoch, spawn.LeveledNpcPickId, spawn.InventoryContent, false);
            }
            continue;
        }

        pending.PlacedAt = now;
        auto* actor = Cast<Actor>(TESForm::GetById(remote.CachedRefId));
        const auto* replica = m_world.try_get<NetworkReplica>(entity);
        if (!replica || replica->RefId != remote.CachedRefId)
            continue;
        if (!actor)
        {
            ++pending.PlacementAttempts;
            actor = CreateCharacterForEntity(entity);
            if (actor)
                remote.CachedRefId = actor->formID;
            continue;
        }
        if (!actor->IsTemporary() || actor->IsDeleted() || actor->IsDisabled() || actor->IsStillLoading() ||
            !actor->GetExtension()->IsRemote())
            continue;
        if (actor->GetNiNode() && actor->parentCell && actor->parentCell->IsAttached())
        {
            m_world.ctx().at<DiscoveryService>().WatchArrival(actor->formID, remote.Id, remote.OwnershipEpoch,
                                                              actor->parentCell->formID);
            continue;
        }
        ++pending.PlacementAttempts;
        actor->MoveTo(player->parentCell, position);
    }
}

void CharacterService::RunExperienceUpdates() noexcept
{
    static std::chrono::steady_clock::time_point lastSendTimePoint;
    constexpr auto cDelayBetweenSnapshots = 1000ms;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSendTimePoint < cDelayBetweenSnapshots)
        return;

    lastSendTimePoint = now;

    if (m_cachedExperience == 0.f)
        return;

    if (!World::Get().GetPartyService().IsInParty())
        return;

    SyncExperienceRequest message;
    message.Experience = m_cachedExperience;

    m_cachedExperience = 0.f;

    m_transport.Send(message);

    spdlog::debug("Sending over experience {}", message.Experience);
}

void CharacterService::ApplyCachedWeaponDraws(const UpdateEvent& acUpdateEvent) noexcept
{
    std::vector<uint32_t> toRemove{};

    for (auto& [cId, _] : m_weaponDrawUpdates)
    {
        auto& data = m_weaponDrawUpdates[cId];

        data.m_timer += acUpdateEvent.Delta;

        // Remote actors get 2 passes because Skyrim's weapon drawing is the most finnicky thing in existence.
        double maxTime = data.m_isFirstPass ? 0.5 : 2.0;
        if (data.m_timer <= maxTime)
            continue;

        Actor* pActor = Cast<Actor>(TESForm::GetById(cId));
        if (!pActor || !pActor->GetExtension()->NetworkMotion() || pActor->IsDeleted() ||
            pActor->IsDisabled() || pActor->IsDead() || pActor->actorState.IsBleedingOut())
        {
            toRemove.push_back(cId);
            continue;
        }

        // The forced draw helper toggles an already matching pose, interrupting idles.
        if (!pActor->IsStillLoading() && pActor->GetNiNode() && pActor->actorState.IsWeaponDrawn() != data.m_drawWeapon)
            pActor->SetWeaponDrawnEx(data.m_drawWeapon);

        if (!data.m_isFirstPass)
            toRemove.push_back(cId);

        data.m_isFirstPass = false;
    }

    for (uint32_t id : toRemove)
        m_weaponDrawUpdates.erase(id);
}
