#include <Services/CharacterService.h>
#include <Services/RideService.h>
#include <Gardner/Authority.h>
#include <Gardner/Motion.h>
#include <Gardner/Combat.h>
#include <Gardner/InventoryPolicy.h>
#include <Services/InventoryService.h>
#include <Services/ActorValueService.h>
#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <Events/CharacterSpawnedEvent.h>
#include <Events/CharacterExteriorCellChangeEvent.h>
#include <Events/CharacterInteriorCellChangeEvent.h>
#include <Events/PlayerEnterWorldEvent.h>
#include <Events/UpdateEvent.h>
#include <Events/CharacterRemoveEvent.h>
#include <Events/OwnershipTransferEvent.h>

#include <Game/OwnerView.h>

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
#include <Messages/NotifyDeathStateChange.h>
#include <Messages/RequestOwnershipTransfer.h>
#include <Messages/NotifyOwnershipTransfer.h>
#include <Messages/MountRequest.h>
#include <Messages/NotifyMount.h>
#include <Messages/RequestRespawn.h>
#include <Messages/NotifyRespawn.h>
#include <Messages/SyncExperienceRequest.h>
#include <Messages/NotifySyncExperience.h>
#include <Messages/DialogueRequest.h>
#include <Messages/NotifyDialogue.h>
#include <Messages/SubtitleRequest.h>
#include <Messages/NotifySubtitle.h>
#include <Messages/RequestNpcNeeds.h>
#include <Messages/RequestStandIn.h>
#include <Messages/NotifyNpcApart.h>

#include <Setting.h>
namespace
{
// A temporary form number only identifies an actor inside the originating
// game. This marker dies with the entity and never crosses the wire.
struct EncounterOrigin
{
    uint32_t Reference{};
    entt::entity Player{entt::null};
    String Name{}; // of the player, who has another character after every load
};

// What the game has rolled for somebody, or who they are if there was nothing to roll
GameId KindOf(const CharacterComponent& acActor) noexcept
{
    return acActor.LeveledNpcPickId ? acActor.LeveledNpcPickId.Id : acActor.BaseId.Id;
}

Console::Setting bEnableXpSync{"Gameplay:bEnableXpSync", "Syncs combat XP within the party", false};
}

CharacterService::CharacterService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
    , m_updateConnection(aDispatcher.sink<UpdateEvent>().connect<&CharacterService::OnUpdate>(this))
    , m_interiorCellChangeEventConnection(aDispatcher.sink<CharacterInteriorCellChangeEvent>().connect<&CharacterService::OnCharacterInteriorCellChange>(this))
    , m_exteriorCellChangeEventConnection(aDispatcher.sink<CharacterExteriorCellChangeEvent>().connect<&CharacterService::OnCharacterExteriorCellChange>(this))
    , m_characterAssignRequestConnection(aDispatcher.sink<PacketEvent<AssignCharacterRequest>>().connect<&CharacterService::OnAssignCharacterRequest>(this))
    , m_transferOwnershipConnection(aDispatcher.sink<PacketEvent<RequestOwnershipTransfer>>().connect<&CharacterService::OnOwnershipTransferRequest>(this))
    , m_ownershipTransferEventConnection(aDispatcher.sink<OwnershipTransferEvent>().connect<&CharacterService::OnOwnershipTransferEvent>(this))
    , m_removeCharacterConnection(aDispatcher.sink<CharacterRemoveEvent>().connect<&CharacterService::OnCharacterRemoveEvent>(this))
    , m_characterSpawnedConnection(aDispatcher.sink<CharacterSpawnedEvent>().connect<&CharacterService::OnCharacterSpawned>(this))
    , m_referenceMovementSnapshotConnection(aDispatcher.sink<PacketEvent<ClientReferencesMoveRequest>>().connect<&CharacterService::OnReferencesMoveRequest>(this))
    , m_actionEventsConnection(aDispatcher.sink<PacketEvent<RequestActionEvents>>().connect<&CharacterService::OnActionEventsRequest>(this))
    , m_factionsChangesConnection(aDispatcher.sink<PacketEvent<RequestFactionsChanges>>().connect<&CharacterService::OnFactionsChanges>(this))
    , m_mountConnection(aDispatcher.sink<PacketEvent<MountRequest>>().connect<&CharacterService::OnMountRequest>(this))
    , m_requestRespawnConnection(aDispatcher.sink<PacketEvent<RequestRespawn>>().connect<&CharacterService::OnRequestRespawn>(this))
    , m_syncExperienceConnection(aDispatcher.sink<PacketEvent<SyncExperienceRequest>>().connect<&CharacterService::OnSyncExperienceRequest>(this))
    , m_sceneConnection(aDispatcher.sink<PacketEvent<RequestSceneHandoff>>().connect<&CharacterService::OnSceneHandoff>(this))
    , m_dialogueConnection(aDispatcher.sink<PacketEvent<DialogueRequest>>().connect<&CharacterService::OnDialogueRequest>(this))
    , m_subtitleConnection(aDispatcher.sink<PacketEvent<SubtitleRequest>>().connect<&CharacterService::OnSubtitleRequest>(this))
    , m_needsConnection(aDispatcher.sink<PacketEvent<RequestNpcNeeds>>().connect<&CharacterService::OnNpcNeeds>(this))
    , m_standInConnection(aDispatcher.sink<PacketEvent<RequestStandIn>>().connect<&CharacterService::OnStandInRequest>(this))
{
}

void CharacterService::Serialize(World& aRegistry, entt::entity aEntity, CharacterSpawnRequest* apSpawnRequest) noexcept
{
    const auto& characterComponent = aRegistry.get<CharacterComponent>(aEntity);

    apSpawnRequest->ServerId = World::ToInteger(aEntity);
    apSpawnRequest->AppearanceBuffer = characterComponent.SaveBuffer;
    apSpawnRequest->ChangeFlags = characterComponent.ChangeFlags;
    apSpawnRequest->FaceTints = characterComponent.FaceTints;
    apSpawnRequest->FactionsContent = characterComponent.FactionsContent;
    apSpawnRequest->IsDead = characterComponent.IsDead();
    apSpawnRequest->DiedInSession = characterComponent.DiedInSession;
    apSpawnRequest->IsPlayer = characterComponent.IsPlayer();
    apSpawnRequest->IsWeaponDrawn = characterComponent.IsWeaponDrawn();
    // A raised body has a master as well. Without one it would still be an enemy to everybody in the other games.
    apSpawnRequest->IsPlayerSummon = characterComponent.IsThrall();
    apSpawnRequest->IsDragon = characterComponent.IsDragon();
    apSpawnRequest->PlayerId = characterComponent.PlayerId;

    const auto* pOwnerComponent = aRegistry.try_get<OwnerComponent>(aEntity);
    if (pOwnerComponent)
    {
        apSpawnRequest->OwnershipEpoch = pOwnerComponent->OwnershipEpoch;
        if (apSpawnRequest->IsPlayerSummon && pOwnerComponent->GetOwner())
            apSpawnRequest->PlayerId = pOwnerComponent->GetOwner()->GetId();
    }

    const auto* pFormIdComponent = aRegistry.try_get<FormIdComponent>(aEntity);
    if (pFormIdComponent)
    {
        apSpawnRequest->FormId = pFormIdComponent->Id;
    }

    const auto* pInventoryComponent = aRegistry.try_get<InventoryComponent>(aEntity);
    if (pInventoryComponent)
    {
        apSpawnRequest->InventoryContent = pInventoryComponent->Content;
    }

    const auto* pActorValuesComponent = aRegistry.try_get<ActorValuesComponent>(aEntity);
    if (pActorValuesComponent)
    {
        apSpawnRequest->InitialActorValues = pActorValuesComponent->CurrentActorValues;
    }

    if (characterComponent.BaseId)
    {
        apSpawnRequest->BaseId = characterComponent.BaseId.Id;
    }

    if (characterComponent.LeveledNpcPickId)
    {
        apSpawnRequest->LeveledNpcPickId = characterComponent.LeveledNpcPickId.Id;
    }
    // Only for somebody whom no other save has. See ShowStandIn for all others.
    if (!pFormIdComponent)
        apSpawnRequest->MadeFrom = characterComponent.MadeFrom;

    const auto* pMovementComponent = aRegistry.try_get<MovementComponent>(aEntity);
    if (pMovementComponent)
    {
        apSpawnRequest->Position = pMovementComponent->Position;
        apSpawnRequest->Rotation.x = pMovementComponent->Rotation.x;
        apSpawnRequest->Rotation.y = pMovementComponent->Rotation.z;
    }

    const auto* pCellIdComponent = aRegistry.try_get<CellIdComponent>(aEntity);
    if (pCellIdComponent)
    {
        apSpawnRequest->CellId = pCellIdComponent->Cell;
        apSpawnRequest->WorldSpaceId = pCellIdComponent->WorldSpaceId;
    }

    apSpawnRequest->RiderId = aRegistry.ctx().at<RideService>().RiderOf(apSpawnRequest->ServerId);

    auto& animationComponent = aRegistry.get<AnimationComponent>(aEntity);
    apSpawnRequest->ActionsToReplay = animationComponent.ActionsReplayCache.FormRefinedReplayChain(pMovementComponent && !characterComponent.IsDead() ? &pMovementComponent->Variables : nullptr);
}

void CharacterService::Announce(Player* apViewer, const entt::entity aEntity) const noexcept
{
    // A player who has just gone through a door still has the last pose from before it. Whoever comes in at that moment would see them
    // stand there for good, because everybody else has been told already that they left.
    if (const Player* pSelf = m_world.get<OwnerComponent>(aEntity).GetOwner(); pSelf && m_world.get<CharacterComponent>(aEntity).IsPlayer())
        if (const auto& place = pSelf->GetCellComponent(); place && !place.IsInRange(m_world.get<CellIdComponent>(aEntity), true))
            return;

    CharacterSpawnRequest arrival;
    Serialize(m_world, aEntity, &arrival);
    if (!m_world.Shares(apViewer, aEntity) && m_world.get<OwnerComponent>(aEntity).Along)
    {
        // The companion of a partner. The viewer has one of their own, and that one stays as it is.
        if (!Gardner::StaticItem(m_world.get<CharacterComponent>(aEntity).BaseId.Id))
            return;
        arrival.StandsFor = std::exchange(arrival.FormId, {});
        arrival.Beside = true;
    }
    // Somebody from another party rides this horse. The viewer sees one like it, and their own horse stays where it is.
    else if (!m_world.Shares(apViewer, aEntity))
    {
        arrival.FormId = {};
        arrival.StandIn = true;
        if (!arrival.BaseId)
            return;
    }
    apViewer->Send(arrival);
}

// A player's own one is somewhere else in their save, and it stays there. They see the partner's one, for example a companion
// or somebody from the partner's quest.
void CharacterService::OnStandInRequest(const PacketEvent<RequestStandIn>& acMessage) const noexcept
{
    Player* const pPlayer = acMessage.pPlayer;
    if (const auto& id = acMessage.Packet.FormId)
    {
        const auto named = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent, FormIdComponent>();
        const auto it = std::find_if(named.begin(), named.end(), [&](auto entity) { return named.get<FormIdComponent>(entity).Id == id && m_world.Shares(pPlayer, entity); });
        if (it != named.end())
            ShowStandIn(pPlayer, *it);
        return;
    }
    // Somebody from the road has no number that every save knows. They can be raised like everybody else.
    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent>();
    const auto it = view.find(static_cast<entt::entity>(acMessage.Packet.ServerId));
    if (it != view.end() && !view.get<CharacterComponent>(*it).IsPlayer())
        ShowStandIn(pPlayer, *it);
}

void CharacterService::ShowStandIn(Player* apViewer, const entt::entity aEntity) const noexcept
{
    auto& owner = m_world.get<OwnerComponent>(aEntity);
    const auto& actor = m_world.get<CharacterComponent>(aEntity);
    if (!m_world.Shares(apViewer, aEntity) || actor.IsDead() || !Gardner::StaticItem(actor.BaseId.Id) ||
        !apViewer->GetCellComponent().IsInRange(m_world.get<CellIdComponent>(aEntity), actor.IsDragon()))
        return;
    if (owner.GetOwner() == apViewer)
    {
        // The server gave them this very NPC while they asked. They will give it back, and then they still want to see it.
        owner.AskedToSee = apViewer->GetId();
        return;
    }

    // Somebody from the road stands for nobody in the viewer's save, unless a spell has raised them beside a body. The viewer can talk
    // to them and go on with them.
    if (!owner.ShowsStandIn(apViewer->GetId()) && (m_world.all_of<FormIdComponent>(aEntity) || actor.IsThrall()))
        owner.StandIns.push_back(apViewer->GetId());
    owner.SetNeed(apViewer->GetId(), Gardner::Need::None);
    CharacterSpawnRequest arrival;
    Serialize(m_world, aEntity, &arrival);
    arrival.StandsFor = std::exchange(arrival.FormId, {});
    arrival.MadeFrom = actor.MadeFrom;
    apViewer->Send(arrival);
}

void CharacterService::ChangeRealm(Player* apPlayer, const Gardner::Realm aFrom, const Gardner::Realm aTo) const noexcept
{
    const auto known = m_world.view<RealmComponent, OwnerComponent, CharacterComponent, CellIdComponent>();
    const Vector<entt::entity> actors(known.begin(), known.end());
    const auto release = [&](Player* apViewer, const entt::entity aEntity, const bool aOwnWorld)
    {
        LoseThrall(apViewer, aEntity);
        NotifyRemoveCharacter departure;
        departure.ServerId = World::ToInteger(aEntity);
        // The viewer has this NPC in their own save as well. Their game takes it back and asks for it again.
        departure.Retired = aOwnWorld;
        apViewer->Send(departure);
    };
    const auto inSight = [&](const Player* apViewer, const entt::entity aEntity)
    {
        return m_world.get<CellIdComponent>(aEntity).IsInRange(apViewer->GetCellComponent(), m_world.get<CharacterComponent>(aEntity).IsDragon());
    };
    const auto met = [&](const entt::entity aEntity)
    {
        const auto* pForm = m_world.try_get<FormIdComponent>(aEntity);
        return pForm && std::any_of(actors.begin(), actors.end(), [&](const entt::entity aOther)
        {
            const auto* pOther = m_world.valid(aOther) ? m_world.try_get<FormIdComponent>(aOther) : nullptr;
            return pOther && pOther->Id == pForm->Id && m_world.get<RealmComponent>(aOther).Home == aTo;
        });
    };

    // Partners see each other's companions, even if both have the same one. That ends here, and it begins anew in the other world.
    const auto companions = [&](const auto& acTell)
    {
        for (const auto entity : actors)
        {
            if (!m_world.valid(entity) || !m_world.get<OwnerComponent>(entity).Along)
                continue;
            const Player* const pOwner = m_world.get<OwnerComponent>(entity).GetOwner();
            for (Player* pOther : m_world.GetPlayerManager())
                if (pOther != pOwner && (pOther == apPlayer || pOwner == apPlayer) && !m_world.Shares(pOther, entity))
                    acTell(pOther, entity);
        }
    };
    companions([&](Player* apViewer, const entt::entity aEntity)
    {
        if (m_world.all_of<OwnOneComponent>(aEntity))
            release(apViewer, aEntity, false);
    });

    for (const auto entity : actors)
    {
        // Handing over one NPC can end another, for example a summon.
        if (!m_world.valid(entity) || m_world.get<RealmComponent>(entity).Home != aFrom)
            continue;
        auto& owner = m_world.get<OwnerComponent>(entity);
        if (owner.GetOwner() != apPlayer)
        {
            // Whoever comes back may not need them any more, and has no copy of them at first.
            owner.SetNeed(apPlayer->GetId(), Gardner::Need::None);
            release(apPlayer, entity, true);
            continue;
        }
        // An enemy whom they killed on their own stays dead in the party, unless somebody there has met that enemy alive.
        const auto& actor = m_world.get<CharacterComponent>(entity);
        const bool fallen = aFrom == Gardner::Realm::OfPlayer(apPlayer->GetId()) && actor.IsDead() && actor.DiedInSession && actor.OrdinaryEncounter &&
                            !Gardner::GuardMember(actor.FactionsContent) && !met(entity);
        // While this player was away, a partner's game has gone on with somebody whom only their save has made. Their game hears that
        // this one is gone, asks again and gets the one of the party, see GiveBack. So nobody is there twice.
        if (const auto* pOrigin = m_world.try_get<EncounterOrigin>(entity); pOrigin && std::any_of(actors.begin(), actors.end(), [&](const entt::entity aOther)
        {
            const auto* pOther = aOther != entity && m_world.valid(aOther) ? m_world.try_get<EncounterOrigin>(aOther) : nullptr;
            if (!pOther || pOther->Reference != pOrigin->Reference || pOther->Name != pOrigin->Name || m_world.get<RealmComponent>(aOther).Home != aTo)
                return false;
            const auto& other = m_world.get<CharacterComponent>(aOther);
            return other.BaseId.Id == actor.BaseId.Id && other.LeveledNpcPickId.Id == actor.LeveledNpcPickId.Id && other.IsDead() == actor.IsDead();
        }))
        {
            release(apPlayer, entity, true);
            m_world.GetDispatcher().trigger(CharacterRemoveEvent(World::ToInteger(entity)));
            continue;
        }
        // What only this player's game knows goes with them. So does the horse they sit on.
        if (!m_world.all_of<FormIdComponent>(entity) || fallen || m_world.ctx().at<RideService>().RiddenBy(World::ToInteger(entity), apPlayer->GetId()))
        {
            Vector<Player*> sharers;
            for (Player* pOther : m_world.GetPlayerManager())
                if (pOther != apPlayer && m_world.Shares(pOther, entity))
                    sharers.push_back(pOther);
            // The new world can have the same horse already. Each of the two riders keeps their own.
            const bool own = met(entity);
            m_world.get<RealmComponent>(entity).Home = own ? Gardner::Realm::OfPlayer(apPlayer->GetId()) : aTo;
            if (own)
                m_world.emplace_or_replace<OwnOneComponent>(entity);
            else
                m_world.remove<OwnOneComponent>(entity);
            const bool shown = m_world.get<RealmComponent>(entity).Shown;
            for (Player* pOther : m_world.GetPlayerManager())
            {
                const bool before = std::find(sharers.begin(), sharers.end(), pOther) != sharers.end(), after = m_world.Shares(pOther, entity);
                if (pOther == apPlayer || before == after)
                    continue;
                if (before || shown)
                    release(pOther, entity, before);
                if ((after || shown) && inSight(pOther, entity))
                    Announce(pOther, entity);
            }
            continue;
        }
        // Everybody has this one in their save. The old world keeps it if somebody there can carry on.
        release(apPlayer, entity, true);
        owner.SetNeed(apPlayer->GetId(), Gardner::Need::None);
        OnOwnershipTransferEvent(OwnershipTransferEvent(entity));
    }

    for (const auto entity : actors)
    {
        if (!m_world.valid(entity) || m_world.get<OwnerComponent>(entity).GetOwner() == apPlayer)
            continue;
        const auto [home, shown] = m_world.get<RealmComponent>(entity);
        // They ride a horse of their own, so they go on seeing the same one of the new world only under its rider.
        if (home == aTo && !m_world.Shares(apPlayer, entity))
            continue;
        if (home == aTo && shown)
            release(apPlayer, entity, false); // so far only a stand-in
        if ((home == aTo || (home == aFrom && shown)) && inSight(apPlayer, entity))
            Announce(apPlayer, entity);
    }
    companions([&](Player* apViewer, const entt::entity aEntity)
    {
        if (m_world.Sees(apViewer, aEntity) && inSight(apViewer, aEntity))
            Announce(apViewer, aEntity);
    });
}

