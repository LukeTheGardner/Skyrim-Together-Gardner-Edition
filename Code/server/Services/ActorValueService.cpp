#include <Components.h>
#include <Messages/RequestActorValueChanges.h>
#include <Messages/RequestActorMaxValueChanges.h>
#include <Messages/RequestHealthChangeBroadcast.h>
#include <Messages/RequestDeathStateChange.h>
#include <Messages/RequestBodyRest.h>
#include <Services/ActorValueService.h>
#include <World.h>
#include <GameServer.h>
#include <Gardner/GeneratedLoot.h>
#include <Gardner/Combat.h>
#include <Gardner/ActorValuePolicy.h>
#include <Services/InventoryService.h>
#include <Messages/NotifyActorValueChanges.h>
#include <Messages/NotifyActorMaxValueChanges.h>
#include <Messages/NotifyHealthChangeBroadcast.h>
#include <Messages/NotifyDeathStateChange.h>
#include <Messages/NotifyBodyRest.h>
#include <Gardner/Rest.h>

ActorValueService::ActorValueService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_updateHealthConnection = aDispatcher.sink<PacketEvent<RequestActorValueChanges>>().connect<&ActorValueService::OnActorValueChanges>(this);
    m_updateMaxValueConnection = aDispatcher.sink<PacketEvent<RequestActorMaxValueChanges>>().connect<&ActorValueService::OnActorMaxValueChanges>(this);
    m_updateDeltaHealthConnection = aDispatcher.sink<PacketEvent<RequestHealthChangeBroadcast>>().connect<&ActorValueService::OnHealthChangeBroadcast>(this);
    m_deathStateConnection = aDispatcher.sink<PacketEvent<RequestDeathStateChange>>().connect<&ActorValueService::OnDeathStateChange>(this);
    m_bodyRestConnection = aDispatcher.sink<PacketEvent<RequestBodyRest>>().connect<&ActorValueService::OnBodyRest>(this);
}