void CharacterService::HideHorse(const entt::entity aHorse) const noexcept
{
    auto* pRealm = m_world.valid(aHorse) ? m_world.try_get<RealmComponent>(aHorse) : nullptr;
    if (!pRealm || !std::exchange(pRealm->Shown, false))
        return;
    NotifyRemoveCharacter departure;
    departure.ServerId = World::ToInteger(aHorse);
    for (Player* pPlayer : m_world.GetPlayerManager())
        if (!m_world.Shares(pPlayer, aHorse))
            pPlayer->Send(departure);
}

void CharacterService::OnUpdate(const UpdateEvent&) const noexcept
{
    ProcessFactionsChanges();
    RelieveSilentOwners();
    SettleAllNeeds();
}

void CharacterService::OnCharacterExteriorCellChange(const CharacterExteriorCellChangeEvent& acEvent) const noexcept
{
    CharacterSpawnRequest spawnMessage;
    Serialize(m_world, acEvent.Entity, &spawnMessage);

    NotifyRemoveCharacter removeMessage;
    removeMessage.ServerId = World::ToInteger(acEvent.Entity);

    for (auto pPlayer : m_world.GetPlayerManager())
    {
        if (acEvent.Owner == pPlayer)
            continue;

        if (pPlayer->GetCellComponent().WorldSpaceId != acEvent.WorldSpaceId || pPlayer->GetCellComponent().WorldSpaceId == acEvent.WorldSpaceId && !GridCellCoords::IsCellInGridCell(acEvent.CurrentCoords, pPlayer->GetCellComponent().CenterCoords, false))
        {
            pPlayer->Send(removeMessage);
        }
        else if (pPlayer->GetCellComponent().WorldSpaceId == acEvent.WorldSpaceId && GridCellCoords::IsCellInGridCell(acEvent.CurrentCoords, pPlayer->GetCellComponent().CenterCoords, false))
        {
            pPlayer->Send(spawnMessage);
        }
    }
}

void CharacterService::OnCharacterInteriorCellChange(const CharacterInteriorCellChangeEvent& acEvent) const noexcept
{
    CharacterSpawnRequest spawnMessage;
    Serialize(m_world, acEvent.Entity, &spawnMessage);

    NotifyRemoveCharacter removeMessage;
    removeMessage.ServerId = World::ToInteger(acEvent.Entity);

    for (auto pPlayer : m_world.GetPlayerManager())
    {
        if (acEvent.Owner == pPlayer)
            continue;

        if (acEvent.Owner->GetCellComponent().IsInRange(pPlayer->GetCellComponent(), false))
            pPlayer->Send(spawnMessage);
        else
            pPlayer->Send(removeMessage);
    }
}

void CharacterService::OnAssignCharacterRequest(const PacketEvent<AssignCharacterRequest>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;
    const auto& refId = message.ReferenceId;

    const auto isPlayer = (refId.ModId == 0 && refId.BaseId == 0x14);
    const auto isCustom = isPlayer || refId.ModId == std::numeric_limits<uint32_t>::max();

    // A repeated discovery on one connection must not create another player actor or replace
    // the character that owns a live objective attempt.
    if (isPlayer)
    {
        const auto existing = acMessage.pPlayer->GetCharacter();
        if (existing)
        {
            if (!m_world.valid(*existing) || !m_world.all_of<OwnerComponent, CharacterComponent>(*existing))
                return;
            const auto& player = m_world.get<CharacterComponent>(*existing);
            if (!player.IsPlayer() || static_cast<uint32_t>(player.PlayerId) != acMessage.pPlayer->GetId() ||
                m_world.get<OwnerComponent>(*existing).GetOwner() != acMessage.pPlayer)
                return;
            AssignCharacterResponse response{};
            response.Cookie = message.Cookie;
            response.Owner = true;
            PopulateAssignmentResponse(*existing, response);
            acMessage.pPlayer->Send(response);
            return;
        }
    }

    // Each game had its own one, for example in a scene, and this player's has just fallen. So has the party's: whoever still has them
    // alive finds out as soon as their own scene is over. The body asks again and again, but it is only one death.
    if (auto& falls = m_world.GetRealmService().Remember(acMessage.pPlayer->GetRealm()).Falls;
        !isCustom && message.Apart && message.CurrentActorData.IsDead && !message.IsMount && !message.IsPlayerSummon && falls.IsNews(refId, GameServer::Get()->GetTick(), acMessage.pPlayer->GetId()))
    {
        spdlog::info("Actor {:X}:{:X}, whom player {:X} had to themselves, has fallen", refId.ModId, refId.BaseId, acMessage.pPlayer->GetId());
        falls.Record(refId, acMessage.pPlayer->GetId(), GameServer::Get()->GetTick(), m_world.GetRealmService().MembersOf(acMessage.pPlayer->GetRealm()));
    }

    // Whose blow it was, if the party has just killed whom this player's quest wants dead
    const auto striker = !isCustom && !message.CurrentActorData.IsDead && !message.Returned && message.Outlasts == Gardner::Outlasts::FallsToo ?
        m_world.GetRealmService().Remember(acMessage.pPlayer->GetRealm()).Falls.Find(refId, GameServer::Get()->GetTick(), acMessage.pPlayer->GetUsername(), message.HeldFor) : std::nullopt;

    if (isCustom && !isPlayer && refId.BaseId && refId.BaseId <= 0x00FFFFFFu && message.CellId &&
        acMessage.pPlayer->GetCharacter() && !message.IsPlayerSummon && !message.IsMount && !message.IsDragon &&
        Gardner::StaticItem(message.FormId))
    {
        auto active = m_world.view<EncounterOrigin, OwnerComponent, CharacterComponent, CellIdComponent>();
        for (auto entity : active)
        {
            auto& source = active.get<EncounterOrigin>(entity);
            if (source.Reference != refId.BaseId)
                continue;
            // Whoever has loaded a save or lost the connection comes back as a new player.
            if (!m_world.valid(source.Player) && source.Name == acMessage.pPlayer->GetUsername() && m_world.Shares(acMessage.pPlayer, entity))
                source.Player = *acMessage.pPlayer->GetCharacter();
            if (source.Player != *acMessage.pPlayer->GetCharacter())
                continue;
            if (!active.get<OwnerComponent>(entity).IsCurrentOwner(acMessage.pPlayer, 1))
            {
                if (GiveBack(acMessage, entity))
                    return;
                continue;
            }
            const auto& actor = active.get<CharacterComponent>(entity);
            const auto& cell = active.get<CellIdComponent>(entity);
            if (actor.BaseId.Id != message.FormId || actor.LeveledNpcPickId.Id != message.LeveledNpcPickId ||
                cell.Cell != message.CellId || cell.WorldSpaceId != message.WorldSpaceId ||
                !acMessage.pPlayer->GetCellComponent().IsInRange(cell, false))
                continue;

            AssignCharacterResponse response{};
            response.Cookie = message.Cookie;
            response.Owner = true;
            PopulateAssignmentResponse(entity, response);
            acMessage.pPlayer->Send(response);
            spdlog::info("Reused active temporary encounter {:X} for same originating reference", World::ToInteger(entity));
            return;
        }
    }

    if (!isCustom)
    {
        // Look for the character
        auto view = m_world.view<FormIdComponent, ActorValuesComponent, CharacterComponent, MovementComponent, CellIdComponent, OwnerComponent, InventoryComponent>();

        const auto itor = std::find_if(
            std::begin(view), std::end(view),
            [&](auto entity)
            {
                const auto& formIdComponent = view.get<FormIdComponent>(entity);

                return formIdComponent.Id == refId && m_world.Shares(acMessage.pPlayer, entity);
            });

        if (itor != std::end(view))
        {
            spdlog::debug("FormId: {:x}:{:x} is already managed", refId.ModId, refId.BaseId);

            auto& ownerComponent = view.get<OwnerComponent>(*itor);
            auto& characterComponent = view.get<CharacterComponent>(*itor);
            std::erase(ownerComponent.StandIns, acMessage.pPlayer->GetId());
            if (ownerComponent.AskedToSee == acMessage.pPlayer->GetId())
                ownerComponent.AskedToSee = 0;
            ownerComponent.SetWithout(acMessage.pPlayer->GetId(), std::nullopt);
            // A player with a different history must never take a living actor from a corpse (or the reverse).
            const bool compatible = message.CurrentActorData.IsDead == characterComponent.IsDead();
            // This question has crossed a handover to the same player, for example because the partner has the map open. Their game
            // knew nobody by that number and has turned it down. Without waiting for that the next one goes on with it, or a body
            // would count as the living one's death. In the first turn there was no handover: whoever has brought them here asks once
            // more, and they have died since the first question. That news is on its way. If the party has killed them and this player's
            // game has them alive again, for example after a load, that death counts and nothing changes hands.
            if (ownerComponent.GetOwner() == acMessage.pPlayer && !compatible && ownerComponent.OwnershipEpoch != 1 &&
                !(characterComponent.IsDead() && characterComponent.DiedInSession))
            {
                const auto shared = *itor;
                const uint64_t now = GameServer::Get()->GetTick();
                spdlog::info("Player {:X} can't go on with actor {:X}:{:X}, dead in their save {}", acMessage.pPlayer->GetId(), refId.ModId, refId.BaseId, message.CurrentActorData.IsDead);
                if (!Gardner::RefusalCounts(ownerComponent.RefusedAt, now))
                    ownerComponent.InvalidOwners.clear();
                ownerComponent.InvalidOwners.push_back(acMessage.pPlayer->GetId());
                ownerComponent.RefusedAt = now;
                TransferToNextOwner(shared, OwnershipTransferReason::Relinquish);
                if (!m_world.valid(shared))
                {
                    CreateCharacter(acMessage);
                    return;
                }
            }
            const bool isOwner = ownerComponent.GetOwner() == acMessage.pPlayer;
            const auto need = compatible && !message.CurrentActorData.IsDead ? message.Need : Gardner::Need::None;
            const auto ownerNeed = OwnerNeed(*itor);
            // The owner's game stands still in the middle of a scene. Nobody can carry on with that one, see RelieveSilentOwners.
            const auto* pOwner = ownerComponent.GetOwner();
            const auto ownerErrand = OwnerErrand(*itor);
            const bool stuck = ownerErrand.Own && pOwner && pOwner->GetMotion().Silent(GameServer::Get()->GetTick());
            const auto outcome = isOwner ? Gardner::Outcome::Stay : Gardner::Settle(ownerNeed, stuck ? Gardner::Errand{} : ownerErrand, need, message.Errand);

            // A partner's game has this NPC somewhere else, for example on a quest or as a companion, or it needs them just
            // as much. Moving the one that stands here would tear it out of this player's save. It stays private for now.
            const auto& there = view.get<CellIdComponent>(*itor);
            CellIdComponent here{message.CellId, message.WorldSpaceId, GridCellCoords::CalculateGridCellCoords(message.Position)};
            here.House = acMessage.pPlayer->GetCellComponent().HouseIn(message.CellId);
            // A dungeon has only one of everybody, and animals roam.
            const bool within = here.IsInRange(there, characterComponent.IsDragon()) ||
                              acMessage.pPlayer->GetCellComponent().IsInRange(there, characterComponent.IsDragon()) ||
                              (characterComponent.OrdinaryEncounter && message.OrdinaryEncounter && (!message.WorldSpaceId || Gardner::WildEncounter(message.LeveledNpcPickId))) ||
                              !GameServer::Get()->SeparatesWorlds();
            const glm::vec3 between = view.get<MovementComponent>(*itor).Position - message.Position;
            // A raised body follows its own player, wherever they go. It is never the one from another save, alive or raised as well.
            const bool spell = compatible && !message.CurrentActorData.IsDead && (message.IsPlayerSummon || characterComponent.IsThrall());
            // This player's quest wants them dead as well, and a partner has seen to it. Theirs comes to lie where the body lies. If it
            // has been raised, or somebody who still needs the enemy has brought a living one, theirs falls where it stands.
            const bool falls = !isOwner && striker;
            if (falls && (!within || !characterComponent.IsDead()))
                return FallAsWell(acMessage, *striker);
            const char* pReason = !within ? "the shared one is somewhere else" :
                                  spell ? "one of them is under a spell" :
                                  outcome == Gardner::Outcome::Part ? "two games need them" :
                                  falls ? nullptr :
                                  // Two quests had one each, and this player's has just fallen. The partner's shows up once that quest is done with them.
                                  message.Apart && message.CurrentActorData.IsDead ? (ownerNeed == Gardner::Need::Story ? "a partner's quest goes on with them" : nullptr) :
                                  (message.Apart || (message.Settled && !isOwner && ownerNeed == Gardner::Need::Story && need == ownerNeed)) && !Gardner::MayMeet(ownerNeed, need, glm::dot(between, between)) ? "the two are not close enough" : nullptr;

            // The party has killed this enemy, and a partner has raised the body. For everybody who comes by here it still lies
            // where it fell, wherever the raised one is. A place that the game has filled again since then is another matter. If the
            // raised one has been through a door, only the memory of the party still knows about the kill.
            const auto killed = [&]
            {
                const auto realm = acMessage.pPlayer->GetRealm();
                return (characterComponent.Raised && characterComponent.OrdinaryEncounter && !characterComponent.RaisedOld) ||
                       m_world.GetRealmService().Remember(realm).Kills.Knows(refId, m_world.GetCalendarService().GetHoursPassed(realm));
            };
            if (!isOwner && characterComponent.IsThrall() && message.OrdinaryEncounter && !message.CurrentActorData.IsDead && !message.Returned &&
                GameServer::Get()->SeparatesWorlds() && killed())
            {
                spdlog::info("Actor {:X}:{:X} lies dead for player {:X}, a partner has raised the body", refId.ModId, refId.BaseId, acMessage.pPlayer->GetId());
                AssignCharacterResponse body{};
                body.Cookie = message.Cookie;
                PopulateAssignmentResponse(*itor, body);
                body.IsDead = body.DiedInSession = true;
                body.IsWeaponDrawn = false;
                body.AllActorValues.ActorValuesList[Gardner::kHealth] = 0.f;
                body.CurrentInventory = Gardner::WithheldInventory();
                body.ActionsToReplay = {};
                body.Position = message.Position;
                body.CellId = message.CellId;
                body.WorldSpaceId = message.WorldSpaceId;
                acMessage.pPlayer->Send(body);
                // Nothing that the raised one does concerns this body.
                NotifyRemoveCharacter departure;
                departure.ServerId = body.ServerId;
                acMessage.pPlayer->Send(departure);
                ownerComponent.SetWithout(acMessage.pPlayer->GetId(), GameServer::Get()->GetTick());
                return;
            }

            // Two players can have the same horse, and each of them rides their own. Without a number of its own nobody else would
            // see it under its rider. Only one that waits here for anybody is shared.
            if (!isOwner && message.IsMount && characterComponent.IsMount() && GameServer::Get()->SeparatesWorlds() &&
                (!compatible || (!characterComponent.IsDead() && (pReason || message.Ridden ||
                 m_world.ctx().at<RideService>().Ridden(World::ToInteger(*itor), acMessage.pPlayer->GetId())))))
            {
                const auto shared = *itor;
                spdlog::info("Player {:X} keeps a horse {:X}:{:X} of their own, the party has one as well", acMessage.pPlayer->GetId(), refId.ModId, refId.BaseId);
                ownerComponent.SetNeed(acMessage.pPlayer->GetId(), Gardner::Need::None);
                CreateCharacter(acMessage, true);
                if (m_world.Sees(acMessage.pPlayer, shared) && acMessage.pPlayer->GetCellComponent().IsInRange(m_world.get<CellIdComponent>(shared), false))
                    Announce(acMessage.pPlayer, shared);
                return;
            }

            // Both saves need the same person, for example because both players have hired them. Each player goes on with their own one.
            // With a number of its own the partner sees this one too, and this player sees the partner's.
            if (pReason && !isOwner && !spell && !message.IsMount && characterComponent.IsPerson() && GameServer::Get()->SeparatesWorlds() &&
                !(!within && outcome == Gardner::Outcome::Take) && Gardner::KeepsBoth(need, message.Along, ownerComponent.Along))
            {
                const auto shared = *itor;
                spdlog::info("Player {:X} keeps an actor {:X}:{:X} of their own beside the party's one, {}", acMessage.pPlayer->GetId(), refId.ModId, refId.BaseId, pReason);
                ownerComponent.SetNeed(acMessage.pPlayer->GetId(), Gardner::Need::None);
                CreateCharacter(acMessage, true);
                if (m_world.Sees(acMessage.pPlayer, shared) && acMessage.pPlayer->GetCellComponent().IsInRange(m_world.get<CellIdComponent>(shared), false))
                    Announce(acMessage.pPlayer, shared);
                return;
            }

            // Two games had their own one, and this player's has fallen first. The partner fights the shared one by now, whoever runs it, and
            // both quests want the same death. The body takes the place of the living one, and the partner's game asks at once what has
            // become of theirs. It alone decides whether they fall there as well.
            const auto hears = [&]
            {
                const auto& falls = m_world.GetRealmService().Remember(acMessage.pPlayer->GetRealm()).Falls;
                for (Player* pPartner : m_world.GetPlayerManager())
                    if (pPartner != acMessage.pPlayer && ownerComponent.NeedOf(pPartner->GetId()) == Gardner::Need::Fight && falls.Find(refId, GameServer::Get()->GetTick(), pPartner->GetUsername()))
                        return true;
                return false;
            };
            if (!pReason && !isOwner && message.Apart && message.CurrentActorData.IsDead && !characterComponent.IsDead() &&
                !characterComponent.IsThrall() && !message.IsMount && !message.IsPlayerSummon && ownerNeed <= Gardner::Need::Fight && hears())
            {
                spdlog::info("Actor {:X}:{:X} has fallen for player {:X}, those on the same quest hear of it", refId.ModId, refId.BaseId, acMessage.pPlayer->GetId());
                m_world.GetDispatcher().trigger(CharacterRemoveEvent(World::ToInteger(*itor)));
                CreateCharacter(acMessage);
                return;
            }

            // Somebody who lives in this player's save lies dead in a partner's. From now on everybody sees the living one. Whoever
            // has the body keeps it, and their game shows a double beside it. Nobody notes when a dragon has died, so it may be fresh.
            if (!isOwner && characterComponent.IsDead() && !message.CurrentActorData.IsDead && !message.IsMount && !message.IsPlayerSummon &&
                Gardner::Replaces(message.Outlasts, message.Outlasts == Gardner::Outlasts::FallsToo ? striker.has_value() :
                                                    characterComponent.DiedInSession || characterComponent.IsDragon()))
            {
                spdlog::info("Actor {:X}:{:X} lives in the save of player {:X}, the shared body makes way", refId.ModId, refId.BaseId, acMessage.pPlayer->GetId());
                m_world.GetDispatcher().trigger(CharacterRemoveEvent(World::ToInteger(*itor)));
                CreateCharacter(acMessage);
                return;
            }

            // A companion or somebody with a part in this player's quest is the one the others see. A game that doesn't need
            // them keeps its own one where it is.
            if (!within && !isOwner && outcome == Gardner::Outcome::Take && need >= Gardner::Need::Company)
            {
                spdlog::info("Actor {:X}:{:X} is with player {:X} now, the one elsewhere goes its own way", refId.ModId, refId.BaseId, acMessage.pPlayer->GetId());
                m_world.GetDispatcher().trigger(CharacterRemoveEvent(World::ToInteger(*itor)));
                CreateCharacter(acMessage);
                return;
            }
            if (pReason && !isOwner)
            {
                // Their game asks again every few seconds.
                if (ownerComponent.IsNews(acMessage.pPlayer->GetId(), pReason))
                    spdlog::info("Left actor {:X}:{:X} private for player {:X}, {}", refId.ModId, refId.BaseId, acMessage.pPlayer->GetId(), pReason);
                AssignCharacterResponse apart{};
                apart.Cookie = message.Cookie;
                apart.Position = glm::vec3(0.f);
                apart.Elsewhere = true;
                apart.ServerId = World::ToInteger(*itor);
                acMessage.pPlayer->Send(apart);
                ownerComponent.SetWithout(acMessage.pPlayer->GetId(), GameServer::Get()->GetTick());
                return;
            }

            ownerComponent.SetNeed(acMessage.pPlayer->GetId(), need, GameServer::Get()->GetTick(), false, message.Errand);
            // Their game only has the body and is about to ask for a double. It can't run the living one meanwhile.
            if (!isOwner && message.CurrentActorData.IsDead && !characterComponent.IsDead())
                ownerComponent.SetWithout(acMessage.pPlayer->GetId(), GameServer::Get()->GetTick());
            if (outcome == Gardner::Outcome::Take && need >= Gardner::Need::Company &&
                CanClaimOwnership(acMessage.pPlayer, *itor, ownerComponent.OwnershipEpoch, OwnershipTransferReason::Need))
            {
                // The one who stands here goes on as they are. This answer is the grant itself, the notice to everybody
                // follows with the same epoch.
                Adopt(*itor, message);
                AssignCharacterResponse grant{};
                grant.Cookie = message.Cookie;
                grant.Owner = true;
                PopulateAssignmentResponse(*itor, grant);
                grant.OwnershipEpoch = Gardner::NextEpoch(ownerComponent.OwnershipEpoch);
                acMessage.pPlayer->Send(grant);
                TransferOwnership(acMessage.pPlayer, *itor, OwnershipTransferReason::Need);
                SetAlong(*itor, message.Along);
                return;
            }
            if (compatible && !characterComponent.LeveledNpcPickId && message.LeveledNpcPickId != GameId{})
            {
                characterComponent.LeveledNpcPickId = FormIdComponent(message.LeveledNpcPickId);
                spdlog::debug(
                    "Stored previously unknown leveled NPC pick {:x}:{:x} for FormId {:x}:{:x}",
                    message.LeveledNpcPickId.ModId,
                    message.LeveledNpcPickId.BaseId,
                    refId.ModId,
                    refId.BaseId);
            }

            AssignCharacterResponse response{};
            response.Cookie = message.Cookie;
            response.Owner = isOwner;
            PopulateAssignmentResponse(*itor, response);
            if (compatible && characterComponent.IsDead() && message.CurrentActorData.IsDead)
                response.Taken = view.get<InventoryComponent>(*itor).Takes.Missed(message.CurrentActorData.InitialInventory, response.CurrentInventory,
                                                                                  acMessage.pPlayer->GetUsername());
            if (falls)
            {
                spdlog::info("Actor {:X}:{:X} falls for player {:X} as well, the party has killed them", refId.ModId, refId.BaseId, acMessage.pPlayer->GetId());
                response.DiedInSession = true;
                response.KillerPlayerId = *striker;
            }
            acMessage.pPlayer->Send(response);

            // The assignment response establishes a remote component before the grant arrives.
            if (outcome == Gardner::Outcome::Take)
                SettleNeeds(*itor);

            return;
        }
    }

    // This entity has no owner create it
    CreateCharacter(acMessage);
}

// The party has killed whom this player's quest wants dead, and the body is somewhere else or walks about under a spell. Theirs falls
// where it is and stays their own.
void CharacterService::FallAsWell(const PacketEvent<AssignCharacterRequest>& acMessage, const uint32_t aStriker) const noexcept
{
    const auto& message = acMessage.Packet;
    spdlog::info("Actor {:X}:{:X} falls for player {:X} where it is, the party has killed them", message.ReferenceId.ModId, message.ReferenceId.BaseId, acMessage.pPlayer->GetId());
    AssignCharacterResponse fallen{};
    fallen.Cookie = message.Cookie;
    fallen.Position = glm::vec3(0.f);
    fallen.Elsewhere = fallen.IsDead = fallen.DiedInSession = true;
    fallen.KillerPlayerId = aStriker;
    acMessage.pPlayer->Send(fallen);
}

void CharacterService::OnOwnershipTransferRequest(const PacketEvent<RequestOwnershipTransfer>& acMessage) const noexcept
{
    const auto& message = acMessage.Packet;

    const entt::entity cEntity = static_cast<entt::entity>(message.ServerId);
    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent, MovementComponent>();
    const auto it = view.find(cEntity);
    if (it == view.end())
    {
        spdlog::debug("Ignored ownership release from player {:X} for missing actor {:X}", acMessage.pPlayer->GetId(), message.ServerId);
        return;
    }

    auto& ownerComponent = view.get<OwnerComponent>(*it);
    if (ownerComponent.GetOwner() != acMessage.pPlayer || ownerComponent.OwnershipEpoch != message.OwnershipEpoch)
    {
        const uint32_t ownerId = ownerComponent.GetOwner() ? ownerComponent.GetOwner()->GetId() : 0;
        spdlog::debug(
            "Ignored ownership release from player {:X} for actor {:X}; current owner is {:X} and requested epoch {} does not match {}",
            acMessage.pPlayer->GetId(), message.ServerId, ownerId, message.OwnershipEpoch, ownerComponent.OwnershipEpoch);
        return;
    }

    if (message.Reason != OwnershipReleaseReason::Relinquish && message.Reason != OwnershipReleaseReason::DeclineGrant &&
        message.Reason != OwnershipReleaseReason::Concede && message.Reason != OwnershipReleaseReason::HasNone)
    {
        spdlog::warn("Ignored ownership release with invalid reason from player {:X} for actor {:X}", acMessage.pPlayer->GetId(), message.ServerId);
        return;
    }

    auto& characterComponent = view.get<CharacterComponent>(*it);
    if (characterComponent.IsPlayer())
        return;
    if (characterComponent.IsPlayerSummon())
    {
        spdlog::info("Removing summon {:X} after player {:X} relinquished ownership", message.ServerId, acMessage.pPlayer->GetId());
        m_world.GetDispatcher().trigger(CharacterRemoveEvent(message.ServerId));
        return;
    }

    if (message.Reason == OwnershipReleaseReason::Concede)
    {
        Concede(cEntity);
        return;
    }

    // The game that has made them no longer has them, for example because its player has left.
    if (ownerComponent.Maker == acMessage.pPlayer->GetId() && message.Reason != OwnershipReleaseReason::DeclineGrant)
        ownerComponent.Maker = 0;

    // A raised body follows its player, for example through a door. What stays behind is somebody who is dead.
    const bool lies = characterComponent.IsDead() && !characterComponent.Raised;
    if (characterComponent.Raised)
        LayToRest(cEntity);

    const bool isDragon = characterComponent.IsDragon();
    const auto before = view.get<CellIdComponent>(*it);
    // Any other body stays where it lies. The one who leaves only knows where the fall began.
    if (message.Reason == OwnershipReleaseReason::Relinquish && !lies && (message.WorldSpaceId || message.CellId))
    {
        auto& cellIdComponent = view.get<CellIdComponent>(*it);
        cellIdComponent.House = acMessage.pPlayer->GetCellComponent().HouseIn(message.CellId, before);
        cellIdComponent.WorldSpaceId = message.WorldSpaceId;
        cellIdComponent.Cell = message.CellId;
        cellIdComponent.CenterCoords = GridCellCoords::CalculateGridCellCoords(message.Position);

        auto& movementComponent = view.get<MovementComponent>(*it);
        movementComponent.Position = message.Position;
    }

    // A normal release starts a fresh search. A declined grant continues the current
    // search, retaining failed candidates so unloaded clients cannot bounce ownership.
    const uint64_t now = GameServer::Get()->GetTick();
    if (message.Reason == OwnershipReleaseReason::Relinquish || !Gardner::RefusalCounts(ownerComponent.RefusedAt, now))
        ownerComponent.InvalidOwners.clear();

    ownerComponent.InvalidOwners.push_back(acMessage.pPlayer->GetId());
    ownerComponent.RefusedAt = now;
    // Only somebody who has a place in every save is asked for. All others are sent again.
    if (message.Reason == OwnershipReleaseReason::HasNone && m_world.all_of<FormIdComponent>(cEntity))
        ownerComponent.SetWithout(acMessage.pPlayer->GetId(), now);
    if (message.Reason == OwnershipReleaseReason::Relinquish) // They have gone, so there is nothing to see any more.
        ownerComponent.AskedToSee = 0;

    TransferToNextOwner(cEntity, OwnershipTransferReason::Relinquish);

    // If somebody in another place goes on with the NPC, everybody who had them in sight here keeps their own one, right
    // where it stands. If nobody does, they have all been told already.
    if (!m_world.valid(cEntity))
        return;
    NotifyRemoveCharacter departure;
    departure.ServerId = message.ServerId;
    const auto& place = m_world.get<CellIdComponent>(cEntity);
    for (Player* pPlayer : m_world.GetPlayerManager())
        if (pPlayer != acMessage.pPlayer && m_world.Sees(pPlayer, cEntity) && !m_world.Owns(pPlayer, cEntity) &&
            before.IsInRange(pPlayer->GetCellComponent(), isDragon) && !place.IsInRange(pPlayer->GetCellComponent(), isDragon))
            pPlayer->Send(departure);
}

// The owner's save does not let this NPC die by another player's hand. In that player's game the same blow was deadly, so
// it dies there. Only the blow that emptied its health counts, whatever the owner says.
void CharacterService::Concede(const entt::entity aEntity) const noexcept
{
    const auto* pValues = m_world.try_get<ActorValuesComponent>(aEntity);
    if (!pValues)
        return;
    const auto& owner = m_world.get<OwnerComponent>(aEntity);
    const auto& actor = m_world.get<CharacterComponent>(aEntity);
    const auto blow = pValues->LastImpact;
    Player* const pAttacker = m_world.GetPlayerManager().GetById(blow.Player);
    if (actor.IsDead() || !pAttacker || pAttacker == owner.GetOwner() || blow.Epoch != owner.OwnershipEpoch || !pAttacker->GetCharacter() ||
        !m_world.Shares(pAttacker, aEntity) || !pAttacker->GetCellComponent().IsInRange(m_world.get<CellIdComponent>(aEntity), actor.IsDragon()))
        return;
    // The attacker's game has just given it back, for example because it was still loading. The two would go on like that for ever.
    if (Gardner::RefusalCounts(owner.RefusedAt, GameServer::Get()->GetTick()) &&
        std::find(owner.InvalidOwners.begin(), owner.InvalidOwners.end(), blow.Player) != owner.InvalidOwners.end())
        return;
    if (!TransferOwnership(pAttacker, aEntity, OwnershipTransferReason::Conceded))
        return;
    PassOn(aEntity, blow);
}

// A game that loses sight of a partner's raised body has the same one in its save. On its own it would get up and fight there.
void CharacterService::LoseThrall(Player* apViewer, const entt::entity aEntity) const noexcept
{
    const auto& owner = m_world.get<OwnerComponent>(aEntity);
    if (!m_world.get<CharacterComponent>(aEntity).IsThrall() || !m_world.all_of<FormIdComponent>(aEntity) || owner.GetOwner() == apViewer ||
        owner.ShowsStandIn(apViewer->GetId()))
        return;
    NotifyDeathStateChange notify;
    notify.Id = World::ToInteger(aEntity);
    notify.OwnershipEpoch = owner.OwnershipEpoch;
    notify.IsDead = true;
    apViewer->Send(notify);
}

// Somebody can come along on a journey while a partner's game runs them in the old place, for example an enemy whom the partner got behind
// the loading screen. No news of that one reaches the new place, so theirs would stand there like a statue and not even hear of a death.
// It goes on alone until the two can meet again. All others are out of sight, and this player's game takes no notice.
void CharacterService::LeaveBehind(Player* apPlayer, const CellIdComponent& acLeft) const noexcept
{
    if (!acLeft || acLeft.IsInRange(apPlayer->GetCellComponent(), false)) // only a step, no journey
        return;
    const auto view = m_world.view<FormIdComponent, CellIdComponent, CharacterComponent, OwnerComponent>();
    for (const auto entity : view)
        if (view.get<OwnerComponent>(entity).GetOwner() != apPlayer &&
            acLeft.IsInRange(view.get<CellIdComponent>(entity), view.get<CharacterComponent>(entity).IsDragon()))
            PartFrom(apPlayer, entity);
}

void CharacterService::PartFrom(Player* apPlayer, const entt::entity aEntity) const noexcept
{
    if (!GameServer::Get()->SeparatesWorlds() || !m_world.all_of<FormIdComponent>(aEntity) || !m_world.Shares(apPlayer, aEntity) ||
        apPlayer->GetCellComponent().IsInRange(m_world.get<CellIdComponent>(aEntity), m_world.get<CharacterComponent>(aEntity).IsDragon()))
        return;
    NotifyRemoveCharacter departure;
    departure.ServerId = World::ToInteger(aEntity);
    apPlayer->Send(departure);
}

// Whoever raised this body leaves, and their spell with them. The others get back what they had, somebody who is dead.
void CharacterService::HandOverBody(Player* apCaster, const entt::entity aBody) const noexcept
{
    const auto* pBody = m_world.try_get<CharacterComponent>(aBody);
    const auto* pCell = m_world.try_get<CellIdComponent>(aBody);
    // Whoever is up already stays with the one who has raised them.
    if (!pBody || !pCell || !pBody->IsDead() || pBody->IsPlayer() || !m_world.Shares(apCaster, aBody) ||
        !apCaster->GetCellComponent().IsInRange(*pCell, pBody->IsDragon()))
        return;
    TransferOwnership(apCaster, aBody, OwnershipTransferReason::Raise);
}