void ActorValueService::OnActorValueChanges(const PacketEvent<RequestActorValueChanges>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;

    auto actorValuesView = m_world.view<ActorValuesComponent, OwnerComponent>();

    auto it = actorValuesView.find(static_cast<entt::entity>(message.Id));

    if (it == actorValuesView.end() || !actorValuesView.get<OwnerComponent>(*it).IsCurrentOwner(acMessage.pPlayer, message.OwnershipEpoch))
        return;

    if (!message.ValuesDecoded || !Gardner::ActorValuePolicy::Valid(message.Values))
        return;

    auto& actorValuesComponent = actorValuesView.get<ActorValuesComponent>(*it);
    NotifyActorValueChanges notify;
    for (auto& [id, value] : message.Values)
    {
        if (Gardner::LocalDisposition(id))
            continue;
        if (id == Gardner::kHealth)
        {
            const auto* pActor = m_world.try_get<CharacterComponent>(*it);
            // A periodic owner sample can cross another player's sword hit
            // in flight. Only the simulation that has seen that hit may correct it.
            if ((pActor && pActor->IsDead() && !pActor->IsPlayer()) ||
                message.LastHealthSequence < actorValuesComponent.PendingGuestHit ||
                message.LastHealthSequence > actorValuesComponent.BroadcastSequence)
                continue;
            actorValuesComponent.PendingGuestHit = 0;
            if (pActor && !pActor->IsPlayer())
                notify.Condition = Gardner::ValidCondition(message.Condition, value);
            if (value > 0.f)
                actorValuesComponent.LastImpact = {};
            else if (notify.Condition == Gardner::NpcCondition::Down)
                actorValuesComponent.LastImpact.Answered = true;
        }
        actorValuesComponent.CurrentActorValues.ActorValuesList[id] = value;
        notify.Values[id] = value;
    }

    if (notify.Values.empty())
        return;
    notify.OwnershipEpoch = message.OwnershipEpoch;
    notify.Id = acMessage.Packet.Id;

    const entt::entity cEntity = static_cast<entt::entity>(message.Id);
    if (!GameServer::Get()->SendToPlayersInRange(notify, cEntity, acMessage.pPlayer))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void ActorValueService::OnActorMaxValueChanges(const PacketEvent<RequestActorMaxValueChanges>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;

    auto actorValuesView = m_world.view<ActorValuesComponent, OwnerComponent>();

    auto it = actorValuesView.find(static_cast<entt::entity>(message.Id));

    if (it == actorValuesView.end() || !actorValuesView.get<OwnerComponent>(*it).IsCurrentOwner(acMessage.pPlayer, message.OwnershipEpoch))
        return;

    if (!message.ValuesDecoded || !Gardner::ActorValuePolicy::Valid(message.Values))
        return;

    auto& actorValuesComponent = actorValuesView.get<ActorValuesComponent>(*it);
    NotifyActorMaxValueChanges notify;
    for (const auto& [id, value] : message.Values)
    {
        if (Gardner::LocalDisposition(id))
            continue;
        actorValuesComponent.CurrentActorValues.ActorMaxValuesList[id] = value;
        notify.Values[id] = value;
    }
    if (notify.Values.empty())
        return;
    notify.OwnershipEpoch = message.OwnershipEpoch;
    notify.Id = message.Id;

    const entt::entity cEntity = static_cast<entt::entity>(message.Id);
    if (!GameServer::Get()->SendToPlayersInRange(notify, cEntity, acMessage.pPlayer))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void ActorValueService::OnHealthChangeBroadcast(const PacketEvent<RequestHealthChangeBroadcast>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;

    const auto entity = static_cast<entt::entity>(message.Id);
    auto view = m_world.view<ActorValuesComponent, OwnerComponent, CharacterComponent, CellIdComponent>();
    if (view.find(entity) == view.end())
        return;

    const auto& owner = view.get<OwnerComponent>(entity);
    const auto& actor = view.get<CharacterComponent>(entity);
    // A blow that a silent player struck before losing this NPC counts on the new owner's copy.
    const bool late = message.DirectPlayerHit && owner.IsLate(acMessage.pPlayer->GetId(), message.OwnershipEpoch, GameServer::Get()->GetTick());
    const uint32_t epoch = late ? owner.OwnershipEpoch : message.OwnershipEpoch;
    const bool isOwner = owner.IsCurrentOwner(acMessage.pPlayer, epoch);
    // Only a player's own local attack may affect an NPC simulated on another client.
    if (!owner.GetOwner() || actor.IsDead() || !epoch || owner.OwnershipEpoch != epoch ||
        !Gardner::ValidDelta(message.DeltaHealth, message.DirectPlayerHit) ||
        (message.DirectPlayerHit && actor.IsPlayer()) ||
        (!isOwner && (!message.DirectPlayerHit || !acMessage.pPlayer->GetCharacter() || !m_world.Shares(acMessage.pPlayer, entity) ||
            !view.get<CellIdComponent>(entity).IsInRange(acMessage.pPlayer->GetCellComponent(), actor.IsDragon()))) ||
        !acMessage.pPlayer->AcceptHealthSequence(message.Sequence))
        return;

    auto& state = view.get<ActorValuesComponent>(entity);
    auto& values = state.CurrentActorValues;
    const auto health = values.ActorValuesList.find(Gardner::kHealth);
    const auto maximum = values.ActorMaxValuesList.find(Gardner::kHealth);
    bool survivingLoss{};
    if (health != values.ActorValuesList.end())
    {
        const float previous = health->second;
        const float cap = maximum == values.ActorMaxValuesList.end() ? 0.f : maximum->second;
        const float after = Gardner::HealthAfter(previous, message.DeltaHealth, cap);
        survivingLoss = std::isfinite(previous) && after > 0.f && after < previous;
        health.value() = after;
        // A hit on an already depleted actor cannot take credit. Any recovery removes the old evidence.
        if (after > 0.f || !std::isfinite(previous))
            state.LastImpact = {};
        else if (previous > 0.f && after == 0.f)
        {
            state.LastImpact = {};
            if (message.DirectPlayerHit)
            {
                state.LastImpact = {acMessage.pPlayer->GetId(), acMessage.pPlayer->GetParty().MembershipId,
                                    epoch, GameServer::Get()->GetTick()};
                m_world.GetQuestService().OnImpact(message.Id, state.LastImpact);
            }
        }
    }
    else
        state.LastImpact = {};

    // A surviving, idle guard can respond on the nearby attacker's game. The
    // signed-in sender of this accepted direct hit is the only candidate.
    const bool guardStrike = message.DirectPlayerHit && survivingLoss && Gardner::GuardMember(actor.FactionsContent);
    NotifyHealthChangeBroadcast notify;
    notify.Id = message.Id;
    notify.OwnershipEpoch = epoch;
    notify.Sequence = ++state.BroadcastSequence;
    notify.DirectPlayerHit = message.DirectPlayerHit;
    if (message.DirectPlayerHit)
    {
        notify.AttackerPlayerId = acMessage.pPlayer->GetId();
        state.Struck(acMessage.pPlayer->GetId(), GameServer::Get()->GetTick());
    }
    if (!isOwner)
        state.PendingGuestHit = notify.Sequence;
    notify.DeltaHealth = message.DeltaHealth;
    if (!GameServer::Get()->SendToPlayersInRange(notify, entity, acMessage.pPlayer))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
    if (guardStrike)
        m_world.GetCharacterService().FollowGuardStrike(acMessage.pPlayer, entity, epoch);
}

// Killed in a turn that ended in silence, or by the player who only now runs it. The new owner's game finishes its copy
// and confirms the death like any other. Only a blow that has arrived can earn the kill, so nobody gets credit here.
void ActorValueService::PassOnKill(uint32_t aPlayer, const entt::entity aEntity) const noexcept
{
    auto* pState = m_world.try_get<ActorValuesComponent>(aEntity);
    const auto& owner = m_world.get<OwnerComponent>(aEntity);
    if (!pState || !owner.GetOwner() || m_world.get<CharacterComponent>(aEntity).IsDead())
        return;
    auto& values = pState->CurrentActorValues.ActorValuesList;
    if (const auto health = values.find(Gardner::kHealth); health != values.end() && health->second > 0.f)
    {
        health.value() = 0.f;
        pState->LastImpact = {};
    }
    NotifyHealthChangeBroadcast kill;
    kill.Id = World::ToInteger(aEntity);
    kill.OwnershipEpoch = owner.OwnershipEpoch;
    kill.Sequence = pState->PendingGuestHit = ++pState->BroadcastSequence;
    kill.DirectPlayerHit = true;
    kill.AttackerPlayerId = aPlayer;
    kill.DeltaHealth = -1000000.f;
    owner.GetOwner()->Send(kill);
    spdlog::info("Passed the kill of actor {:X} by player {:X} on to its new owner", kill.Id, aPlayer);
}

void ActorValueService::OnDeathStateChange(const PacketEvent<RequestDeathStateChange>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;

    auto characterView = m_world.view<CharacterComponent, OwnerComponent>();

    const auto it = characterView.find(static_cast<entt::entity>(message.Id));

    if (it == characterView.end())
        return;
    const auto& owner = characterView.get<OwnerComponent>(*it);
    if (!owner.IsCurrentOwner(acMessage.pPlayer, message.OwnershipEpoch))
    {
        if (message.IsDead && m_world.Shares(acMessage.pPlayer, *it) &&
            owner.IsLate(acMessage.pPlayer->GetId(), message.OwnershipEpoch, GameServer::Get()->GetTick()))
            PassOnKill(acMessage.pPlayer->GetId(), *it);
        return;
    }

    auto& characterComponent = characterView.get<CharacterComponent>(*it);
    if (characterComponent.IsDead() == message.IsDead)
        return;

    const bool thrall = characterComponent.IsThrall();
    characterComponent.SetDead(message.IsDead, message.OwnershipEpoch);
    characterComponent.Revived |= !message.IsDead && !characterComponent.IsPlayer();
    characterComponent.Raised = message.Raised && !message.IsDead && !characterComponent.IsPlayer();
    if (!message.IsDead)
        characterComponent.RaisedOld = characterComponent.Raised && !characterComponent.DiedInSession;
    // What an earlier owner still has to tell is about the life that ends here. It must not hurt a raised body.
    characterView.get<OwnerComponent>(*it).TakenEpoch = 0;
    if (message.IsDead)
    {
        if (!characterComponent.IsPlayer())
            characterComponent.SetWeaponDrawn(false);
        if (auto* pAnimation = m_world.try_get<AnimationComponent>(*it))
            pAnimation->ActionsReplayCache.Clear();
    }
    characterComponent.DiedInSession = message.IsDead && !characterComponent.RaisedOld && !characterComponent.IsPlayer() && !characterComponent.IsDragon() &&
                                       !characterComponent.IsMount() && m_world.all_of<FormIdComponent>(*it);
    uint32_t killer{};
    if (auto* pState = m_world.try_get<ActorValuesComponent>(*it))
    {
        if (message.IsDead && pState->LastImpact.Epoch == message.OwnershipEpoch)
            killer = pState->LastImpact.Player;
        pState->PendingGuestHit = 0;
        if (message.IsDead && !characterComponent.IsPlayer())
            pState->CurrentActorValues.ActorValuesList[Gardner::kHealth] = 0.f;
        if (!message.IsDead)
            pState->LastImpact = {};
    }
    // Somebody's own one beside the party's one is nobody else's. A body that lies down again was struck down before, and one that a spell
    // raises has fallen all the same.
    if (const auto* pForm = m_world.try_get<FormIdComponent>(*it); pForm && !characterComponent.IsPlayer() && !characterComponent.IsPlayerSummon() &&
        !characterComponent.IsMount() && !thrall && m_world.all_of<RealmComponent>(*it) && !m_world.all_of<OwnOneComponent>(*it))
    {
        const auto home = m_world.get<RealmComponent>(*it).Home;
        auto& falls = m_world.GetRealmService().Remember(home).Falls;
        const uint64_t now = GameServer::Get()->GetTick();
        // Without a blow of its own it is the party's earlier kill that has reached one more save. That is no new one, and everybody
        // hears whose blow it was.
        auto earlier = message.IsDead && !killer ? falls.Find(pForm->Id, now, acMessage.pPlayer->GetUsername()) : std::nullopt;
        if (auto& told = m_world.get<OwnerComponent>(*it).Fell; !earlier && message.IsDead && !killer && told && told->Player == acMessage.pPlayer->GetId() && now < told->Until)
            earlier = told->Striker;
        else if (!message.IsDead)
            told.reset();
        if (earlier)
            killer = *earlier;
        else if (message.IsDead)
            falls.Record(pForm->Id, killer, now, m_world.GetRealmService().MembersOf(home));
        else if (!characterComponent.Raised)
            falls.Forget(pForm->Id);
    }
    spdlog::debug("Updating death state {:x}:{}", message.Id, message.IsDead);

    NotifyDeathStateChange notify;
    notify.OwnershipEpoch = message.OwnershipEpoch;
    notify.Id = message.Id;
    notify.IsDead = message.IsDead;
    notify.KillerPlayerId = killer;
    notify.Raised = message.IsDead ? thrall : characterComponent.Raised;
    if (characterComponent.Raised)
        notify.RaiserPlayerId = acMessage.pPlayer->GetId();
    // Also a dragon, or somebody without a leveled list. Their bodies in the other games get nothing by themselves either.
    if (message.IsDead && !characterComponent.RaisedOld && !characterComponent.IsPlayer() && !characterComponent.IsPlayerSummon() &&
        !characterComponent.IsMount() && (message.DeathItems.Partial || !characterComponent.LeveledNpcPickId.Id.ModId) && InventoryService::ShareCommonLoot())
    {
        if (auto* inventory = m_world.try_get<InventoryComponent>(*it))
        {
            notify.DeathItems = inventory->Death.Confirm(inventory->Content, message.DeathItems,
                                                          message.OwnershipEpoch, GameServer::Get()->GetTick());
        }
    }

    const entt::entity cEntity = static_cast<entt::entity>(message.Id);
    if (!GameServer::Get()->SendToPlayersInRange(notify, cEntity, acMessage.pPlayer))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);

    if (message.IsDead && !characterComponent.IsPlayer())
        m_world.GetQuestService().OnDeath(message.Id, message.OwnershipEpoch);
}

// Whoever gets there later finds the body where it lies in the owner's game, and not where the actor last stood.
void ActorValueService::OnBodyRest(const PacketEvent<RequestBodyRest>& acMessage) const noexcept
{
    const auto& rest = acMessage.Packet.Rest;
    const auto entity = static_cast<entt::entity>(rest.Id);
    const auto view = m_world.view<CharacterComponent, OwnerComponent, MovementComponent, CellIdComponent>();
    if (const auto it = view.find(entity); it == view.end())
        return;
    const auto& character = view.get<CharacterComponent>(entity);
    auto& movement = view.get<MovementComponent>(entity);
    if (!view.get<OwnerComponent>(entity).IsCurrentOwner(acMessage.pPlayer, rest.OwnershipEpoch) || !character.IsDead() || character.IsPlayer() ||
        !Gardner::LiesNear(rest.Position.x, rest.Position.y, rest.Position.z, movement.Position.x, movement.Position.y, movement.Position.z))
        return;
    movement.Position = rest.Position;
    auto& cell = view.get<CellIdComponent>(entity);
    if (cell.WorldSpaceId)
        cell.CenterCoords = GridCellCoords::CalculateGridCellCoords(rest.Position.x, rest.Position.y);

    NotifyBodyRest notify;
    notify.Rest = rest;
    if (!GameServer::Get()->SendToPlayersInRange(notify, entity, acMessage.pPlayer))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}