void CharacterService::LayToRest(const entt::entity aEntity) const noexcept
{
    auto& actor = m_world.get<CharacterComponent>(aEntity);
    actor.SetDead(true, m_world.get<OwnerComponent>(aEntity).OwnershipEpoch);
    actor.SetWeaponDrawn(false);
    actor.SetPlayerSummon(false);
    actor.Revived = actor.Raised = false;
    actor.DiedInSession = !actor.RaisedOld && !actor.IsDragon() && !actor.IsMount() && m_world.all_of<FormIdComponent>(aEntity);
    auto& owner = m_world.get<OwnerComponent>(aEntity);
    owner.TakenEpoch = 0;
    if (auto* pAnimation = m_world.try_get<AnimationComponent>(aEntity))
        pAnimation->ActionsReplayCache.Clear();
    if (auto* pValues = m_world.try_get<ActorValuesComponent>(aEntity))
    {
        pValues->PendingGuestHit = 0;
        pValues->LastImpact = {};
        pValues->CurrentActorValues.ActorValuesList[Gardner::kHealth] = 0.f;
    }

    NotifyDeathStateChange notify;
    notify.Id = World::ToInteger(aEntity);
    notify.OwnershipEpoch = owner.OwnershipEpoch;
    notify.IsDead = notify.Raised = true;
    if (!GameServer::Get()->SendToPlayersInRange(notify, aEntity, owner.GetOwner()))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void CharacterService::OnOwnershipTransferEvent(const OwnershipTransferEvent& acEvent) const noexcept
{
    if (const auto* pActor = m_world.try_get<CharacterComponent>(acEvent.Entity); pActor && pActor->Raised)
        LayToRest(acEvent.Entity);
    // A summon belongs to the caster for its whole lifetime, including on
    // an abrupt disconnect. It cannot become another player's follower.
    if (const auto* pActor = m_world.try_get<CharacterComponent>(acEvent.Entity); pActor && pActor->IsPlayerSummon())
    {
        m_world.GetDispatcher().trigger(CharacterRemoveEvent(World::ToInteger(acEvent.Entity)));
        return;
    }
    // A disconnect starts a fresh search; previously unavailable clients may be ready now.
    const auto view = m_world.view<OwnerComponent>();
    if (const auto it = view.find(acEvent.Entity); it != view.end())
        view.get<OwnerComponent>(*it).InvalidOwners.clear();

    TransferToNextOwner(acEvent.Entity, OwnershipTransferReason::OwnerUnavailable);
}

void CharacterService::OnCharacterRemoveEvent(const CharacterRemoveEvent& acEvent) const noexcept
{
    const auto view = m_world.view<OwnerComponent>();
    const auto it = view.find(static_cast<entt::entity>(acEvent.ServerId));
    if (it == view.end())
        return;

    if (m_world.all_of<FormIdComponent, CharacterComponent, CellIdComponent, InventoryComponent, RealmComponent>(*it))
    {
        const auto& actor = m_world.get<CharacterComponent>(*it);
        const auto home = m_world.get<RealmComponent>(*it).Home;
        if (actor.OrdinaryEncounter && actor.DiedInSession && actor.IsDead() && !Gardner::GuardMember(actor.FactionsContent))
            m_world.GetRealmService().Remember(home).Kills.Record(m_world.get<FormIdComponent>(*it).Id, KindOf(actor),
                m_world.get<InventoryComponent>(*it).Content, m_world.GetCalendarService().GetHoursPassed(home), m_world.get<InventoryComponent>(*it).Takes);
    }
    GameServer::Get()->GetWorld().GetScriptService().HandleCharacterDestoy(*it);

    NotifyRemoveCharacter response;
    response.ServerId = acEvent.ServerId;
    response.Retired = true;

    // Whoever saw a companion may be in another world than the owner by now.
    const bool along = view.get<OwnerComponent>(*it).Along;
    for (auto pPlayer : m_world.GetPlayerManager())
        if (along || m_world.Sees(pPlayer, *it))
            pPlayer->Send(response);

    Player* const pKeeper = m_world.all_of<OwnOneComponent, FormIdComponent>(*it) ? view.get<OwnerComponent>(*it).GetOwner() : nullptr;
    const auto reference = pKeeper ? m_world.get<FormIdComponent>(*it).Id : GameId{};
    m_world.destroy(*it);
    spdlog::debug("Character destroyed {:X}", acEvent.ServerId);
    if (pKeeper)
        MeetAgain(pKeeper, reference);
}

// Without a horse or a companion of their own a player shares the party's one with the same reference again. So far they saw the
// horse only under its rider and the companion as somebody else's.
void CharacterService::MeetAgain(Player* apPlayer, const GameId& acReference) const noexcept
{
    const auto view = m_world.view<FormIdComponent, RealmComponent, OwnerComponent, CharacterComponent, CellIdComponent>();
    for (const auto entity : view)
    {
        if (view.get<FormIdComponent>(entity).Id != acReference || !m_world.Shares(apPlayer, entity) || m_world.Owns(apPlayer, entity))
            continue;
        NotifyRemoveCharacter departure;
        departure.ServerId = World::ToInteger(entity);
        auto& owner = view.get<OwnerComponent>(entity);
        if (view.get<RealmComponent>(entity).Shown || owner.Along)
            apPlayer->Send(departure);
        // Their game has nobody to run as the party's one until it has asked for that one.
        if (!view.get<CharacterComponent>(entity).IsMount())
            owner.SetWithout(apPlayer->GetId(), GameServer::Get()->GetTick());
        if (view.get<CellIdComponent>(entity).IsInRange(apPlayer->GetCellComponent(), false))
            Announce(apPlayer, entity);
    }
}

// Somebody begins or ends to travel with their player. Meanwhile partners who have one of their own see them as well.
void CharacterService::SetAlong(const entt::entity aEntity, const bool aAlong) const noexcept
{
    auto& owner = m_world.get<OwnerComponent>(aEntity);
    const auto& actor = m_world.get<CharacterComponent>(aEntity);
    // A body stays where it fell, for everybody who saw it happen.
    if (actor.IsDead())
        return;
    if (!aAlong || !actor.IsPerson() || !m_world.all_of<FormIdComponent>(aEntity))
        return EndAlong(aEntity);
    if (std::exchange(owner.Along, true))
        return;
    const auto& cell = m_world.get<CellIdComponent>(aEntity);
    for (Player* pPlayer : m_world.GetPlayerManager())
        if (!m_world.Shares(pPlayer, aEntity) && m_world.Sees(pPlayer, aEntity) && cell.IsInRange(pPlayer->GetCellComponent(), false))
            Announce(pPlayer, aEntity);
}

void CharacterService::EndAlong(const entt::entity aEntity) const noexcept
{
    if (!std::exchange(m_world.get<OwnerComponent>(aEntity).Along, false))
        return;
    NotifyRemoveCharacter departure;
    departure.ServerId = World::ToInteger(aEntity);
    for (Player* pPlayer : m_world.GetPlayerManager())
        if (!m_world.Shares(pPlayer, aEntity))
            pPlayer->Send(departure);
}

void CharacterService::OnCharacterSpawned(const CharacterSpawnedEvent& acEvent) const noexcept
{
    const auto* pOwner = m_world.get<OwnerComponent>(acEvent.Entity).GetOwner();
    const auto& cell = m_world.get<CellIdComponent>(acEvent.Entity);
    const bool isDragon = m_world.get<CharacterComponent>(acEvent.Entity).IsDragon();
    for (Player* pPlayer : m_world.GetPlayerManager())
        if (pPlayer != pOwner && m_world.Sees(pPlayer, acEvent.Entity) && cell.IsInRange(pPlayer->GetCellComponent(), isDragon))
            Announce(pPlayer, acEvent.Entity);

    GameServer::Get()->GetWorld().GetScriptService().HandleCharacterSpawn(acEvent.Entity);
}

void CharacterService::OnReferencesMoveRequest(const PacketEvent<ClientReferencesMoveRequest>& acMessage) const noexcept
{
    OwnerView<MovementComponent, CellIdComponent, CharacterComponent> view(m_world, acMessage.GetSender());

    auto& message = acMessage.Packet;
    acMessage.pPlayer->SetHeardAt(GameServer::Get()->GetTick());

    // Relayed as soon as it arrives, with the owner's capture tick, so receivers can schedule it on the owner's timeline.
    // Snapshots can arrive out of order, receivers sort them out.
    Map<Player*, ServerReferencesMoveRequest> messages;

    for (auto& [id, movement] : message.Updates)
    {
        const auto entity = static_cast<entt::entity>(id);

        auto itor = view.find(entity);
        if (itor == std::end(view))
        {
            spdlog::debug("{:x} requested move of {:x} but does not exist", acMessage.pPlayer->GetConnectionId(), World::ToInteger(entity));
            continue;
        }

        auto& movementComponent = view.get<MovementComponent>(*itor);
        auto& cellIdComponent = view.get<CellIdComponent>(*itor);
        const auto& characterComponent = view.get<CharacterComponent>(*itor);

        auto& owner = m_world.get<OwnerComponent>(entity);
        if (!owner.IsCurrentOwner(acMessage.pPlayer, movement.OwnershipEpoch) || !movement.IsValid())
            continue;

        const uint64_t now = GameServer::Get()->GetTick();
        if (characterComponent.IsDead() && !characterComponent.IsPlayer())
            continue;
        const auto previous = cellIdComponent;
        const uint32_t house = acMessage.pPlayer->GetCellComponent().HouseIn(movement.CellId, cellIdComponent);
        const bool sameSpace = cellIdComponent.Cell == movement.CellId && cellIdComponent.WorldSpaceId == movement.WorldSpaceId && cellIdComponent.House == house;
        const uint64_t last = movementComponent.SampleEpoch == movement.OwnershipEpoch ? movementComponent.Tick : 0;
        const auto sample = Gardner::ClassifySample(now, message.Tick, last, sameSpace);
        if (sample == Gardner::Sample::Drop)
            continue;

        // Short, same-cell reordering still fills the interpolation window. Never roll back
        // the server's location for a late join or refresh eligibility using a stale sample.
        if (sample == Gardner::Sample::Current)
        {
            movementComponent.Tick = message.Tick;
            movementComponent.ReceivedAt = std::min(now, message.Tick);
            movementComponent.SampleEpoch = movement.OwnershipEpoch;
            movementComponent.Position = movement.Position;
            movementComponent.Rotation = glm::vec3(movement.Rotation.x, 0.f, movement.Rotation.y);
            movementComponent.Variables = movement.Variables;
            movementComponent.Direction = movement.Direction;
            acMessage.pPlayer->GetMotion().See(message.Tick, message.Paused, now);

            cellIdComponent.Cell = movement.CellId;
            cellIdComponent.House = house;
            cellIdComponent.WorldSpaceId = movement.WorldSpaceId;
            cellIdComponent.CenterCoords = GridCellCoords::CalculateGridCellCoords(movement.Position.x, movement.Position.y);
        }

        for (auto pPlayer : m_world.GetPlayerManager())
        {
            if (pPlayer == acMessage.pPlayer || !m_world.Sees(pPlayer, entity))
                continue;
            const auto& observer = pPlayer->GetCellComponent();
            const bool visible = observer.IsInRange(cellIdComponent, characterComponent.IsDragon());
            // Both reliable door changes can precede both movement samples.
            // In that order the door scan can see the old pose or miss the
            // other player entirely. Publish once as the actor comes in range,
            // only when the sender's reliable destination agrees.
            if (sample == Gardner::Sample::Current && characterComponent.IsPlayer() && visible &&
                !observer.IsInRange(previous, false) && acMessage.pPlayer->GetCharacter() == entity)
            {
                const auto& announced = acMessage.pPlayer->GetCellComponent();
                if ((movement.CellId || movement.WorldSpaceId) && announced.WorldSpaceId == movement.WorldSpaceId &&
                    announced.IsInRange(cellIdComponent, false))
                {
                    CharacterSpawnRequest arrival;
                    Serialize(m_world, entity, &arrival);
                    pPlayer->Send(arrival);
                }
            }
            // For a walking NPC the observer can remain still through the entire crossing.
            // A dragon is in sight from further away than the observer's game has land. It loses the body there, so it is announced
            // once more as soon as it comes back over land that has room for one.
            const bool lands = characterComponent.IsDragon() && observer.IsInRange(cellIdComponent, false) && !observer.IsInRange(previous, false);
            if (sample == Gardner::Sample::Current && !characterComponent.IsPlayer() &&
                (!sameSpace || (cellIdComponent.WorldSpaceId && previous.CenterCoords != cellIdComponent.CenterCoords)) &&
                (lands || visible != observer.IsInRange(previous, characterComponent.IsDragon())))
            {
                if (visible)
                    Announce(pPlayer, entity);
                else
                {
                    LoseThrall(pPlayer, entity);
                    NotifyRemoveCharacter departure;
                    departure.ServerId = id;
                    pPlayer->Send(departure);
                }
            }
            if (!visible)
                continue;

            auto& relay = messages[pPlayer];
            relay.Tick = message.Tick;
            relay.Updates[id] = movement;
        }
    }

    // Sent right away, Nagle would hold every relay back by up to 5 ms waiting for more to share the packet with
    for (auto& [pPlayer, relay] : messages)
        pPlayer->Send(relay, TiltedPhoques::kUnreliableNoNagle);
}

void CharacterService::OnActionEventsRequest(const PacketEvent<RequestActionEvents>& acMessage) const noexcept
{
    OwnerView<AnimationComponent> view(m_world, acMessage.GetSender());

    auto& message = acMessage.Packet;

    for (auto& [id, actions] : message.Actions)
    {
        const auto entity = static_cast<entt::entity>(id);

        auto itor = view.find(entity);
        if (itor == std::end(view))
        {
            spdlog::debug("{:x} requested actions of {:x} but does not exist", acMessage.pPlayer->GetConnectionId(), World::ToInteger(entity));
            continue;
        }

        const auto epoch = message.OwnershipEpochs.find(id);
        if (epoch == message.OwnershipEpochs.end() || !view.get<OwnerComponent>(*itor).IsCurrentOwner(acMessage.pPlayer, epoch->second))
            continue;
        if (const auto* pActor = m_world.try_get<CharacterComponent>(entity); pActor && pActor->IsDead() && !pActor->IsPlayer())
            continue;
        NotifyActionEvents notify;
        notify.OwnershipEpochs[id] = epoch->second;
        auto& acceptedActions = notify.Actions[id];

        for (auto& action : actions)
        {
            auto [canceled, reason] = GameServer::Get()->GetWorld().GetScriptService().HandleCharacterMove(entity);
            if (!canceled)
                acceptedActions.push_back(action);
        }

        view.get<AnimationComponent>(*itor).ActionsReplayCache.AppendAll(acceptedActions);

        if (!acceptedActions.empty())
            GameServer::Get()->SendToPlayersInRange(notify, entity, acMessage.pPlayer);
    }
}

void CharacterService::OnFactionsChanges(const PacketEvent<RequestFactionsChanges>& acMessage) const noexcept
{
    OwnerView<CharacterComponent> view(m_world, acMessage.GetSender());

    auto& message = acMessage.Packet;

    for (auto& [id, factions] : message.Changes)
    {
        auto it = view.find(static_cast<entt::entity>(id));

        const auto epoch = message.OwnershipEpochs.find(id);
        if (it == std::end(view) || epoch == message.OwnershipEpochs.end() ||
            !view.get<OwnerComponent>(*it).IsCurrentOwner(acMessage.pPlayer, epoch->second))
            continue;

        auto& characterComponent = view.get<CharacterComponent>(*it);
        // Every new owner tells theirs. Most saves agree.
        if (characterComponent.FactionsContent == factions)
            continue;
        characterComponent.FactionsContent = factions;
        characterComponent.SetDirtyFactions(true);
    }
}

void CharacterService::OnMountRequest(const PacketEvent<MountRequest>& acMessage) const noexcept
{
    const auto& message = acMessage.Packet;
    const entt::entity cRiderEntity = static_cast<entt::entity>(message.RiderId);
    const entt::entity cMountEntity = static_cast<entt::entity>(message.MountId);
    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent>();
    const auto riderIt = view.find(cRiderEntity);
    const auto mountIt = view.find(cMountEntity);

    if (riderIt == view.end() || mountIt == view.end() || cRiderEntity == cMountEntity)
    {
        spdlog::debug("Rejected mount request from player {:X} because rider {:X} or mount {:X} is invalid", acMessage.pPlayer->GetId(), message.RiderId, message.MountId);
        return;
    }

    if (!m_world.Shares(acMessage.pPlayer, *mountIt))
    {
        spdlog::info("Kept horse {:X} in its own world, player {:X} of another party tried to mount it", message.MountId, acMessage.pPlayer->GetId());
        return;
    }

    if (!view.get<CharacterComponent>(*mountIt).IsMount() || view.get<CharacterComponent>(*mountIt).IsDead() ||
        view.get<CharacterComponent>(*riderIt).IsDead())
    {
        spdlog::warn("Rejected mount request from player {:X} because actor {:X} is not a mount", acMessage.pPlayer->GetId(), message.MountId);
        return;
    }

    const auto& mountCell = view.get<CellIdComponent>(*mountIt);
    if (!acMessage.pPlayer->GetCellComponent().IsInRange(mountCell, view.get<CharacterComponent>(*mountIt).IsDragon()))
    {
        spdlog::debug("Rejected mount request from player {:X} because mount {:X} is out of range", acMessage.pPlayer->GetId(), message.MountId);
        // A horse comes along on a long way. If a partner's game took over the shared one meanwhile, this one would stand still under
        // its rider. It is theirs alone until the two can meet again. Nobody has told them who has had the shared one since they left.
        if (GameServer::Get()->SeparatesWorlds() && acMessage.pPlayer->GetCharacter() == cRiderEntity)
        {
            NotifyRemoveCharacter departure;
            departure.ServerId = message.MountId;
            acMessage.pPlayer->Send(departure);
        }
        return;
    }

    const auto& riderOwner = view.get<OwnerComponent>(*riderIt);
    const auto& mountOwner = view.get<OwnerComponent>(*mountIt);
    if (riderOwner.GetOwner() != acMessage.pPlayer || riderOwner.OwnershipEpoch != message.RiderOwnershipEpoch || mountOwner.OwnershipEpoch != message.MountOwnershipEpoch)
    {
        spdlog::debug(
            "Rejected stale mount request from player {:X} for rider {:X} at epoch {} and mount {:X} at epoch {}; current epochs are {} and {}",
            acMessage.pPlayer->GetId(), message.RiderId, message.RiderOwnershipEpoch, message.MountId, message.MountOwnershipEpoch,
            riderOwner.OwnershipEpoch, mountOwner.OwnershipEpoch);
        return;
    }

    // The first rider keeps the reins. Never take a horse from under a mounted player.
    if (m_world.ctx().at<RideService>().Ridden(message.MountId, acMessage.pPlayer->GetId()))
    {
        spdlog::info("Kept horse {:X} with its rider, player {:X} tried to mount it", message.MountId, acMessage.pPlayer->GetId());
        return;
    }

    NotifyMount notify;
    notify.RiderId = message.RiderId;
    notify.MountId = message.MountId;
    notify.RiderOwnershipEpoch = riderOwner.OwnershipEpoch;
    notify.MountOwnershipEpoch = mountOwner.OwnershipEpoch;
    // The engine asks in every frame until the rider is in the saddle. Not every game keeps that to itself, and each answer would
    // go to everybody around.
    if (m_world.ctx().at<RideService>().JustTold(notify))
        return;

    if (!TransferOwnership(acMessage.pPlayer, *mountIt, OwnershipTransferReason::Mount))
        return;

    if (acMessage.pPlayer->GetCharacter() == cRiderEntity)
    {
        StartRide(acMessage.pPlayer, *mountIt);
        return;
    }

    // Somebody else whom this player's game runs
    notify.MountOwnershipEpoch = mountOwner.OwnershipEpoch;
    m_world.ctx().at<RideService>().Mounted(acMessage.pPlayer, notify);

    if (!GameServer::Get()->SendToPlayersInRange(notify, cMountEntity, acMessage.GetSender()))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void CharacterService::StartRide(Player* apRider, const entt::entity aHorse) const noexcept
{
    NotifyMount notify;
    notify.RiderId = World::ToInteger(*apRider->GetCharacter());
    notify.MountId = World::ToInteger(aHorse);
    notify.RiderOwnershipEpoch = m_world.get<OwnerComponent>(*apRider->GetCharacter()).OwnershipEpoch;
    notify.MountOwnershipEpoch = m_world.get<OwnerComponent>(aHorse).OwnershipEpoch;
    m_world.ctx().at<RideService>().Mounted(apRider, notify);

    if (!std::exchange(m_world.get<RealmComponent>(aHorse).Shown, true))
    {
        const auto& cell = m_world.get<CellIdComponent>(aHorse);
        for (Player* pPlayer : m_world.GetPlayerManager())
            if (!m_world.Shares(pPlayer, aHorse) && cell.IsInRange(pPlayer->GetCellComponent(), false))
                Announce(pPlayer, aHorse);
    }

    if (!GameServer::Get()->SendToPlayersInRange(notify, aHorse, apRider))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void CharacterService::OnRequestRespawn(const PacketEvent<RequestRespawn>& acMessage) const noexcept
{
    auto view = m_world.view<OwnerComponent, CharacterComponent>();
    auto it = view.find(static_cast<entt::entity>(acMessage.Packet.ActorId));
    if (it == view.end())
    {
        spdlog::warn("No OwnerComponent found for actor id {:X}", acMessage.Packet.ActorId);
        return;
    }

    auto& ownerComponent = view.get<OwnerComponent>(*it);

    const auto* pCell = m_world.try_get<CellIdComponent>(*it);
    if (!view.get<CharacterComponent>(*it).IsPlayer() || !pCell || !acMessage.pPlayer->GetCharacter())
        return;
    if (ownerComponent.GetOwner() == acMessage.pPlayer)
    {
        if (*acMessage.pPlayer->GetCharacter() != *it)
            return;
        if (auto* pAnimation = m_world.try_get<AnimationComponent>(*it))
            pAnimation->ActionsReplayCache.Clear();

        if (!acMessage.Packet.AppearanceBuffer.empty())
        {
            auto& characterComponent = view.get<CharacterComponent>(*it);
            characterComponent.SaveBuffer = acMessage.Packet.AppearanceBuffer;
            characterComponent.ChangeFlags = acMessage.Packet.ChangeFlags;
        }

        NotifyRespawn notify;
        notify.ActorId = acMessage.Packet.ActorId;

        if (!GameServer::Get()->SendToPlayersInRange(notify, *it, acMessage.GetSender()))
            spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
    }
    else if (acMessage.Packet.AppearanceBuffer.empty())
    {
        // A request can arrive after the owner crossed a door and the
        // observer received removal, but before the next movement packet.
        // Neither the old pose nor the reliable destination alone suffices.
        // Both have to see this place. How far apart their loaded lands lie does not matter.
        const auto* pOwner = ownerComponent.GetOwner();
        if (!pOwner || pOwner->GetCharacter() != *it ||
            static_cast<uint32_t>(view.get<CharacterComponent>(*it).PlayerId) != pOwner->GetId())
            return;

        const auto& destination = pOwner->GetCellComponent();
        const auto& viewer = acMessage.pPlayer->GetCellComponent();
        if ((!pCell->Cell && !pCell->WorldSpaceId) || pCell->WorldSpaceId != destination.WorldSpaceId ||
            pCell->WorldSpaceId != viewer.WorldSpaceId || !destination.IsInRange(*pCell, false) || !pCell->IsInRange(viewer, false))
            return;

        CharacterSpawnRequest message;
        Serialize(m_world, *it, &message);

        acMessage.GetSender()->Send(message);
    }
}

void CharacterService::OnSyncExperienceRequest(const PacketEvent<SyncExperienceRequest>& acMessage) const noexcept
{
    if (!bEnableXpSync)
        return;

    NotifySyncExperience notify;
    notify.Experience = acMessage.Packet.Experience;

    const auto& partyComponent = acMessage.pPlayer->GetParty();
    GameServer::Get()->SendToParty(notify, partyComponent, acMessage.GetSender());
}

void CharacterService::FollowGuardStrike(Player* apAttacker, entt::entity aGuard, uint32_t aEpoch) const noexcept
{
    if (!apAttacker || !apAttacker->GetCharacter() || !apAttacker->GetParty().MembershipId ||
        !m_world.all_of<OwnerComponent, CharacterComponent, CellIdComponent, FormIdComponent, MovementComponent>(aGuard))
        return;
    const auto player = *apAttacker->GetCharacter();
    if (!m_world.valid(player) || !m_world.all_of<OwnerComponent, CharacterComponent, CellIdComponent, MovementComponent>(player) ||
        m_world.get<OwnerComponent>(player).GetOwner() != apAttacker)
        return;

    const auto& guard = m_world.get<CharacterComponent>(aGuard);
    const auto& avatar = m_world.get<CharacterComponent>(player);
    const auto& cell = m_world.get<CellIdComponent>(aGuard);
    const auto& here = m_world.get<CellIdComponent>(player);
    auto& binding = m_world.get<OwnerComponent>(aGuard);
    if (!aEpoch || binding.OwnershipEpoch != aEpoch || !avatar.IsPlayer() || avatar.IsDead() ||
        guard.IsPlayer() || guard.IsDead() || guard.IsDragon() || guard.IsPlayerSummon() || guard.IsMount() ||
        guard.IsWeaponDrawn() || !Gardner::GuardMember(guard.FactionsContent) ||
        !cell.Cell || !here.Cell || here.Cell != apAttacker->GetCellComponent().Cell ||
        here.WorldSpaceId != apAttacker->GetCellComponent().WorldSpaceId || !here.IsInRange(cell, false))
        return;
    const auto now = GameServer::Get()->GetTick();
    const auto& npcMotion = m_world.get<MovementComponent>(aGuard);
    const auto& playerMotion = m_world.get<MovementComponent>(player);
    const auto diff = playerMotion.Position - npcMotion.Position;
    const auto squared = glm::dot(diff, diff);
    if (!Gardner::InTalkingRange(now, npcMotion.ReceivedAt, playerMotion.ReceivedAt, squared) || squared > 384.f * 384.f)
        return;

    if (binding.GetOwner() != apAttacker)
    {
        if (!CanClaimOwnership(apAttacker, aGuard, aEpoch, OwnershipTransferReason::GuardHit) ||
            !TransferOwnership(apAttacker, aGuard, OwnershipTransferReason::GuardHit))
            return;
        spdlog::info("Nearby guard {:X} now simulated by direct attacker at epoch {}", World::ToInteger(aGuard), binding.OwnershipEpoch);
    }
    binding.Guard = {apAttacker->GetParty().MembershipId, now};
}

bool CharacterService::InConversation(Player* apSpeaker, const entt::entity aEntity, uint32_t aEpoch) const noexcept
{
    const auto player = apSpeaker->GetCharacter();
    if (!player || !m_world.valid(*player) || !m_world.all_of<OwnerComponent, CharacterComponent, MovementComponent, CellIdComponent>(*player) ||
        !m_world.all_of<OwnerComponent, CharacterComponent, MovementComponent, CellIdComponent, FormIdComponent>(aEntity))
        return false;

    const auto& actor = m_world.get<CharacterComponent>(aEntity);
    const auto& avatar = m_world.get<CharacterComponent>(*player);
    auto& binding = m_world.get<OwnerComponent>(aEntity);
    const auto membership = apSpeaker->GetParty().MembershipId;
    if (!aEpoch || aEpoch != binding.OwnershipEpoch || !membership || !m_world.GetPartyService().GetPlayerParty(apSpeaker) ||
        !avatar.IsPlayer() || avatar.IsDead() || m_world.get<OwnerComponent>(*player).GetOwner() != apSpeaker ||
        actor.IsPlayer() || actor.IsDead() || actor.IsDragon() || actor.IsMount() || actor.IsPlayerSummon() ||
        actor.IsWeaponDrawn() || actor.LeveledNpcPickId)
        return false;

    const auto& cell = m_world.get<CellIdComponent>(aEntity);
    const auto& here = m_world.get<CellIdComponent>(*player);
    if (!here.Cell || !cell.Cell || here.Cell != apSpeaker->GetCellComponent().Cell ||
        here.WorldSpaceId != apSpeaker->GetCellComponent().WorldSpaceId || !here.IsInRange(cell, false))
        return false;
    const auto& actorMove = m_world.get<MovementComponent>(aEntity);
    const auto& playerMove = m_world.get<MovementComponent>(*player);
    const auto delta = actorMove.Position - playerMove.Position;
    const uint64_t now = GameServer::Get()->GetTick();
    return Gardner::InTalkingRange(now, actorMove.ReceivedAt, playerMove.ReceivedAt, glm::dot(delta, delta));
}

void CharacterService::OnSceneHandoff(const PacketEvent<RequestSceneHandoff>& acMessage) const noexcept
{
    const auto& request = acMessage.Packet;
    const auto& key = request.Key;
    const auto entity = static_cast<entt::entity>(key.Actor);
    if (!key.Sequence || !Gardner::StaticItem(key.Scene) || !m_world.valid(entity) ||
        !m_world.all_of<OwnerComponent, CharacterComponent, FormIdComponent>(entity))
        return;
    auto& binding = m_world.get<OwnerComponent>(entity);
    auto* const owner = binding.GetOwner();
    auto* const sender = acMessage.pPlayer;
    if (!owner || !key.Epoch || key.Epoch != binding.OwnershipEpoch)
        return;
    if (request.Intent == SceneIntent::Withdraw)
    {
        if (owner == sender && key == binding.OfferedScene)
            binding.SceneMembership = 0;
        return;
    }
    if (!InConversation(owner, entity, key.Epoch) || Gardner::GuardMember(m_world.get<CharacterComponent>(entity).FactionsContent))
        return;

    const auto now = GameServer::Get()->GetTick();
    const auto membership = owner->GetParty().MembershipId;
    if (request.Intent == SceneIntent::Offer && sender == owner && key.Sequence > binding.OfferedScene.Sequence)
    {
        // A menu is not an ownership release. A silent, absent or differently
        // phased guest must never retire the actor or change its control.
        binding.OfferedScene = key;
        binding.SceneMembership = membership;
        binding.OfferedAt = now;
        NotifySceneOffer notify{};
        notify.Key = key;
        for (auto* peer : m_world.GetPartyService().GetPlayerParty(owner)->Members)
        {
            if (peer && peer != owner && InConversation(peer, entity, key.Epoch))
                peer->Send(notify);
        }
        return;
    }
    if (request.Intent != SceneIntent::Accept || sender == owner || key != binding.OfferedScene ||
        binding.SceneMembership != membership || now < binding.OfferedAt || now - binding.OfferedAt > 3000)
        return;

    FollowConversation(sender, entity, key.Epoch, true);
}

void CharacterService::FollowConversation(Player* apSpeaker, const entt::entity aEntity, uint32_t aEpoch, bool aWhilePaused) const noexcept
{
    if (!InConversation(apSpeaker, aEntity, aEpoch))
        return;
    auto& binding = m_world.get<OwnerComponent>(aEntity);
    const auto membership = apSpeaker->GetParty().MembershipId;
    const auto now = GameServer::Get()->GetTick();

    // Let the participant run this actor's local package. No quest stage,
    // dialogue choice, inventory of a player or journal is sent to anyone.
    if (binding.GetOwner() != apSpeaker)
    {
        const auto reason = aWhilePaused ? OwnershipTransferReason::ScenePause : OwnershipTransferReason::Conversation;
        if (!CanClaimOwnership(apSpeaker, aEntity, aEpoch, reason) || !TransferOwnership(apSpeaker, aEntity, reason))
            return;
        spdlog::info("Dialogue handed actor {:X} to the nearby speaker at epoch {}", World::ToInteger(aEntity), binding.OwnershipEpoch);
    }
    binding.Conversation = {membership, now};
}

// Whose words of an NPC count for the others: those of the game that runs them, of whoever talks to them, and of every game
// that plays a scene with them. If two saves need the NPC and somebody talks to their own one, the epoch is zero.
bool CharacterService::SpeaksFor(const Player* apPlayer, const entt::entity aEntity, uint32_t aEpoch, bool aMenu, const GameId& acScene) const noexcept
{
    if (!m_world.valid(aEntity) || !m_world.all_of<CharacterComponent, CellIdComponent, OwnerComponent>(aEntity) || !apPlayer->GetCharacter() ||
        !apPlayer->GetCellComponent().IsInRange(m_world.get<CellIdComponent>(aEntity), false) || !m_world.Shares(apPlayer, aEntity) ||
        m_world.get<CharacterComponent>(aEntity).IsPlayer() || (aMenu && acScene))
        return false;
    // The words of somebody's second version come out of the party's one. They only fit there if their player stands beside that one.
    if (!aEpoch)
    {
        const auto* pThere = m_world.try_get<MovementComponent>(aEntity);
        const auto* pHere = m_world.try_get<MovementComponent>(*apPlayer->GetCharacter());
        if (!pThere || !pHere || glm::distance(pThere->Position, pHere->Position) > 768.f)
            return false;
    }
    return aMenu || acScene || m_world.get<OwnerComponent>(aEntity).IsCurrentOwner(apPlayer, aEpoch);
}

void CharacterService::OnDialogueRequest(const PacketEvent<DialogueRequest>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;

    const entt::entity cEntity = static_cast<entt::entity>(message.ServerId);
    if (message.SoundFilename.empty() || message.SoundFilename.size() > 1024 ||
        !SpeaksFor(acMessage.pPlayer, cEntity, message.OwnershipEpoch, message.MenuSpeaker, message.SceneId))
        return;
    if (!m_world.get<CharacterComponent>(cEntity).LastVoice.Accept(message.SceneId, message.ScenePhase, acMessage.pPlayer->GetId(), GameServer::Get()->GetTick(), message.OwnershipEpoch ? 15000 : 120000))
        return;
    if (message.MenuSpeaker)
        FollowConversation(acMessage.pPlayer, cEntity, message.OwnershipEpoch);

    NotifyDialogue notify{};
    notify.ServerId = message.ServerId;
    notify.MenuSpeaker = message.MenuSpeaker;
    notify.Apart = !message.OwnershipEpoch;
    notify.SoundFilename = message.SoundFilename;
    notify.SceneId = message.SceneId;
    notify.ScenePhase = message.ScenePhase;

    if (!GameServer::Get()->SendToPlayersInRange(notify, cEntity, acMessage.GetSender()))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void CharacterService::OnSubtitleRequest(const PacketEvent<SubtitleRequest>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;

    const entt::entity cEntity = static_cast<entt::entity>(message.ServerId);
    if (message.Text.empty() || message.Text.size() > 4096 ||
        !SpeaksFor(acMessage.pPlayer, cEntity, message.OwnershipEpoch, message.MenuSpeaker, message.SceneId))
        return;
    if (!m_world.get<CharacterComponent>(cEntity).LastSubtitle.Accept(message.SceneId, message.ScenePhase, acMessage.pPlayer->GetId(), GameServer::Get()->GetTick(), message.OwnershipEpoch ? 15000 : 120000))
        return;

    NotifySubtitle notify{};
    notify.ServerId = message.ServerId;
    notify.MenuSpeaker = message.MenuSpeaker;
    notify.Apart = !message.OwnershipEpoch;
    notify.Text = message.Text;
    notify.SceneId = message.SceneId;
    notify.ScenePhase = message.ScenePhase;

    if (!GameServer::Get()->SendToPlayersInRange(notify, cEntity, acMessage.GetSender()))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void CharacterService::CreateCharacter(const PacketEvent<AssignCharacterRequest>& acMessage, const bool aOwnOne) const noexcept
{
    auto& message = acMessage.Packet;

    const auto gameId = message.ReferenceId;
    const auto baseId = message.FormId;

    const auto cEntity = m_world.create();
    const auto isTemporary = gameId.ModId == std::numeric_limits<uint32_t>::max();
    const auto isPlayer = (gameId.ModId == 0 && gameId.BaseId == 0x14);
    const auto isCustom = isPlayer || isTemporary;

    // For player characters and temporary forms
    if (!isCustom)
    {
        m_world.emplace<FormIdComponent>(cEntity, gameId.BaseId, gameId.ModId);
    }
    else if (baseId != GameId{} && !isTemporary)
    {
        m_world.destroy(cEntity);
        spdlog::warn("Unexpected NpcId, player {:x} might be forging packets", acMessage.pPlayer->GetConnectionId());
        return;
    }

    auto* const pServer = GameServer::Get();

    auto& owner = m_world.emplace<OwnerComponent>(cEntity, acMessage.pPlayer);
    owner.SetNeed(acMessage.pPlayer->GetId(), message.CurrentActorData.IsDead ? Gardner::Need::None : message.Need, GameServer::Get()->GetTick(), false, message.Errand);
    owner.OldFight = message.OldFight;
    if (isTemporary)
        owner.Maker = acMessage.pPlayer->GetId();
    if (!isPlayer)
        m_world.emplace<RealmComponent>(cEntity, aOwnOne ? Gardner::Realm::OfPlayer(acMessage.pPlayer->GetId()) : acMessage.pPlayer->GetRealm());
    if (aOwnOne)
        m_world.emplace<OwnOneComponent>(cEntity);
    if (isTemporary && gameId.BaseId && gameId.BaseId <= 0x00FFFFFFu && message.CellId &&
        acMessage.pPlayer->GetCharacter() && !message.IsPlayerSummon && !message.IsMount && !message.IsDragon &&
        Gardner::StaticItem(baseId))
        m_world.emplace<EncounterOrigin>(cEntity, EncounterOrigin{gameId.BaseId, *acMessage.pPlayer->GetCharacter(), acMessage.pPlayer->GetUsername()});

    auto& cellIdComponent = m_world.emplace<CellIdComponent>(cEntity, message.CellId);
    cellIdComponent.House = acMessage.pPlayer->GetCellComponent().HouseIn(message.CellId);
    if (message.WorldSpaceId != GameId{})
    {
        cellIdComponent.WorldSpaceId = message.WorldSpaceId;
        cellIdComponent.CenterCoords = GridCellCoords::CalculateGridCellCoords(message.Position);
    }

    auto& characterComponent = m_world.emplace<CharacterComponent>(cEntity);
    characterComponent.ChangeFlags = message.ChangeFlags;
    characterComponent.SaveBuffer = std::move(message.AppearanceBuffer);
    characterComponent.BaseId = FormIdComponent(message.FormId);
    // Client-authoritative like BaseId; worst case a forged id changes which NPC identity renders.
    if (message.LeveledNpcPickId != GameId{})
        characterComponent.LeveledNpcPickId = FormIdComponent(message.LeveledNpcPickId);

    characterComponent.MadeFrom = message.MadeFrom;

    if (characterComponent.LeveledNpcPickId)
        spdlog::debug("Stored leveled NPC pick {:x}:{:x} for FormId {:x}:{:x}", message.LeveledNpcPickId.ModId, message.LeveledNpcPickId.BaseId, gameId.ModId, gameId.BaseId);
    characterComponent.FaceTints = message.FaceTints;
    characterComponent.FactionsContent = message.FactionsContent;
    characterComponent.SetDead(message.CurrentActorData.IsDead);
    characterComponent.SetPlayer(isPlayer);
    characterComponent.SetWeaponDrawn(!message.CurrentActorData.IsDead && message.CurrentActorData.IsWeaponDrawn);
    characterComponent.SetDragon(message.IsDragon);
    characterComponent.SetMount(message.IsMount);
    characterComponent.SetPlayerSummon(message.IsPlayerSummon && !isPlayer && acMessage.pPlayer->GetCharacter().has_value());

    auto& inventoryComponent = m_world.emplace<InventoryComponent>(cEntity);
    inventoryComponent.Content = isPlayer || InventoryService::ShareCommonLoot()
        ? Gardner::ForInventoryPeer(message.CurrentActorData.InitialInventory, isPlayer)
        : Gardner::WithheldInventory();

    auto& actorValuesComponent = m_world.emplace<ActorValuesComponent>(cEntity);
    actorValuesComponent.CurrentActorValues = message.CurrentActorData.InitialActorValues;

    characterComponent.OrdinaryEncounter = message.OrdinaryEncounter && !isCustom && message.CellId && message.Need < Gardner::Need::Company &&
        !message.IsMount && !message.IsDragon && !message.IsPlayerSummon && !Gardner::GuardMember(message.FactionsContent);
    if (!isCustom)
    {
        const auto realm = acMessage.pPlayer->GetRealm();
        auto& kills = m_world.GetRealmService().Remember(realm).Kills;
        if (message.Returned)
        {
            kills.Forget(gameId);
            m_world.GetRealmService().Remember(realm).Falls.Forget(gameId);
        }
        auto prior = kills.Take(gameId, KindOf(characterComponent), characterComponent.OrdinaryEncounter, m_world.GetCalendarService().GetHoursPassed(realm),
                                &inventoryComponent.Takes);
        if (prior)
        {
            characterComponent.SetDead(true);
            characterComponent.DiedInSession = true;
            characterComponent.SetWeaponDrawn(false);
            actorValuesComponent.CurrentActorValues.ActorValuesList[Gardner::kHealth] = 0.f;
            inventoryComponent.Content = InventoryService::ShareCommonLoot() ? std::move(*prior) : Gardner::WithheldInventory();
            spdlog::info("Restored current-session encounter {:X}:{:X} after cell retirement", gameId.ModId, gameId.BaseId);
        }
        m_world.get<OwnerComponent>(cEntity).Along = message.Along && !characterComponent.IsDead() && characterComponent.IsPerson();
    }

    spdlog::debug("FormId: {:x}:{:x} - NpcId: {:x}:{:x} assigned to {:x}", gameId.ModId, gameId.BaseId, baseId.ModId, baseId.BaseId, acMessage.pPlayer->GetConnectionId());

    auto& movementComponent = m_world.emplace<MovementComponent>(cEntity);
    movementComponent.Tick = pServer->GetTick();
    movementComponent.ReceivedAt = movementComponent.Tick;
    movementComponent.Position = message.Position;
    movementComponent.Rotation = {message.Rotation.x, 0.f, message.Rotation.y};

    movementComponent.Variables = message.LatestAction.Variables;
    auto& animation = m_world.emplace<AnimationComponent>(cEntity);
    if (!isPlayer && !characterComponent.IsDead() && !characterComponent.IsMount() && !characterComponent.IsDragon())
        animation.ActionsReplayCache.SeedStation(message.LatestAction);

    // If this is a player character store a ref and trigger an event
    if (isPlayer)
    {
        const auto pPlayer = acMessage.pPlayer;

        pPlayer->SetCharacter(cEntity);
        // Ignore legacy journal data, including during character reassignment.
        characterComponent.PlayerId = pPlayer->GetId();
        // Only a running world asks. If a loading screen comes before the first movement, nothing else tells that it stands still.
        pPlayer->GetMotion().See(0, false, pServer->GetTick());

        auto& dispatcher = m_world.GetDispatcher();
        dispatcher.trigger(PlayerEnterWorldEvent(pPlayer));
    }

    AssignCharacterResponse response{};
    response.Cookie = message.Cookie;
    response.Owner = true;
    PopulateAssignmentResponse(cEntity, response);
    // The body is remembered, and others may have searched it after this player had left.
    if (message.CurrentActorData.IsDead)
        response.Taken = m_world.get<InventoryComponent>(cEntity).Takes.Missed(message.CurrentActorData.InitialInventory, response.CurrentInventory, acMessage.pPlayer->GetUsername());
    // Everybody has left the body of a kill. Theirs falls as soon as it is an enemy, which may be at once. If whoever has struck the
    // blow finds them alive without a new connection, their own game has brought them back. After a load they count like everybody else.
    else if (const auto striker = isCustom || aOwnOne || message.Returned || characterComponent.IsDead() ? std::nullopt :
                                  m_world.GetRealmService().Remember(acMessage.pPlayer->GetRealm()).Falls.Find(gameId, pServer->GetTick(), acMessage.pPlayer->GetUsername(), message.HeldFor); striker && *striker != acMessage.pPlayer->GetId())
    {
        response.Fell = true;
        response.KillerPlayerId = *striker;
        m_world.get<OwnerComponent>(cEntity).Fell = {acMessage.pPlayer->GetId(), *striker, pServer->GetTick() + Gardner::kLateFall + 10000};
    }

    pServer->Send(acMessage.pPlayer->GetConnectionId(), response);

    auto& dispatcher = m_world.GetDispatcher();
    dispatcher.trigger(CharacterSpawnedEvent(cEntity));
}

// The save that needs this NPC counts for everybody. The first movement from there also says where they are.
void CharacterService::Adopt(const entt::entity aEntity, const AssignCharacterRequest& acMessage) const noexcept
{
    auto& actor = m_world.get<CharacterComponent>(aEntity);
    actor.FactionsContent = acMessage.FactionsContent;
    actor.SetDirtyFactions(true);
    actor.SetWeaponDrawn(acMessage.CurrentActorData.IsWeaponDrawn);
    m_world.get<OwnerComponent>(aEntity).OldFight = acMessage.OldFight;
    if (acMessage.LeveledNpcPickId)
        actor.LeveledNpcPickId = FormIdComponent(acMessage.LeveledNpcPickId);
    m_world.get<ActorValuesComponent>(aEntity).CurrentActorValues = acMessage.CurrentActorData.InitialActorValues;
    auto& things = m_world.get<InventoryComponent>(aEntity);
    things.Content = InventoryService::ShareCommonLoot()
        ? Gardner::ForInventoryPeer(acMessage.CurrentActorData.InitialInventory, false)
        : Gardner::WithheldInventory();
    things.Takes.Restart();
    auto& animation = m_world.get<AnimationComponent>(aEntity);
    animation = {};
    if (!actor.IsDragon())
        animation.ActionsReplayCache.SeedStation(acMessage.LatestAction);
}

void CharacterService::PopulateAssignmentResponse(const entt::entity aEntity, AssignCharacterResponse& aResponse) const noexcept
{
    aResponse.ServerId = World::ToInteger(aEntity);

    if (const auto* pOwnerComponent = m_world.try_get<OwnerComponent>(aEntity))
        aResponse.OwnershipEpoch = pOwnerComponent->OwnershipEpoch;
    aResponse.Beside = m_world.all_of<OwnOneComponent, CharacterComponent>(aEntity) && !m_world.get<CharacterComponent>(aEntity).IsMount();

    if (const auto* pActorValuesComponent = m_world.try_get<ActorValuesComponent>(aEntity))
        aResponse.AllActorValues = pActorValuesComponent->CurrentActorValues;

    if (const auto* pInventoryComponent = m_world.try_get<InventoryComponent>(aEntity))
        aResponse.CurrentInventory = pInventoryComponent->Content;

    if (const auto* pCharacterComponent = m_world.try_get<CharacterComponent>(aEntity))
    {
        aResponse.PlayerId = pCharacterComponent->PlayerId;
        aResponse.IsDead = pCharacterComponent->IsDead();
        aResponse.DiedInSession = pCharacterComponent->DiedInSession;
        aResponse.IsWeaponDrawn = pCharacterComponent->IsWeaponDrawn();
        aResponse.LeveledNpcPickId = pCharacterComponent->LeveledNpcPickId.Id;

        if (pCharacterComponent->LeveledNpcPickId)
        {
            spdlog::debug(
                "Including leveled NPC pick in assignment response for actor {:X}, pick: {:x}:{:x}, owner: {}, epoch: {}",
                aResponse.ServerId,
                aResponse.LeveledNpcPickId.ModId,
                aResponse.LeveledNpcPickId.BaseId,
                aResponse.Owner,
                aResponse.OwnershipEpoch);
        }
    }

    if (const auto* pMovementComponent = m_world.try_get<MovementComponent>(aEntity))
        aResponse.Position = pMovementComponent->Position;

    if (const auto* pCellIdComponent = m_world.try_get<CellIdComponent>(aEntity))
    {
        aResponse.CellId = pCellIdComponent->Cell;
        aResponse.WorldSpaceId = pCellIdComponent->WorldSpaceId;
    }

    if (auto* pAnimationComponent = m_world.try_get<AnimationComponent>(aEntity))
    {
        const auto* pMotion = m_world.try_get<MovementComponent>(aEntity);
        aResponse.ActionsToReplay = pAnimationComponent->ActionsReplayCache.FormRefinedReplayChain(pMotion && !aResponse.IsDead ? &pMotion->Variables : nullptr);
    }
}

const char* CharacterService::GetOwnershipTransferReasonName(const OwnershipTransferReason aReason) noexcept
{
    switch (aReason)
    {
    case OwnershipTransferReason::Attack:
        return "attack";
    case OwnershipTransferReason::GuardHit:
        return "nearby guard response";
    case OwnershipTransferReason::ScenePause:
        return "scene continued during a pause";
    case OwnershipTransferReason::Conversation:
        return "nearby conversation";
    case OwnershipTransferReason::Mount:
        return "mounting";
    case OwnershipTransferReason::Relinquish:
        return "owner relinquished control";
    case OwnershipTransferReason::OwnerUnavailable:
        return "owner became unavailable";
    case OwnershipTransferReason::Conceded:
        return "the NPC lives on in the owner's save";
    case OwnershipTransferReason::Need:
        return "need of a player's own save";
    case OwnershipTransferReason::Raise:
        return "a spell that raises it";
    }

    return "unknown reason";
}

bool CharacterService::CanClaimOwnership(Player* apPlayer, const entt::entity aEntity, const uint32_t aExpectedOwnershipEpoch, const OwnershipTransferReason aReason) const noexcept
{
    const uint32_t serverId = World::ToInteger(aEntity);
    const char* pReasonName = GetOwnershipTransferReasonName(aReason);
    // Whoever runs an enemy decides whether a player is fought or only shouted at. If the attacked one can't have it, the log says why.
    auto* const pAttacker = aReason == OwnershipTransferReason::Attack ? m_world.try_get<OwnerComponent>(aEntity) : nullptr;
    const bool tells = pAttacker && GameServer::Get()->GetTick() >= pAttacker->NextNote;
    const auto refuse = [&]
    {
        if (tells)
            pAttacker->NextNote = GameServer::Get()->GetTick() + 10000;
        return tells ? spdlog::level::info : spdlog::level::debug;
    };

    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent>();
    const auto it = view.find(aEntity);
    // Somebody whom only one save has made stays with it, unless a partner talks to them.
    if (it == view.end() || (aReason != OwnershipTransferReason::Need && !m_world.all_of<FormIdComponent>(aEntity)))
    {
        spdlog::log(refuse(), "Rejected {} from player {:X} because actor {:X} is unavailable or temporary", pReasonName, apPlayer->GetId(), serverId);
        return false;
    }

    const auto& ownerComponent = view.get<OwnerComponent>(*it);
    const auto& characterComponent = view.get<CharacterComponent>(*it);
    const auto& cellIdComponent = view.get<CellIdComponent>(*it);
    Player* const pCurrentOwner = ownerComponent.GetOwner();
    const uint32_t currentOwnerId = pCurrentOwner ? pCurrentOwner->GetId() : 0;

    const auto reject = [&](const char* apReason)
    {
        spdlog::log(
            refuse(), "Rejected {} from player {:X} for actor {:X}: {} (requested epoch {}, current owner {:X}, current epoch {})",
            pReasonName, apPlayer->GetId(), serverId, apReason, aExpectedOwnershipEpoch, currentOwnerId, ownerComponent.OwnershipEpoch);
        return false;
    };

    if (aExpectedOwnershipEpoch == 0 || ownerComponent.OwnershipEpoch != aExpectedOwnershipEpoch)
        return reject("the ownership epoch is stale");

    if (!pCurrentOwner || pCurrentOwner == apPlayer)
        return reject("the player already owns the actor");

    if (!characterComponent.IsDead())
    {
        const auto* pState = m_world.try_get<ActorValuesComponent>(aEntity);
        if (pState)
        {
            const auto& values = pState->CurrentActorValues.ActorValuesList;
            const auto hp = values.find(Gardner::kHealth);
            if (hp != values.end() && (!std::isfinite(hp->second) || hp->second <= 0.f))
                return reject("waiting for an owner death or recovery");
        }
    }
    // A raised enemy still counts as one for the saves of everybody else.
    if (characterComponent.IsMount() || characterComponent.IsPlayer() || characterComponent.IsPlayerSummon() || characterComponent.Raised)
        return reject("the actor cannot be claimed");

    if (!apPlayer->GetCellComponent().IsInRange(cellIdComponent, characterComponent.IsDragon()))
        return reject("the actor is out of range");

    if (!m_world.Shares(apPlayer, aEntity))
        return reject("the actor belongs to another world");

    auto& partyService = m_world.GetPartyService();
    if (!partyService.IsPlayerInParty(apPlayer))
        return reject("the player is not in a party");
    // A need has been weighed against the owner's before. All other reasons count for less than what the owner's save needs.
    if (aReason != OwnershipTransferReason::Need && aReason != OwnershipTransferReason::Attack)
    {
        if (ownerComponent.NeedOf(currentOwnerId) >= Gardner::Need::Company && aReason != OwnershipTransferReason::ScenePause)
            return reject("the owner's save needs this actor");
        if (aReason != OwnershipTransferReason::ScenePause && ownerComponent.Conversation.Active(pCurrentOwner->GetParty().MembershipId, GameServer::Get()->GetTick()))
            return reject("an active conversation is using this actor");
        if (ownerComponent.Guard.Active(pCurrentOwner->GetParty().MembershipId, GameServer::Get()->GetTick(), characterComponent.IsWeaponDrawn()))
            return reject("the guard is responding to a nearby strike");
    }
    PartyService::Party* const pParty = partyService.GetPlayerParty(apPlayer);
    if (!apPlayer->GetCharacter() || !pCurrentOwner->GetCharacter())
        return reject("a participant has no assigned player");
    if (!pParty || std::find(pParty->Members.begin(), pParty->Members.end(), pCurrentOwner) == pParty->Members.end())
        return reject("the current owner is not in the party");

    return true;
}

bool CharacterService::IsFighting(const entt::entity aEntity) const noexcept
{
    const auto* pActor = m_world.try_get<CharacterComponent>(aEntity);
    const auto* pValues = m_world.try_get<ActorValuesComponent>(aEntity);
    return pActor && Gardner::InFight(pActor->IsDead(), pActor->IsWeaponDrawn(), pValues ? pValues->StruckAt : 0, GameServer::Get()->GetTick());
}

// A fight stays with the client that simulates it for as long as that player is there and playing.
bool CharacterService::OwnerFighting(const entt::entity aEntity) const noexcept
{
    if (!m_world.all_of<OwnerComponent, CharacterComponent, CellIdComponent>(aEntity))
        return false;
    const auto* pOwner = m_world.get<OwnerComponent>(aEntity).GetOwner();
    const auto& actor = m_world.get<CharacterComponent>(aEntity);
    const auto* pValues = m_world.try_get<ActorValuesComponent>(aEntity);
    const uint64_t now = GameServer::Get()->GetTick();
    // Somebody whom only a partner strikes is in no fight of the owner. They have to answer that partner.
    // A guard waits for a silent owner, so its hunt counts all that time.
    return pOwner && Gardner::InFight(actor.IsDead(), actor.IsWeaponDrawn(), pValues ? pValues->StruckBy(pOwner->GetId()) : 0, now) &&
           (Gardner::GuardMember(actor.FactionsContent) || !pOwner->GetMotion().Silent(now)) &&
           pOwner->GetCellComponent().IsInRange(m_world.get<CellIdComponent>(aEntity), actor.IsDragon());
}

// Squared. A player whose place is unknown is far away.
float CharacterService::Distance(const Player* apPlayer, const entt::entity aEntity) const noexcept
{
    const auto character = apPlayer->GetCharacter();
    const auto* pHere = character && m_world.valid(*character) ? m_world.try_get<MovementComponent>(*character) : nullptr;
    const auto* pThere = m_world.try_get<MovementComponent>(aEntity);
    if (!pHere || !pThere)
        return std::numeric_limits<float>::max();
    const glm::vec3 apart = pHere->Position - pThere->Position;
    return glm::dot(apart, apart);
}

// What the owner's save needs of this NPC. The server sees some of it before the owner's game says so.
Gardner::Need CharacterService::OwnerNeed(const entt::entity aEntity) const noexcept
{
    const auto& owner = m_world.get<OwnerComponent>(aEntity);
    const auto* pOwner = owner.GetOwner();
    if (!pOwner)
        return Gardner::Need::None;
    if (const auto need = owner.NeedOf(pOwner->GetId()); need != Gardner::Need::None)
        return need;
    if (Gardner::Arresting(owner.GuardSheathedAt, GameServer::Get()->GetTick()))
        return Gardner::Need::Story;
    return OwnerFighting(aEntity) ? Gardner::Need::Fight : Gardner::Need::None;
}

// What the owner's quest wants of this NPC. An arrest is nobody else's.
Gardner::Errand CharacterService::OwnerErrand(const entt::entity aEntity) const noexcept
{
    const auto& owner = m_world.get<OwnerComponent>(aEntity);
    return owner.GetOwner() ? owner.ErrandOf(owner.GetOwner()->GetId()) : Gardner::Errand{};
}

// The player whom an NPC attacks. An attack on somebody who stays with that player's game anyway counts as well: a companion,
// a summoned creature, or somebody whom a quest needs.
Player* CharacterService::Attacked(const entt::entity aEntity) const noexcept
{
    const auto& owner = m_world.get<OwnerComponent>(aEntity);
    const auto victim = static_cast<entt::entity>(owner.Victim.value_or(0));
    if (!owner.Victim || m_world.get<CharacterComponent>(aEntity).IsDragon() || !m_world.valid(victim) || !m_world.all_of<OwnerComponent, CharacterComponent>(victim))
        return nullptr;
    const auto& target = m_world.get<CharacterComponent>(victim);
    const bool stays = target.IsPlayer() || target.IsPlayerSummon() || Gardner::PlayerFollower(target.FactionsContent) || OwnerNeed(victim) >= Gardner::Need::Company;
    return stays && !target.IsDead() ? m_world.get<OwnerComponent>(victim).GetOwner() : nullptr;
}

void CharacterService::OnNpcNeeds(const PacketEvent<RequestNpcNeeds>& acMessage) const noexcept
{
    Player* const pPlayer = acMessage.pPlayer;
    const auto& needs = acMessage.Packet.Needs;
    const auto& attacks = acMessage.Packet.Attacks;
    const uint64_t now = GameServer::Get()->GetTick();
    const auto view = m_world.view<OwnerComponent, CharacterComponent>();
    Vector<entt::entity> changed;
    for (const auto entity : view)
    {
        const auto it = needs.find(World::ToInteger(entity));
        auto& owner = view.get<OwnerComponent>(entity);
        // Whoever only sees a stand-in needs their own one, not this one.
        const bool counts = it != needs.end() && !view.get<CharacterComponent>(entity).IsPlayer() && m_world.Shares(pPlayer, entity) &&
                            !owner.ShowsStandIn(pPlayer->GetId());
        const auto need = counts ? it->second : Gardner::Need::None;
        const auto what = counts ? acMessage.Packet.Errands.find(World::ToInteger(entity)) : acMessage.Packet.Errands.end();
        const auto errand = what != acMessage.Packet.Errands.end() ? what->second : Gardner::Errand{};
        const auto attack = attacks.find(World::ToInteger(entity));
        const auto victim = owner.GetOwner() == pPlayer ? attack : attacks.end();
        const bool turned = victim != attacks.end() && owner.Victim != victim->second;
        if (owner.GetOwner() == pPlayer)
        {
            owner.Victim = victim != attacks.end() ? std::optional(victim->second) : std::nullopt;
            const auto facing = acMessage.Packet.Facing.find(World::ToInteger(entity));
            owner.Facing = facing != acMessage.Packet.Facing.end() ? facing->second : 0;
            owner.OldFight &= !owner.Victim;
            owner.JustDrew = false;
            // That a guard puts the weapon away for an arrest is only a guess. The game of whoever it came for knows better.
            if (need == Gardner::Need::None && now >= owner.GuardSheathedAt + 2000)
                owner.GuardSheathedAt = 0;
        }
        // Everybody else can only speak for themselves.
        const bool hunted = owner.GetOwner() != pPlayer && attack != attacks.end() && pPlayer->GetCharacter() &&
                            attack->second == World::ToInteger(*pPlayer->GetCharacter());
        if (it == needs.end() && owner.JustAsked(pPlayer->GetId(), now))
            continue;
        if (owner.GetOwner() == pPlayer)
            SetAlong(entity, acMessage.Packet.Along.contains(World::ToInteger(entity)));
        if (owner.NeedOf(pPlayer->GetId()) != need || (need == Gardner::Need::Story && owner.ErrandOf(pPlayer->GetId()) != errand) || turned)
            changed.push_back(entity);
        owner.SetNeed(pPlayer->GetId(), need, 0, hunted, errand);
    }
    for (const auto entity : changed)
        SettleNeeds(entity);
}

// Gives an NPC to the player whose save needs them. If the owner's save does so too, the other player goes on with their own.
void CharacterService::SettleNeeds(const entt::entity aEntity) const noexcept
{
    auto& owner = m_world.get<OwnerComponent>(aEntity);
    if (m_world.get<CharacterComponent>(aEntity).IsDead())
        owner.Needs.clear();
    auto needs = owner.Needs;
    const uint64_t now = GameServer::Get()->GetTick();
    std::stable_sort(needs.begin(), needs.end(), [](const auto& acLeft, const auto& acRight) { return acLeft.Kind > acRight.Kind; });
    for (const auto& [id, need, asked, hunted, since, errand, differed] : needs)
    {
        Player* const pPlayer = m_world.GetPlayerManager().GetById(id);
        if (!pPlayer)
        {
            owner.SetNeed(id, Gardner::Need::None);
            continue;
        }
        // In a loading screen or an open map the NPC would stand still for everybody. The need waits until then.
        if (pPlayer == owner.GetOwner() || pPlayer->GetMotion().Paused || pPlayer->GetMotion().Silent(now))
        {
            // Their quests catch up only after that.
            owner.DiffersSince(id, false, now);
            continue;
        }
        const auto ownerNeed = OwnerNeed(aEntity);
        // The owner is an enemy as well or owes a fine, but in that game nothing happens. Whoever has just got the NPC, for
        // whatever reason, has a moment to tell about a fight, or the others could take it from each other again and again.
        const bool idle = !owner.Victim && now >= owner.Since + 3000;
        const bool attacked = Attacked(aEntity) == pPlayer || (hunted && idle && Gardner::Fights(ownerNeed));
        // Whoever travels with a player comes along through a door, also when a partner's game took them over behind that door. No news
        // of the shared one reaches the new place, so theirs would only stand there. It goes on alone until the two can meet again.
        const bool dragon = m_world.get<CharacterComponent>(aEntity).IsDragon();
        const bool away = GameServer::Get()->SeparatesWorlds() && !pPlayer->GetCellComponent().IsInRange(m_world.get<CellIdComponent>(aEntity), dragon);
        const bool left = owner.AwayFrom(id, away, now) >= 2000;
        auto outcome = left ? Gardner::Outcome::Part : Gardner::Settle(ownerNeed, need, attacked);
        // Two quests on the same step share the person. If they go different ways from here, or the owner's game stands still and nobody
        // can carry on, it takes a moment until each has its own one.
        const auto ownerErrand = OwnerErrand(aEntity);
        const bool stalls = owner.GetOwner() && owner.GetOwner()->GetMotion().Silent(now);
        const uint64_t differs = owner.DiffersSince(id, stalls || !Gardner::CopyWillDo(ownerErrand, errand), now);
        if (!left && outcome == Gardner::Outcome::Part && Gardner::MayCatchUp(ownerErrand, errand, differs, now))
            outcome = Gardner::Outcome::Stay;
        const auto reason = attacked && Gardner::Fights(need) ? OwnershipTransferReason::Attack : OwnershipTransferReason::Need;
        const bool refused = Gardner::RefusalCounts(owner.RefusedAt, now) &&
                             std::find(owner.InvalidOwners.begin(), owner.InvalidOwners.end(), id) != owner.InvalidOwners.end();
        if (!left && (away || outcome == Gardner::Outcome::Stay || refused || !CanClaimOwnership(pPlayer, aEntity, owner.OwnershipEpoch, reason)))
            continue;
        if (outcome == Gardner::Outcome::Take)
        {
            TransferOwnership(pPlayer, aEntity, reason, false);
            return;
        }
        // The other game has no one of its own to go on with. Whoever wants to talk to them has to wait.
        if (!m_world.all_of<FormIdComponent>(aEntity))
            continue;
        spdlog::info("Player {:X} goes on with their own actor {:X}, player {:X} {}", id, World::ToInteger(aEntity), owner.GetOwner()->GetId(),
                     left ? "has the shared one somewhere else" : "needs the shared one as well");
        owner.SetNeed(id, Gardner::Need::None);
        NotifyNpcApart notify{};
        notify.ServerId = World::ToInteger(aEntity);
        pPlayer->Send(notify);
    }
}

// A player may have been out of range, or their game not ready, when the need came up.
void CharacterService::SettleAllNeeds() const noexcept
{
    const uint64_t now = GameServer::Get()->GetTick();
    if (now < m_nextSettling)
        return;
    m_nextSettling = now + 500;

    const auto view = m_world.view<OwnerComponent, CharacterComponent>();
    Vector<entt::entity> needed;
    for (const auto entity : view)
        if (!view.get<OwnerComponent>(entity).Needs.empty())
            needed.push_back(entity);
    for (const auto entity : needed)
        SettleNeeds(entity);
    SettleCompanions();
    ReturnLent();
}

// Two players have the same person, and each goes on with their own one. That is over when neither of the two travels with anybody any
// more, or when one save can leave theirs to the other. The game that has the second one then asks again and gets the party's.
void CharacterService::SettleCompanions() const noexcept
{
    const auto view = m_world.view<FormIdComponent, RealmComponent, OwnerComponent, CharacterComponent, CellIdComponent, MovementComponent>();
    Vector<uint32_t> over;
    for (const auto entity : m_world.view<OwnOneComponent>())
    {
        if (!view.contains(entity))
            continue;
        const auto& owner = view.get<OwnerComponent>(entity);
        const auto& actor = view.get<CharacterComponent>(entity);
        const Player* const pOwner = owner.GetOwner();
        if (actor.IsMount() || !pOwner || view.get<RealmComponent>(entity).Home == pOwner->GetRealm())
            continue;
        const auto other = std::find_if(view.begin(), view.end(), [&](const entt::entity aOther)
        {
            return view.get<FormIdComponent>(aOther).Id == view.get<FormIdComponent>(entity).Id && view.get<RealmComponent>(aOther).Home == pOwner->GetRealm();
        });
        const bool met = other != view.end(), otherAlong = met && view.get<OwnerComponent>(*other).Along;
        const auto need = actor.IsDead() ? Gardner::Need::None : OwnerNeed(entity);
        if (!Gardner::KeepsBoth(need, owner.Along, otherAlong))
        {
            // A body stays for as long as anybody could look at it. But without the partner's companion there is only one to see.
            if (!actor.IsDead() || (met && !otherAlong))
                over.push_back(World::ToInteger(entity));
            continue;
        }
        if (!met || view.get<CharacterComponent>(*other).IsDead() || Gardner::Settle(OwnerNeed(*other), need) != Gardner::Outcome::Take)
            continue;
        // The answer to the next question has to be the same, so they are a little closer than that asks for.
        const auto& there = view.get<CellIdComponent>(*other);
        const glm::vec3 between = view.get<MovementComponent>(*other).Position - view.get<MovementComponent>(entity).Position;
        const bool within = view.get<CellIdComponent>(entity).IsInRange(there, false) || pOwner->GetCellComponent().IsInRange(there, false);
        if (!within || Gardner::MayMeet(OwnerNeed(*other), need, 2.f * glm::dot(between, between)))
            over.push_back(World::ToInteger(entity));
    }
    for (const uint32_t id : over)
    {
        spdlog::info("Actor {:X} is no longer beside the party's one", id);
        m_world.GetDispatcher().trigger(CharacterRemoveEvent(id));
    }
}

// The player whose save has made somebody was away, and a partner's game went on with them. Now that player is back, and so is the
// one of their save. The two are the same person, so there is only one for everybody.
bool CharacterService::GiveBack(const PacketEvent<AssignCharacterRequest>& acMessage, const entt::entity aEntity) const noexcept
{
    const auto& message = acMessage.Packet;
    Player* const pMaker = acMessage.pPlayer;
    auto& owner = m_world.get<OwnerComponent>(aEntity);
    const auto& actor = m_world.get<CharacterComponent>(aEntity);
    if (actor.BaseId.Id != message.FormId || actor.LeveledNpcPickId.Id != message.LeveledNpcPickId || actor.IsThrall() ||
        actor.IsDead() != message.CurrentActorData.IsDead)
        return false;
    const bool own = owner.GetOwner() == pMaker;
    if (!own && !CanClaimOwnership(pMaker, aEntity, owner.OwnershipEpoch, OwnershipTransferReason::Need))
        return false;

    // On the way in, their game may have been shown the partner's one, and that one may already be the one it runs.
    NotifyRemoveCharacter copy;
    copy.ServerId = World::ToInteger(aEntity);
    copy.Retired = true;
    pMaker->Send(copy);

    spdlog::info("Actor {:X} goes on with player {:X}, whose save has made them", copy.ServerId, pMaker->GetId());
    owner.Maker = pMaker->GetId();
    std::erase(owner.StandIns, pMaker->GetId());
    // Others may have searched a body meanwhile. What is left of it is known here and not in the save.
    if (!actor.IsDead())
        Adopt(aEntity, message);
    AssignCharacterResponse response{};
    response.Cookie = message.Cookie;
    response.Owner = true;
    PopulateAssignmentResponse(aEntity, response);
    if (!own)
        response.OwnershipEpoch = Gardner::NextEpoch(owner.OwnershipEpoch);
    pMaker->Send(response);
    if (!own)
        TransferOwnership(pMaker, aEntity, OwnershipTransferReason::Need);
    // If the partner still talks to them, they don't even leave.
    SettleNeeds(aEntity);
    return true;
}

// After a talk somebody goes on in the save that has made them. Its quest waits for them.
void CharacterService::ReturnLent() const noexcept
{
    const uint64_t now = GameServer::Get()->GetTick();
    const auto view = m_world.view<OwnerComponent, CharacterComponent>();
    Vector<entt::entity> lent;
    for (const auto entity : view)
        if (const auto& owner = view.get<OwnerComponent>(entity); owner.Maker && owner.GetOwner() && owner.Maker != owner.GetOwner()->GetId())
            lent.push_back(entity);
    for (const auto entity : lent)
    {
        const auto& owner = m_world.get<OwnerComponent>(entity);
        Player* const pMaker = m_world.GetPlayerManager().GetById(owner.Maker);
        const bool refused = Gardner::RefusalCounts(owner.RefusedAt, now) &&
                             std::find(owner.InvalidOwners.begin(), owner.InvalidOwners.end(), owner.Maker) != owner.InvalidOwners.end();
        if (!pMaker || refused || OwnerNeed(entity) != Gardner::Need::None || !pMaker->GetMotion().Playing(now) ||
            !CanClaimOwnership(pMaker, entity, owner.OwnershipEpoch, OwnershipTransferReason::Need) ||
            !TransferOwnership(pMaker, entity, OwnershipTransferReason::Need, false))
            continue;
        spdlog::info("Actor {:X} goes back to player {:X} after a talk", World::ToInteger(entity), pMaker->GetId());
    }
}

// While its owner looks at the map, loads, hangs or crashes, an NPC stands still for everyone else, takes hits and cannot
// die. It carries on with the nearest party member who is still playing.
void CharacterService::RelieveSilentOwners() const noexcept
{
    const uint64_t now = GameServer::Get()->GetTick();
    if (now < m_nextRelief)
        return;
    m_nextRelief = now + 100;

    struct Grant
    {
        entt::entity Entity{};
        Player* pNext{};
        float Distance{};
        bool Hunted{};
    };
    Vector<Grant> grants;
    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent, FormIdComponent>();
    for (const auto entity : view)
    {
        const auto& owner = view.get<OwnerComponent>(entity);
        Player* const pOwner = owner.GetOwner();
        if (!pOwner || !pOwner->GetMotion().Silent(now))
            continue;
        // Followers, mounts, summons and raised bodies travel with their player.
        const auto& actor = view.get<CharacterComponent>(entity);
        if (actor.IsDead() || actor.Revived || actor.IsPlayer() || actor.IsPlayerSummon() || actor.IsMount() || Gardner::PlayerFollower(actor.FactionsContent))
            continue;
        // A last blow has just landed. A paused owner's game still confirms that death.
        if (const auto* pValues = m_world.try_get<ActorValuesComponent>(entity); pValues && pValues->LastImpact.Player && now - pValues->LastImpact.Tick < 1000)
            continue;
        const auto* pParty = m_world.GetPartyService().GetPlayerParty(pOwner);
        if (!pParty)
            continue;
        const auto need = OwnerNeed(entity);
        const bool wild = actor.LeveledNpcPickId && (actor.IsDragon() || IsFighting(entity));
        const bool refused = Gardner::RefusalCounts(owner.RefusedAt, now);
        Grant nearest{entity};
        for (Player* pNext : pParty->Members)
        {
            // A guard does not carry on with the owner's crime, but it can be after a crime of this partner as well.
            const bool hunted = pNext && owner.Hunts(pNext->GetId()) && Gardner::Fights(need);
            if (!pNext || pNext == pOwner || !pNext->GetCharacter() || !pNext->GetMotion().Playing(now) ||
                !m_world.Shares(pNext, entity) || owner.ShowsStandIn(pNext->GetId()) || owner.GoesWithout(pNext->GetId(), now) ||
                !pNext->GetCellComponent().IsInRange(view.get<CellIdComponent>(entity), actor.IsDragon()) ||
                !(hunted || Gardner::CarriesOn(need, owner.NeedOf(pNext->GetId()), wild, Gardner::GuardMember(actor.FactionsContent)) ||
                  (need == Gardner::Need::Story && owner.NeedOf(pNext->GetId()) == need && Gardner::CopyWillDo(owner.ErrandOf(pNext->GetId()), OwnerErrand(entity)))) ||
                (refused && std::find(owner.InvalidOwners.begin(), owner.InvalidOwners.end(), pNext->GetId()) != owner.InvalidOwners.end()))
                continue;
            if (const float distance = Distance(pNext, entity); !nearest.pNext || (hunted == nearest.Hunted ? distance < nearest.Distance : hunted))
                nearest = {entity, pNext, distance, hunted};
        }
        if (nearest.pNext)
            grants.push_back(nearest);
    }
    // A whole town at once would make the partner's game stutter. Whoever is close to them goes first.
    std::stable_sort(grants.begin(), grants.end(), [](const auto& acLeft, const auto& acRight) { return acLeft.Distance < acRight.Distance; });
    if (grants.size() > 8)
        grants.resize(8);
    // A client that has not loaded this actor declines and is asked again a little later.
    std::map<std::pair<uint32_t, uint32_t>, std::string> passed;
    for (const auto& grant : grants)
    {
        auto& owner = m_world.get<OwnerComponent>(grant.Entity);
        const uint32_t player = owner.GetOwner()->GetId(), epoch = owner.OwnershipEpoch;
        const auto blow = Unanswered(grant.Entity);
        if (!TransferOwnership(grant.pNext, grant.Entity, OwnershipTransferReason::OwnerUnavailable, false))
            continue;
        // A partner who declines in between does not shorten what this player may still have to tell.
        if (!owner.IsLate(player, epoch, now))
        {
            owner.TakenFrom = player;
            owner.TakenEpoch = epoch;
        }
        owner.TakenAt = now;
        passed[{grant.pNext->GetId(), player}] += std::format(" {:X}", World::ToInteger(grant.Entity));
        PassOn(grant.Entity, blow);
    }
    for (const auto& [players, actors] : passed)
        spdlog::info("Player {:X} carries on while the game of player {:X} stands still, actors{}", players.first, players.second, actors);
}

// The blow that emptied the health of this one, if nothing came from its owner's game any more that could have confirmed the death.
// Without that the next game would only see somebody without health, and stand them up again with what its own copy has.
Gardner::Impact CharacterService::Unanswered(const entt::entity aEntity) const noexcept
{
    const auto* pValues = m_world.try_get<ActorValuesComponent>(aEntity);
    const auto* pActor = m_world.try_get<CharacterComponent>(aEntity);
    const auto& owner = m_world.get<OwnerComponent>(aEntity);
    const Player* const pOwner = owner.GetOwner();
    if (!pValues || !pActor || !pOwner || pActor->IsDead() || pActor->IsPlayer() || pActor->IsThrall() || pActor->IsMount() ||
        !pValues->LastImpact.Player || pValues->LastImpact.Answered || pValues->LastImpact.Epoch != owner.OwnershipEpoch)
        return {};
    // A game that was still there half a second later has had the time to answer. That is well before RelieveSilentOwners steps in. It may
    // have been handed on since, and the last owner has had it for a moment only.
    return std::max(pValues->LastImpact.Tick, owner.Since) + 500 >= pOwner->GetHeardAt() ? pValues->LastImpact : Gardner::Impact{};
}

void CharacterService::PassOn(const entt::entity aEntity, const Gardner::Impact& acBlow) const noexcept
{
    if (!acBlow.Player)
        return;
    m_world.ctx().at<ActorValueService>().PassOnKill(acBlow.Player, aEntity);
    // The blow itself has arrived, only its turn is over. Whoever watches hears whose kill it is.
    m_world.get<ActorValuesComponent>(aEntity).LastImpact = {acBlow.Player, acBlow.Membership, m_world.get<OwnerComponent>(aEntity).OwnershipEpoch, acBlow.Tick};
}

bool CharacterService::TransferOwnership(Player* apPlayer, const entt::entity aEntity, const OwnershipTransferReason aReason, const bool aResetInvalidOwners) const noexcept
{
    const char* pReasonName = GetOwnershipTransferReasonName(aReason);
    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent>();
    const auto it = view.find(aEntity);
    if (!apPlayer || it == view.end())
    {
        spdlog::warn("Cannot transfer ownership of actor {:X} for {} because the target is invalid", World::ToInteger(aEntity), pReasonName);
        return false;
    }

    if (view.get<CharacterComponent>(*it).IsPlayer())
        return false;
    auto& ownerComponent = view.get<OwnerComponent>(*it);
    Player* const pOldOwner = ownerComponent.GetOwner();
    if (pOldOwner == apPlayer)
        return true;
    if (ownerComponent.ShowsStandIn(apPlayer->GetId()))
        return false;

    const uint32_t oldOwnerId = pOldOwner ? pOldOwner->GetId() : 0;
    const uint32_t oldEpoch = ownerComponent.OwnershipEpoch;
    const uint32_t newEpoch = Gardner::NextEpoch(oldEpoch);
    const bool asked = pOldOwner && ownerComponent.AskedToSee == oldOwnerId;

    NotifyOwnershipTransfer notify{};
    notify.ServerId = World::ToInteger(aEntity);
    notify.GuardHit = aReason == OwnershipTransferReason::GuardHit;
    // It fights the old owner and goes for the new one in their game as well, so it does not have to stop in between.
    notify.Attacks = aReason == OwnershipTransferReason::Attack || (ownerComponent.Victim && ownerComponent.Hunts(apPlayer->GetId()));
    // An attack on their companion or summoned creature also counts as one on the player, but that is still whom it goes for. If it has
    // turned to somebody else a moment ago, it goes on with them, also if that is another player. One who loads or looks at the map can't defend themselves.
    const auto alive = [&](const uint32_t aId, const bool aPlayers)
    {
        const auto victim = static_cast<entt::entity>(aId);
        const auto* pVictim = m_world.valid(victim) ? m_world.try_get<CharacterComponent>(victim) : nullptr;
        if (!pVictim || pVictim->IsDead() || victim == aEntity || (!aPlayers && pVictim->IsPlayer()))
            return false;
        const auto* pTheirs = m_world.try_get<OwnerComponent>(victim);
        return !pVictim->IsPlayer() || (pTheirs && pTheirs->GetOwner() && pTheirs->GetOwner()->GetMotion().Playing(GameServer::Get()->GetTick()) &&
                                        m_world.Shares(pTheirs->GetOwner(), aEntity));
    };
    if (notify.Attacks && ownerComponent.Facing && alive(ownerComponent.Facing, true))
        notify.Victim = ownerComponent.Facing;
    else if (notify.Attacks && ownerComponent.Victim && alive(*ownerComponent.Victim, false))
        notify.Victim = *ownerComponent.Victim;
    notify.OwnerPlayerId = apPlayer->GetId();
    notify.OwnershipEpoch = newEpoch;
    notify.CurrentActorData = BuildActorData(aEntity);
    notify.LeveledNpcPickId = view.get<CharacterComponent>(*it).LeveledNpcPickId.Id;

    // Many people hold a weapon at their post. That one is not left from a fight. An owner who goes through a door right after a
    // blow has no time to tell of the fight.
    notify.OldFight = ownerComponent.OldFight = notify.CurrentActorData.IsWeaponDrawn &&
                                                (ownerComponent.Victim || ownerComponent.OldFight || ownerComponent.JustDrew);

    EndAlong(aEntity); // with the old owner
    ownerComponent.SetOwner(apPlayer);
    ownerComponent.OwnershipEpoch = newEpoch;
    // DiffersAt stays for everybody whose quest goes another way than the new owner's as well. Two partners who take turns would keep them
    // waiting for good. SettleAllNeeds ends it for the others.
    ownerComponent.AskedToSee = 0;
    ownerComponent.Victim.reset();
    ownerComponent.Facing = 0;
    ownerComponent.Since = GameServer::Get()->GetTick();
    ownerComponent.JustDrew = false;
    ownerComponent.Conversation = {};
    ownerComponent.OfferedScene = {};
    ownerComponent.SceneMembership = 0;
    ownerComponent.OfferedAt = 0;
    ownerComponent.Guard = {};
    ownerComponent.GuardSheathedAt = 0;
    if (auto* pMovement = m_world.try_get<MovementComponent>(aEntity))
    {
        pMovement->ReceivedAt = 0;
        pMovement->Tick = 0;
    }
    if (auto* pValues = m_world.try_get<ActorValuesComponent>(aEntity))
    {
        pValues->LastImpact = {};
        pValues->PendingGuestHit = 0;
    }
    if (aResetInvalidOwners)
        ownerComponent.InvalidOwners.clear();

    if (!GameServer::Get()->SendToPlayersInRange(notify, aEntity, pOldOwner))
        spdlog::error("Failed to broadcast ownership transfer for actor {:X}", notify.ServerId);

    // The former owner may already be out of range, so notify it directly as well. One who has left this world
    // gives the actor back instead.
    if (pOldOwner && m_world.Shares(pOldOwner, aEntity))
    {
        pOldOwner->Send(notify);
        // Theirs may have come along a moment ago, and the first movement from the new place is still on its way.
        PartFrom(pOldOwner, aEntity);
    }

    spdlog::log(
        aReason == OwnershipTransferReason::Attack ? spdlog::level::info : spdlog::level::debug,
        "Transferred ownership of actor {:X} from player {:X} to player {:X} for {} (epoch {} to {})",
        notify.ServerId, oldOwnerId, notify.OwnerPlayerId, pReasonName, oldEpoch, newEpoch);

    // The former owner had none to run and wanted to see this one. Somebody whose save needs it may have taken it before they could
    // give it back, and the news that they can't run it comes too late then.
    if (asked)
        ShowStandIn(pOldOwner, aEntity);
    return true;
}

void CharacterService::TransferToNextOwner(const entt::entity aEntity, const OwnershipTransferReason aReason) const noexcept
{
    const char* pReasonName = GetOwnershipTransferReasonName(aReason);
    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent>();
    const auto it = view.find(aEntity);
    if (it == view.end())
    {
        spdlog::warn("Cannot select a new owner for actor {:X} after {} because the actor is missing", World::ToInteger(aEntity), pReasonName);
        return;
    }

    auto& ownerComponent = view.get<OwnerComponent>(*it);
    const auto& characterComponent = view.get<CharacterComponent>(*it);
    const auto& cellIdComponent = view.get<CellIdComponent>(*it);
    // Its rider's game gives it away, so nobody sits on it any more.
    if (characterComponent.IsMount())
        m_world.ctx().at<RideService>().End(World::ToInteger(aEntity));

    // Somebody in a loading screen or an open map would let the actor stand still, and whoever is under attack or needs it would
    // ask for it at once. After that the nearest comes first.
    const uint64_t now = GameServer::Get()->GetTick();
    Vector<std::tuple<int, float, Player*>> candidates;
    for (Player* pPlayer : m_world.GetPlayerManager())
        if (m_world.Shares(pPlayer, aEntity))
            candidates.emplace_back((pPlayer->GetMotion().Playing(now) ? 0 : 3) + (ownerComponent.Hunts(pPlayer->GetId()) ? 0 : ownerComponent.NeedOf(pPlayer->GetId()) != Gardner::Need::None ? 1 : 2),
                                    Distance(pPlayer, aEntity), pPlayer);
    std::stable_sort(candidates.begin(), candidates.end(), [](const auto& acLeft, const auto& acRight)
                     { return std::tie(std::get<0>(acLeft), std::get<1>(acLeft)) < std::tie(std::get<0>(acRight), std::get<1>(acRight)); });

    const auto blow = Unanswered(aEntity);
    for (const auto& [rank, distance, pPlayer] : candidates)
    {
        if (pPlayer == ownerComponent.GetOwner() || !pPlayer->GetCharacter() || !m_world.valid(*pPlayer->GetCharacter()))
            continue;

        if (std::find(ownerComponent.InvalidOwners.begin(), ownerComponent.InvalidOwners.end(), pPlayer->GetId()) != ownerComponent.InvalidOwners.end())
            continue;

        if (!pPlayer->GetCellComponent().IsInRange(cellIdComponent, characterComponent.IsDragon()) || ownerComponent.GoesWithout(pPlayer->GetId(), now))
            continue;

        // Retain every owner that declined this handoff chain so the actor cannot bounce between unloaded clients.
        if (TransferOwnership(pPlayer, aEntity, aReason, false))
        {
            PassOn(aEntity, blow);
            return;
        }
    }

    spdlog::debug("Removing actor {:X} after {} because no eligible owner remains", World::ToInteger(aEntity), pReasonName);
    m_world.GetDispatcher().trigger(CharacterRemoveEvent(World::ToInteger(aEntity)));
}

ActorData CharacterService::BuildActorData(const entt::entity acEntity) const noexcept
{
    ActorData actorData{};

    const auto* pActorValuesComponent = m_world.try_get<ActorValuesComponent>(acEntity);
    if (pActorValuesComponent)
    {
        actorData.InitialActorValues = pActorValuesComponent->CurrentActorValues;
    }

    const auto* pInventoryComponent = m_world.try_get<InventoryComponent>(acEntity);
    if (pInventoryComponent)
    {
        actorData.InitialInventory = pInventoryComponent->Content;
    }

    actorData.IsDead = false;
    const auto* pCharacterComponent = m_world.try_get<CharacterComponent>(acEntity);
    if (pCharacterComponent)
    {
        actorData.IsDead = pCharacterComponent->IsDead();
        actorData.IsWeaponDrawn = pCharacterComponent->IsWeaponDrawn();
    }

    return actorData;
}

void CharacterService::ProcessFactionsChanges() const noexcept
{
    static std::chrono::steady_clock::time_point lastSendTimePoint;
    constexpr auto cDelayBetweenSnapshots = 2000ms;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSendTimePoint < cDelayBetweenSnapshots)
        return;

    lastSendTimePoint = now;

    const auto characterView = m_world.view<CellIdComponent, CharacterComponent, OwnerComponent>();

    TiltedPhoques::Map<Player*, NotifyFactionsChanges> messages;

    for (auto entity : characterView)
    {
        auto& characterComponent = characterView.get<CharacterComponent>(entity);
        auto& cellIdComponent = characterView.get<CellIdComponent>(entity);
        auto& ownerComponent = characterView.get<OwnerComponent>(entity);

        // If we have nothing new to send skip this
        if (!characterComponent.IsDirtyFactions())
            continue;

        for (auto pPlayer : m_world.GetPlayerManager())
        {
            if (pPlayer == ownerComponent.GetOwner() || !m_world.Sees(pPlayer, entity))
                continue;

            if (!cellIdComponent.IsInRange(pPlayer->GetCellComponent(), characterComponent.IsDragon()))
                continue;

            auto& message = messages[pPlayer];
            message.OwnershipEpochs[World::ToInteger(entity)] = ownerComponent.OwnershipEpoch;
            auto& change = message.Changes[World::ToInteger(entity)];

            change = characterComponent.FactionsContent;
        }

        characterComponent.SetDirtyFactions(false);
    }

    for (auto [pPlayer, message] : messages)
    {
        if (!message.Changes.empty())
            pPlayer->Send(message);
    }
}
