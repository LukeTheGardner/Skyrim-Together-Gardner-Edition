#include <TiltedOnlinePCH.h>

#include <Services/ActorValueService.h>
#include <Services/PartyService.h>
#include <World.h>
#include <Forms/ActorValueInfo.h>
#include <Games/References.h>
#include <Components.h>
#include <Systems/OwnershipSystem.h>

#include <Events/UpdateEvent.h>
#include <Events/ActorRemovedEvent.h>
#include <Events/ConnectedEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/HealthChangeEvent.h>

#include <Messages/NotifyActorValueChanges.h>
#include <Messages/RequestActorValueChanges.h>
#include <Messages/NotifyActorMaxValueChanges.h>
#include <Messages/RequestActorMaxValueChanges.h>
#include <Messages/NotifyHealthChangeBroadcast.h>
#include <Messages/RequestHealthChangeBroadcast.h>
#include <Messages/NotifyDeathStateChange.h>
#include <Messages/RequestDeathStateChange.h>
#include <Messages/NotifyOwnershipTransfer.h>

#include <misc/ActorValueOwner.h>
#include <Gardner/Combat.h>
#include <Gardner/ActorValuePolicy.h>
#include <Gardner/Encounter.h>
#include <Gardner/Guard.h>
#include <Gardner/GeneratedLoot.h>
#include <Gardner/MovingItems.h>
#include <Gardner/OwnDeaths.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <PlayerCharacter.h>
#include <Games/Skyrim/Interface/UI.h>
#include <Services/DiscoveryService.h>

ActorValueService::ActorValueService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_dispatcher(aDispatcher)
    , m_transport(aTransport)
{
    m_world.on_construct<LocalComponent>().connect<&ActorValueService::OnLocalComponentAdded>(this);
    m_dispatcher.sink<DisconnectedEvent>().connect<&ActorValueService::OnDisconnected>(this);
    m_dispatcher.sink<ActorRemovedEvent>().connect<&ActorValueService::OnActorRemoved>(this);
    m_dispatcher.sink<UpdateEvent>().connect<&ActorValueService::OnUpdate>(this);
    m_dispatcher.sink<NotifyActorValueChanges>().connect<&ActorValueService::OnActorValueChanges>(this);
    m_dispatcher.sink<NotifyActorMaxValueChanges>().connect<&ActorValueService::OnActorMaxValueChanges>(this);
    m_dispatcher.sink<HealthChangeEvent>().connect<&ActorValueService::OnHealthChange>(this);
    m_dispatcher.sink<NotifyHealthChangeBroadcast>().connect<&ActorValueService::OnHealthChangeBroadcast>(this);
    m_dispatcher.sink<NotifyDeathStateChange>().connect<&ActorValueService::OnDeathStateChange>(this);
    m_dispatcher.sink<NotifyOwnershipTransfer>().connect<&ActorValueService::OnOwnershipTransfer>(this);
}

void ActorValueService::CreateActorValuesComponent(const entt::entity aEntity, Actor* apActor) noexcept
{
    auto& actorValuesComponent = m_world.emplace_or_replace<ActorValuesComponent>(aEntity);

    for (int i = 0; i < ActorValueInfo::kActorValueCount; i++)
    {
        // The others may still have these from a previous owner, whose one has another maximum. Every new owner reports them.
        if (Gardner::Vital(i))
            continue;
        float value = apActor->GetActorValue(i);
        actorValuesComponent.CurrentActorValues.ActorValuesList.insert({i, value});
        float maxValue = apActor->GetActorPermanentValue(i);
        actorValuesComponent.CurrentActorValues.ActorMaxValuesList.insert({i, maxValue});
    }
}

// The others count health as a share of the maximum, so that has to be there first.
void ActorValueService::SendMaxima(const entt::entity aEntity, Actor* apActor) noexcept
{
    auto* pKnown = m_world.try_get<ActorValuesComponent>(aEntity);
    if (!pKnown)
        return;

    const auto& localComponent = m_world.get<LocalComponent>(aEntity);
    RequestActorMaxValueChanges request;
    request.Id = localComponent.Id;
    request.OwnershipEpoch = localComponent.OwnershipEpoch;
    for (uint32_t id : {ActorValueInfo::kHealth, ActorValueInfo::kMagicka, ActorValueInfo::kStamina})
    {
        const float most = apActor->GetActorPermanentValue(id);
        float& known = pKnown->CurrentActorValues.ActorMaxValuesList[id];
        if (std::isfinite(most) && most != known)
            request.Values[id] = known = most;
    }
    if (!request.Values.empty())
        m_transport.Send(request);
}

void ActorValueService::OnLocalComponentAdded(entt::registry& aRegistry, const entt::entity aEntity) noexcept
{
    const auto& formIdComponent = aRegistry.get<FormIdComponent>(aEntity);
    Actor* pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));

    if (pActor != NULL)
    {
        auto& localComponent = aRegistry.get<LocalComponent>(aEntity);
        localComponent.IsDead = pActor->IsDead();
        localComponent.IsWeaponDrawn = pActor->actorState.IsWeaponDrawn();
        CreateActorValuesComponent(aEntity, pActor);
    }
}

void ActorValueService::OnDisconnected(const DisconnectedEvent& acEvent) noexcept
{
    m_smallHealthChanges.clear();
    m_takenOver.clear();
    m_nextHealthSequence = 1;
    // TODO: upstream reports intermittent issues clearing the value cache.
    m_world.clear<ActorValuesComponent>();
    m_world.clear<DeathReview>();
}

void ActorValueService::OnActorRemoved(const ActorRemovedEvent& acEvent) noexcept
{
    if (!m_transport.IsConnected())
        return;

    auto view = m_world.view<FormIdComponent>();
    const uint32_t formId = acEvent.FormId;

    const auto it = std::find_if(
        std::begin(view), std::end(view),
        [view, formId](auto entity)
        {
            const auto& formIdComponent = view.get<FormIdComponent>(entity);

            return formIdComponent.Id == formId;
        });

    if (it != std::end(view))
        m_world.remove<ActorValuesComponent>(*it);
}

void ActorValueService::OnUpdate(const UpdateEvent& acEvent) noexcept
{
    RunSmallHealthUpdates();
    RunDeathStateUpdates();
    RunActorValuesUpdates();
}

void ActorValueService::OnOwnershipTransfer(const NotifyOwnershipTransfer& acMessage) noexcept
{
    if (acMessage.OwnerPlayerId == m_transport.GetLocalPlayerId())
        m_takenOver[acMessage.ServerId] = TakenOver{acMessage.OwnershipEpoch, acMessage.CurrentActorData.InitialActorValues};
}

void ActorValueService::BroadcastActorValues() noexcept
{
    if (!m_transport.IsConnected())
        return;

    // Send pending signed changes before their matching absolute owner sample.
    FlushHealth();
    auto view = m_world.view<FormIdComponent, LocalComponent, ActorValuesComponent>();

    for (auto entity : view)
    {
        auto& formIdComponent = view.get<FormIdComponent>(entity);
        auto* pForm = TESForm::GetById(formIdComponent.Id);
        auto* pActor = Cast<Actor>(pForm);

        if (!pActor)
            continue;

        auto& localComponent = view.get<LocalComponent>(entity);
        auto& actorValuesComponent = view.get<ActorValuesComponent>(entity);

        // This one never took over what the previous owner's was like, for example slowed by a spell. A body that a session made
        // in another game is still like that, and would stay so for good if nobody reported the difference.
        if (const auto taken = m_takenOver.find(localComponent.Id); taken != m_takenOver.end() && taken->second.OwnershipEpoch == localComponent.OwnershipEpoch)
        {
            auto& known = actorValuesComponent.CurrentActorValues;
            for (const auto& [id, value] : taken->second.Known.ActorValuesList)
                if (!Gardner::Vital(id))
                    known.ActorValuesList[id] = value;
            for (const auto& [id, value] : taken->second.Known.ActorMaxValuesList)
                if (!Gardner::Vital(id))
                    known.ActorMaxValuesList[id] = value;
        }

        // All other maxima follow their values. A body that a session made takes the value as the base that the maximum builds on.
        SendMaxima(entity, pActor);

        RequestActorValueChanges requestValueChanges;
        requestValueChanges.Id = localComponent.Id;
        requestValueChanges.OwnershipEpoch = localComponent.OwnershipEpoch;
        requestValueChanges.LastHealthSequence = localComponent.LastHealthSequence;
        RequestActorMaxValueChanges requestMaxValueChanges;
        requestMaxValueChanges.Id = localComponent.Id;
        requestMaxValueChanges.OwnershipEpoch = localComponent.OwnershipEpoch;

        bool isPlayer = pActor->GetExtension() && pActor->GetExtension()->IsPlayer();

        for (int i = 0; i < ActorValueInfo::kActorValueCount; i++)
        {
            if (Gardner::LocalDisposition(i) || (isPlayer && i == ActorValueInfo::kDragonSouls))
                continue;
            
            float newValue = pActor->GetActorValue(i);
            float oldValue = actorValuesComponent.CurrentActorValues.ActorValuesList[i];
            if (newValue != oldValue || (i == ActorValueInfo::kHealth && localComponent.ConfirmHealth))
            {
                requestValueChanges.Values.insert({i, newValue});
                actorValuesComponent.CurrentActorValues.ActorValuesList[i] = newValue;
            }

            float newMaxValue = pActor->GetActorPermanentValue(i);
            float oldMaxValue = actorValuesComponent.CurrentActorValues.ActorMaxValuesList[i];
            if (newMaxValue != oldMaxValue)
            {
                requestMaxValueChanges.Values.insert({i, newMaxValue});
                actorValuesComponent.CurrentActorValues.ActorMaxValuesList[i] = newMaxValue;
            }
        }

        if (requestValueChanges.Values.size() > 0)
        {
            if (m_transport.Send(requestValueChanges))
                localComponent.ConfirmHealth = false;
        }

        if (requestMaxValueChanges.Values.size() > 0)
        {
            m_transport.Send(requestMaxValueChanges);
        }
    }
    m_takenOver.clear();
}

void ActorValueService::OnHealthChange(const HealthChangeEvent& acEvent) noexcept
{
    if (!m_transport.IsConnected())
        return;

    auto view = m_world.view<FormIdComponent>();

    const auto hitteeIt = std::find_if(std::begin(view), std::end(view), [id = acEvent.HitteeId, view](entt::entity entity) { return view.get<FormIdComponent>(entity).Id == id; });

    if (hitteeIt == std::end(view))
    {
        spdlog::warn("Health change event form id component not found, form id: {:X}", acEvent.HitteeId);
        return;
    }

    const auto ownership = OwnershipSystem::GetOutgoingOwnership(m_world, *hitteeIt, acEvent.DirectPlayerHit);
    if (!ownership || !Gardner::ValidDelta(acEvent.DeltaHealth, acEvent.DirectPlayerHit))
        return;

    if (acEvent.DirectPlayerHit && acEvent.DeltaHealth < 0.f)
    {
        const auto player = m_transport.GetLocalPlayerId();
        view.get<FormIdComponent>(*hitteeIt).StruckAt = m_world.GetTick();
        m_world.GetCharacterService().EndGuardRecovery(player);
        if (auto* pOwner = m_world.try_get<LocalComponent>(*hitteeIt); pOwner && !m_world.all_of<PlayerComponent>(*hitteeIt))
        {
            const auto now = m_world.GetTick();
            pOwner->Fight.Hit(player, now);
            // Reconcile the predicted delta against the engine even for the owner.
            pOwner->ConfirmHealth = true;
            pOwner->Pulse.Impact(now);
        }
    }
    const uint32_t serverId = ownership->ServerId;
    const uint32_t epoch = ownership->OwnershipEpoch;
    if (acEvent.DirectPlayerHit && m_world.all_of<RemoteComponent>(*hitteeIt))
    {
        const uint64_t now = m_world.GetTick();
        view.get<FormIdComponent>(*hitteeIt).Strike = {epoch, now};
        auto& remote = m_world.get<RemoteComponent>(*hitteeIt);
        const auto stamp = Gardner::g_boundary.Capture();
        if (now && acEvent.DeltaHealth > -1.f)
        {
            const float amount = remote.Damage.Add(epoch, now, stamp, acEvent.DeltaHealth);
            if (amount < 0.f)
                SendHealth(serverId, epoch, amount, true);
            return;
        }
        const float pending = remote.Damage.Drain(epoch, now, stamp, true);
        if (pending < 0.f)
            SendHealth(serverId, epoch, pending, true);
    }
    if (!acEvent.DirectPlayerHit && std::abs(acEvent.DeltaHealth) < 1.f)
    {
        auto& pending = m_smallHealthChanges[serverId];
        if (pending.OwnershipEpoch != epoch)
            pending = PendingHealth{epoch, 0.f};
        pending.Delta += acEvent.DeltaHealth;
        return;
    }

    // Keep a direct hit distinct from regeneration and ambient damage.
    auto it = m_smallHealthChanges.find(serverId);
    if (it != m_smallHealthChanges.end())
    {
        if (it->second.OwnershipEpoch == epoch)
            SendHealth(serverId, epoch, it->second.Delta, false);
        m_smallHealthChanges.erase(it);
    }
    SendHealth(serverId, epoch, acEvent.DeltaHealth, acEvent.DirectPlayerHit);
}

void ActorValueService::SendHealth(uint32_t aId, uint32_t aEpoch, float aDelta, bool aDirectHit) noexcept
{
    if (!aEpoch || !Gardner::ValidDelta(aDelta, aDirectHit))
        return;

    RequestHealthChangeBroadcast message;
    message.Id = aId;
    message.OwnershipEpoch = aEpoch;
    message.Sequence = m_nextHealthSequence++;
    message.DeltaHealth = aDelta;
    message.DirectPlayerHit = aDirectHit;
    m_transport.Send(message);
}

void ActorValueService::FlushHealth() noexcept
{
    for (const auto& [id, pending] : m_smallHealthChanges)
    {
        const auto entity = Utils::FindEntityByServerId(id);
        if (entity && m_world.all_of<LocalComponent>(*entity) && OwnershipSystem::GetOwnershipEpoch(m_world, *entity) == pending.OwnershipEpoch)
            SendHealth(id, pending.OwnershipEpoch, pending.Delta, false);
    }
    m_smallHealthChanges.clear();
}

void ActorValueService::RunSmallHealthUpdates() noexcept
{
    // Never flush a batch from a different save or previous simulation.
    static std::chrono::steady_clock::time_point lastGuest;
    const auto current = std::chrono::steady_clock::now();
    if (m_transport.IsOnline() && current - lastGuest >= 25ms)
    {
        lastGuest = current;
        const uint64_t tick = m_world.GetTick();
        const auto stamp = Gardner::g_boundary.Capture();
        auto remote = m_world.view<RemoteComponent, FormIdComponent>(entt::exclude<LocalComponent, PlayerComponent>);
        for (auto entity : remote)
        {
            auto& target = remote.get<RemoteComponent>(entity);
            if (!target.Damage.Pending)
                continue;
            const float amount = target.Damage.Drain(target.OwnershipEpoch, tick, stamp);
            if (amount < 0.f)
                SendHealth(target.Id, target.OwnershipEpoch, amount, true);
        }
    }
    static std::chrono::steady_clock::time_point lastSendTimePoint;
    constexpr auto cDelayBetweenUpdates = 250ms;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSendTimePoint < cDelayBetweenUpdates)
        return;

    lastSendTimePoint = now;

    if (m_transport.IsConnected())
        FlushHealth();
}

namespace
{
// Both games roll an ordinary body alike, so the whole of it is compared. A dragon, somebody without a leveled list or with a part in a
// quest can hold other things in each save. Of them only that is common which comes with the death.
bool OrdinaryBody(Actor* apActor, const bool aWhole = true) noexcept
{
    if (!apActor || apActor == PlayerCharacter::Get() || apActor->GetExtension()->IsPlayer() || apActor->IsTemporary() ||
        apActor->IsEssential() || apActor->IsMount() || apActor->GetCommandingActor() || Gardner::GuardMember(apActor->GetFactions()))
        return false;
    if (!aWhole)
        return true;
    if (apActor->IsDragon() || apActor->extraData.Contains(ExtraDataType::AliasInstanceArray) || apActor->extraData.HasQuestObjectAlias())
        return false;
    const auto* pick = apActor->GetLeveledPick();
    return pick && !pick->actorData.IsEssential();
}

// Only an authoritative live-to-dead transition qualifies. The one recheck
// covers a long kill move or unloaded 3D without retriggering native deaths.
void ReviewBodies(World& aWorld, std::chrono::steady_clock::time_point aNow) noexcept
{
    auto review = aWorld.view<DeathReview>();
    if (review.empty())
        return;
    auto* ui = UI::Get();
    for (auto entity : review)
    {
        auto& pending = review.get<DeathReview>(entity);
        const auto elapsed = aNow - pending.Started;
        auto* form = aWorld.try_get<FormIdComponent>(entity);
        // Between two rolls it becomes one of them, whoever has the body by now and however long ago the death was.
        const bool half = form && form->Half.Shut(aNow, Gardner::HalfSwap::By::Death);
        auto* remote = aWorld.try_get<RemoteComponent>(entity);
        auto* owner = aWorld.try_get<LocalComponent>(entity);
        const bool bound = pending.RestoredOwner
            ? owner && owner->Id == pending.Id && owner->OwnershipEpoch == pending.Epoch && owner->IsDead
            : remote && remote->Id == pending.Id && remote->OwnershipEpoch == pending.Epoch;
        if ((!half && (!bound || elapsed > (pending.Additions.Partial ? 60s : 5s))) || !Gardner::g_boundary.Current(pending.Session) || aWorld.all_of<PlayerComponent>(entity))
        {
            if (form && form->Half.Since && form->Half.Who == Gardner::HalfSwap::By::Death) // A roll that is stuck is still being tried.
                spdlog::warn("Loot on {:X} stays between two rolls", form->Id);
            aWorld.remove<DeathReview>(entity);
            continue;
        }
        if (ui && form)
            form->Half.Look(aNow, ui->GetMenuOpen(BSFixedString("ContainerMenu")));
        if (!form || aWorld.all_of<WaitingFor3D>(entity) || !ui || ui->GetMenuOpen(BSFixedString("Loading Menu")) ||
            ui->GetMenuOpen(BSFixedString("Main Menu")) || ui->GetMenuOpen(BSFixedString("ContainerMenu")))
            continue;
        auto* actor = Cast<Actor>(TESForm::GetById(form->Id));
        if (!actor || actor->IsStillLoading() || !actor->GetNiNode() || actor->IsDisabled() || actor->IsDeleted())
            continue;
        const bool ordinary = OrdinaryBody(actor);
        // The owner's game tells the whole of an ordinary body. That is no use for somebody who has a part in a quest only here, because
        // it would lay a second roll beside the first. This player's own kill has brought its own things already, see OnDeathStateChange.
        const bool onlyDeath = pending.Additions.Partial && !half && !pending.RestoredOwner && !pending.Known && OrdinaryBody(actor, false);
        if (!(ordinary || onlyDeath) || (half ? !actor->IsDead() : pending.RestoredOwner ? (actor->GetExtension()->IsRemote() || !actor->IsDead()) :
                                                         !actor->GetExtension()->IsRemoteCorpse()))
        {
            aWorld.remove<DeathReview>(entity);
            continue;
        }
        if (!actor->IsDead())
        {
            if (ordinary && elapsed >= 1250ms && !pending.Retried && !actor->actorState.IsBleedingOut())
            {
                pending.Retried = true;
                actor->Kill(pending.OwnCredit ? PlayerCharacter::Get() : nullptr);
                spdlog::info("Reviewed owner death on {:X} settled {}", actor->formID, actor->IsDead());
            }
            continue;
        }
        if (onlyDeath)
        {
            // Nothing is taken out of it, and what is there already stays the only one of its kind.
            const auto more = Gardner::AbsentStacks(actor->GetInventory(), pending.Additions);
            if (!more.Entries.empty() && DiscoveryService::UsesDefaultModlist())
            {
                const auto placed = std::count_if(more.Entries.begin(), more.Entries.end(), [&](const auto& acItem) { return actor->AddOrRemoveItem(acItem); });
                spdlog::info("Fresh body {:X} got {} of {} stacks that came with the death", actor->formID, placed, more.Entries.size());
            }
            aWorld.remove<DeathReview>(entity);
            continue;
        }
        if ((half || (!pending.Additions.Entries.empty() && !pending.Additions.Partial)) && DiscoveryService::UsesDefaultModlist())
        {
            // The new owner's game rolled again for a kill of this player. With both rolls in it, each player would find
            // different loot in one body, and both could take theirs. Until this moment the own roll stays, because the
            // other one may never come. Weapons, armor and arrows can be the enemy's own or shot by this player.
            const auto current = Gardner::CommonStacks(actor->GetInventory());
            auto wanted = current;
            if (pending.Known)
                for (auto item : Gardner::FreshDeathItems(*pending.Known, current).Entries)
                {
                    const auto* pForm = TESForm::GetById(aWorld.GetModSystem().GetGameId(item.BaseId));
                    if (!pForm || pForm->formType == FormType::Weapon || pForm->formType == FormType::Armor || pForm->formType == FormType::Ammo)
                        continue;
                    item.Count = -item.Count;
                    wanted.AddOrRemoveEntry(item);
                }
            for (const auto& item : Gardner::FreshDeathItems(wanted, pending.Additions).Entries)
                wanted.AddOrRemoveEntry(item);
            // One of the two rolls lies there as a whole. If the game refuses a part, the old one stays, and the next look tries again.
            // If it refuses the way back too, nobody opens the body until then, see InventoryService::MayOpen.
            const auto plan = Gardner::GeneratedLootPlan(current, wanted, true);
            const size_t missing = plan ? plan->size() : 0;
            const auto nothing = half && !Gardner::MatchingContents(current, wanted, true) ? Gardner::Swap::Kept : Gardner::Swap::Done;
            const auto result = !plan ? nothing : Gardner::ChangeTogether(*plan, true, [&] { return actor->GetInventory(); },
                                                                                 [&](const auto& acChange) { return actor->AddOrRemoveItem(acChange); });
            form->Half.Note(result, aNow, Gardner::HalfSwap::By::Death);
            spdlog::info("Fresh body {:X} placed {} of {} missing stacks{}", actor->formID, result == Gardner::Swap::Done ? missing : 0, missing,
                         form->Half.Since ? ", stuck between two rolls" : "");
            if (result != Gardner::Swap::Done)
                continue;
        }
        aWorld.remove<DeathReview>(entity);
    }
}
}

void ActorValueService::RunDeathStateUpdates() noexcept
{
    static std::chrono::steady_clock::time_point lastSendTimePoint;
    constexpr auto cDelayBetweenUpdates = 250ms;

    // Everything here can wait, except for a death. Until the others hear of it, they go on fighting somebody who is dead already.
    const auto now = std::chrono::steady_clock::now();
    const bool all = now - lastSendTimePoint >= cDelayBetweenUpdates;
    if (all)
    {
        lastSendTimePoint = now;
        ReviewBodies(m_world, now);
    }
    const uint64_t tick = m_world.GetTick();
    bool flushed = false;

    auto localView = m_world.view<FormIdComponent, LocalComponent>();

    for (auto entity : localView)
    {
        auto& localComponent = localView.get<LocalComponent>(entity);
        if (!all && localComponent.IsDead)
            continue;
        const auto& formIdComponent = localView.get<FormIdComponent>(entity);
        Actor* const pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
        if (!pActor)
            continue;

        const bool isDead = pActor->IsDead();
        // One frame later the game is through with the death, and whatever comes with it lies in the body.
        const bool fell = std::exchange(localComponent.Falls, isDead && !localComponent.IsDead);
        if (!all && !isDead)
            continue;
        if (isDead)
            localComponent.Pulse = {};
        if (!isDead && !localComponent.IsDead && !pActor->GetExtension()->IsPlayer() &&
            !pActor->GetExtension()->IsRemote() && m_transport.IsOnline() && !pActor->IsDisabled() &&
            !pActor->IsDeleted() && !pActor->IsStillLoading() && pActor->parentCell && pActor->GetNiNode())
        {
            const bool down = pActor->actorState.IsBleedingOut();
            const bool transition = localComponent.Pulse.WasDown != down;
            if (localComponent.Pulse.Due(tick, down, pActor->IsEssential()))
            {
                const float health = pActor->GetActorValue(ActorValueInfo::kHealth);
                const auto state = Gardner::ValidCondition(down ? Gardner::NpcCondition::Down : Gardner::NpcCondition::Standing, health);
                if (state != Gardner::NpcCondition::Unknown)
                {
                    if (!flushed)
                    {
                        FlushHealth();
                        flushed = true;
                    }
                    SendMaxima(entity, pActor);
                    RequestActorValueChanges report;
                    report.Id = localComponent.Id;
                    report.OwnershipEpoch = localComponent.OwnershipEpoch;
                    report.LastHealthSequence = localComponent.LastHealthSequence;
                    report.Condition = state;
                    report.Values[Gardner::kHealth] = health;
                    if (m_transport.Send(report) && transition)
                        spdlog::info("Owner posture {:X} down {} epoch {}", pActor->formID, down, report.OwnershipEpoch);
                }
            }
        }
        if (isDead || !localComponent.IsDead)
        {
            localComponent.RevivalCheck = {};
            localComponent.TemporaryCheck = {};
        }
        if (isDead != localComponent.IsDead)
        {
            // What has come into the body with the death is told on its own in the next update. The list below holds it as well, and
            // the server would refuse the second one.
            if (isDead && (!fell || Gardner::g_movingItems.Busy(pActor->formID)))
                continue;
            if (!isDead && !pActor->GetExtension()->IsPlayer() && pActor->IsTemporary() &&
                !pActor->IsEssential() && !pActor->IsMount() && !pActor->IsDragon() && !pActor->GetCommandingActor())
            {
                const bool ready = !pActor->IsDeleted() && !pActor->IsDisabled() && !pActor->IsStillLoading() &&
                                   pActor->parentCell && pActor->parentCell->IsAttached() && pActor->GetNiNode() &&
                                   !pActor->actorState.IsBleedingOut();
                if (!localComponent.TemporaryCheck.Confirm(tick, ready, ready ? pActor->GetActorValue(ActorValueInfo::kHealth) : 0.f))
                    continue;
                spdlog::info("Stable temporary revival {:X} epoch {}", pActor->formID, localComponent.OwnershipEpoch);
            }
            if (!isDead && !pActor->GetExtension()->IsPlayer() && OrdinaryBody(pActor))
            {
                const bool ready = !pActor->IsDeleted() && !pActor->IsStillLoading() && !pActor->IsDisabled() &&
                                   pActor->parentCell && pActor->GetNiNode() && !pActor->actorState.IsBleedingOut();
                if (!localComponent.RevivalCheck.Confirm(ready, ready ? pActor->GetActorValue(ActorValueInfo::kHealth) : 0.f))
                    continue;
            }

            spdlog::info("Sending death state {} for local actor {:X}, server id: {:X}", isDead, pActor->formID, localComponent.Id);

            // The last wounds say who has earned the kill.
            FlushHealth();
            RequestDeathStateChange requestChange;
            requestChange.Id = localComponent.Id;
            requestChange.OwnershipEpoch = localComponent.OwnershipEpoch;
            requestChange.IsDead = isDead;
            if (!isDead)
            {
                const auto* pMaster = pActor->GetCommandingActor();
                requestChange.Raised = pMaster ? pMaster->formID == 0x14 : m_world.GetMagicService().HasRaised(pActor->formID);
            }
            if (isDead && DiscoveryService::UsesDefaultModlist())
                requestChange.DeathItems = OrdinaryBody(pActor) ? Gardner::FreshDeathItems({}, Gardner::CommonStacks(pActor->GetInventory())) :
                                                                  Gardner::StillThere(Gardner::g_ownDeaths.Of(pActor->formID), pActor->GetInventory());

            if (m_transport.Send(requestChange))
            {
                localComponent.IsDead = isDead;
                localComponent.Body = {};
                if (isDead && !pActor->GetExtension()->IsPlayer())
                    localComponent.Body.Fall(tick);
                if (!isDead && !pActor->GetExtension()->IsPlayer())
                {
                    localComponent.Pulse.Impact(tick);
                    localComponent.ConfirmHealth = true;
                }
            }
        }
    }
}

void ActorValueService::RunActorValuesUpdates() noexcept
{
    static std::chrono::steady_clock::time_point lastSendTimePoint;
    constexpr auto cDelayBetweenUpdates = 1000ms;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSendTimePoint < cDelayBetweenUpdates)
        return;

    lastSendTimePoint = now;

    BroadcastActorValues();
}

void ActorValueService::OnHealthChangeBroadcast(const NotifyHealthChangeBroadcast& acMessage) const noexcept
{
    if (!Gardner::ValidDelta(acMessage.DeltaHealth, false) || !acMessage.Sequence)
        return;
    auto entity = OwnershipSystem::AcceptOwnerUpdate(m_world, acMessage.Id, acMessage.OwnershipEpoch);
    if (!entity)
        entity = OwnershipSystem::AcceptRemoteUpdate(m_world, acMessage.Id, acMessage.OwnershipEpoch);
    if (!entity)
        return;

    uint64_t* pSequence = nullptr;
    if (auto* pLocal = m_world.try_get<LocalComponent>(*entity))
        pSequence = &pLocal->LastHealthSequence;
    else if (auto* pRemote = m_world.try_get<RemoteComponent>(*entity))
        pSequence = &pRemote->LastHealthSequence;

    if (!pSequence || acMessage.Sequence <= *pSequence)
        return;
    *pSequence = acMessage.Sequence;

    Actor* pActor = Utils::GetByServerId<Actor>(acMessage.Id);
    if (!pActor)
    {
        spdlog::error("{}: could not find actor server id {:X}", __FUNCTION__, acMessage.Id);
        // The server has counted this blow and nobody took it. The true health is told as soon as they are here again.
        if (auto* pOwner = m_world.try_get<LocalComponent>(*entity))
            pOwner->ConfirmHealth = true;
        return;
    }

    if (acMessage.DirectPlayerHit && acMessage.DeltaHealth < 0.f)
    {
        m_world.GetCharacterService().RecordMountImpact(pActor->formID, 0);
        m_world.GetCharacterService().EndGuardRecovery(acMessage.AttackerPlayerId);
        if (auto* pOwner = m_world.try_get<LocalComponent>(*entity))
        {
            pOwner->ConfirmHealth = true;
            pOwner->Pulse.Impact(m_world.GetTick());
        }
    }
    // Nobody can hurt them in this save. The next report gives the striker their true health back.
    if (acMessage.DirectPlayerHit && m_world.all_of<LocalComponent>(*entity) && pActor->IsUntouchable())
        return;
    const float before = pActor->GetActorValue(ActorValueInfo::kHealth);
    const float cap = pActor->GetActorPermanentValue(ActorValueInfo::kHealth) + pActor->healthModifiers.temporaryModifier;
    const float newHealth = Gardner::HealthAfter(before, pActor->FromOwner(ActorValueInfo::kHealth, acMessage.DeltaHealth), cap);
    // Observers wait for an explicit owner-confirmed death, including during the essential bleedout window.
    if (!std::isfinite(newHealth) || pActor->IsDead() || pActor->GetExtension()->IsRemoteCorpse() ||
        (m_world.all_of<RemoteComponent>(*entity) && !pActor->GetExtension()->IsPlayer() && pActor->actorState.IsBleedingOut()) ||
        !Gardner::MayApplyHealth(m_world.all_of<LocalComponent>(*entity), newHealth))
        return;
    if (newHealth <= 0.f && acMessage.DirectPlayerHit && acMessage.AttackerPlayerId != m_transport.GetLocalPlayerId() &&
        m_world.all_of<LocalComponent>(*entity) && !pActor->GetExtension()->IsPlayer() && m_world.GetStoryService().Survives(*entity, pActor))
        return;
    pActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, newHealth);

    const float health = pActor->GetActorValue(ActorValueInfo::kHealth);
    if (m_world.all_of<LocalComponent>(*entity) && !pActor->IsDead() && health <= 0.f)
    {
        ActorExtension* pExtension = pActor->GetExtension();
        const bool down = pActor->actorState.IsBleedingOut();
        // Players should never be killed. A guest's own final blow also finishes an ordinary kneeling enemy.
        if (!pExtension->IsPlayer() && !pActor->IsEssential() &&
            (!down || (acMessage.DirectPlayerHit && !Gardner::PlayerFollower(pActor->GetFactions()))))
        {
            const uint32_t striker = acMessage.DirectPlayerHit ? acMessage.AttackerPlayerId : 0;
            m_world.GetStoryService().Disown(*entity, pActor, striker);
            pActor->Kill(m_world.GetStoryService().Killer(*entity, pActor, striker));
        }
    }

    if (acMessage.DirectPlayerHit && m_world.all_of<LocalComponent>(*entity))
    {
        if (std::isfinite(health) && health < before && !pActor->GetExtension()->IsPlayer())
        {
            const auto& party = m_world.GetPartyService();
            const auto& members = party.GetPartyMembers();
            if (party.IsInParty() && std::find(members.begin(), members.end(), acMessage.AttackerPlayerId) != members.end())
            {
                auto& local = m_world.get<LocalComponent>(*entity);
                if (health > 0.f && !pActor->IsDead() && !pActor->actorState.IsBleedingOut())
                {
                    local.Fight.Hit(acMessage.AttackerPlayerId, m_world.GetTick(), party.GetMembershipId(), before - health);
                    const auto& characters = m_world.GetCharacterService();
                    characters.Wake(pActor, characters.ResolveRemotePlayer(acMessage.AttackerPlayerId));
                }
                else if (!pActor->IsEssential() && !local.Review.At)
                    local.Review = {acMessage.AttackerPlayerId, party.GetMembershipId(), m_world.GetTick()};
            }
            spdlog::info("Confirmed guest impact on {:X} sequence {} health {:.1f} to {:.1f}", pActor->formID, acMessage.Sequence, before, health);
        }
    }
}

// Somebody who is on the way here has no body yet. It gets what the owner says until then.
static ActorValues* ForLater(World& aWorld, const std::optional<entt::entity>& acEntity) noexcept
{
    auto* pPending = acEntity && !aWorld.all_of<FormIdComponent>(*acEntity) ? aWorld.try_get<WaitingFor3D>(*acEntity) : nullptr;
    return pPending && !pPending->SpawnRequest.IsPlayer && !pPending->SpawnRequest.IsDead ? &pPending->SpawnRequest.InitialActorValues : nullptr;
}

void ActorValueService::OnActorValueChanges(const NotifyActorValueChanges& acMessage) const noexcept
{
    if (!acMessage.ValuesDecoded || !Gardner::ActorValuePolicy::Valid(acMessage.Values))
        return;
    const auto entity = OwnershipSystem::AcceptRemoteUpdate(m_world, acMessage.Id, acMessage.OwnershipEpoch);
    if (auto* pLater = ForLater(m_world, entity))
        for (const auto& [key, value] : acMessage.Values)
            if (!Gardner::LocalDisposition(key) && key != ActorValueInfo::kDragonSouls && std::isfinite(value) && (key != ActorValueInfo::kHealth || value > 0.f))
                pLater->ActorValuesList[key] = value;
    const auto* pFormIdComponent = entity ? m_world.try_get<FormIdComponent>(*entity) : nullptr;
    if (!pFormIdComponent)
        return;

    Actor* const pActor = Cast<Actor>(TESForm::GetById(pFormIdComponent->Id));

    if (!pActor)
        return;

    for (const auto& [key, value] : acMessage.Values)
    {
        // Syncing dragon souls triggers "Dragon soul collected" event
        if (Gardner::LocalDisposition(key) || key == ActorValueInfo::kDragonSouls || !std::isfinite(value))
            continue;
        // Everything else would stay in the save, for example how slow a spell makes somebody. The spell itself arrives as an
        // effect, and that one ends.
        if (!Gardner::Vital(key) && !pActor->GetExtension()->IsReplica())
            continue;
        if (key == ActorValueInfo::kHealth)
        {
            // Only the active owner's verified positive readings can release
            // a downed replica. Never send it through the player respawn path.
            auto* extension = pActor->GetExtension();
            if (!extension || extension->IsPlayer() || !extension->IsRemote() || extension->IsRemoteCorpse() ||
                pActor->IsDead() || pActor->IsDeleted() || pActor->IsDisabled())
                continue;
            auto& remote = m_world.get<RemoteComponent>(*entity);
            const uint64_t tick = m_world.GetTick();
            const bool down = pActor->actorState.IsBleedingOut();
            const bool held = remote.Posture.Holding(acMessage.OwnershipEpoch, tick);
            const bool confirmed = remote.Posture.Confirmed && remote.Posture.Epoch == acMessage.OwnershipEpoch;
            if (acMessage.Condition != Gardner::NpcCondition::Unknown || value <= 0.f)
            {
                const bool ready = remote.Posture.Observe(acMessage.OwnershipEpoch, tick, acMessage.Condition, value, down);
                if (!held && acMessage.Condition == Gardner::NpcCondition::Down)
                    spdlog::info("Observer held posture {:X} epoch {}", pActor->formID, acMessage.OwnershipEpoch);
                if (ready && !confirmed && (held || down))
                    spdlog::info("Owner standing confirmed {:X} localDown {} epoch {}", pActor->formID, down, acMessage.OwnershipEpoch);
            }
            if (value <= 0.f || remote.Posture.Holding(acMessage.OwnershipEpoch, tick))
                continue;
            if (auto* pPending = m_world.try_get<WaitingFor3D>(*entity))
            {
                if (!pPending->SpawnRequest.IsDead && !down)
                    pPending->SpawnRequest.InitialActorValues.ActorValuesList[key] = value;
                continue;
            }
            if (pActor->IsStillLoading() || !pActor->parentCell || !pActor->GetNiNode())
                continue;
            const float before = pActor->GetActorValue(key);
            float target = pActor->FromOwner(key, value);
            if (down)
            {
                // One confirmation since this fall is enough. Later readings of the same owner may carry no posture.
                if (acMessage.Condition == Gardner::NpcCondition::Down || !remote.Posture.Confirmed ||
                    !remote.Posture.BodyDown || remote.Posture.Epoch != acMessage.OwnershipEpoch)
                    continue;
                const float cap = pActor->GetActorPermanentValue(key) + pActor->healthModifiers.temporaryModifier;
                target = std::min(target, cap);
                if (!std::isfinite(cap) || cap <= 0.f || before >= target)
                    continue;
            }
            if (std::isfinite(before) && std::abs(target - before) > 0.05f)
            {
                pActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, key, target);
                if (!down && before <= 1.f && target > 1.f)
                    spdlog::info("Corrected living replica {:X} from low health epoch {}", pActor->formID, acMessage.OwnershipEpoch);
            }
            continue;
        }

        spdlog::debug("Actor value update, server ID: {:X}, key: {}, value: {}", acMessage.Id, key, value);

        if (key == ActorValueInfo::kStamina || key == ActorValueInfo::kMagicka)
        {
            pActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, key, pActor->FromOwner(key, value));
            continue;
        }
        pActor->SetActorValue(key, value);
    }
}

void ActorValueService::OnActorMaxValueChanges(const NotifyActorMaxValueChanges& acMessage) const noexcept
{
    if (!acMessage.ValuesDecoded || !Gardner::ActorValuePolicy::Valid(acMessage.Values))
        return;
    const auto entity = OwnershipSystem::AcceptRemoteUpdate(m_world, acMessage.Id, acMessage.OwnershipEpoch);
    if (auto* pLater = ForLater(m_world, entity))
        for (const auto& [key, value] : acMessage.Values)
            if (!Gardner::LocalDisposition(key) && key != ActorValueInfo::kDragonSouls && std::isfinite(value))
                pLater->ActorMaxValuesList[key] = value;
    const auto* pFormIdComponent = entity ? m_world.try_get<FormIdComponent>(*entity) : nullptr;
    if (!pFormIdComponent)
        return;

    Actor* pActor = Cast<Actor>(TESForm::GetById(pFormIdComponent->Id));

    if (!pActor)
        return;

    for (const auto& [key, value] : acMessage.Values)
    {
        if (Gardner::LocalDisposition(key) || key == ActorValueInfo::kDragonSouls || !std::isfinite(value))
            continue;

        spdlog::debug("Actor max value update, server ID: {:X}, key: {}, value: {}", acMessage.Id, key, value);

        pActor->SetOwnersMost(key, value);
    }
}

void ActorValueService::OnDeathStateChange(const NotifyDeathStateChange& acMessage) const noexcept
{
    const auto entity = OwnershipSystem::AcceptRemoteUpdate(m_world, acMessage.Id, acMessage.OwnershipEpoch);
    if (entity)
    {
        const auto* pForm = m_world.try_get<FormIdComponent>(*entity);
        auto* pOwn = pForm ? Cast<Actor>(TESForm::GetById(pForm->Id)) : nullptr;
        if (m_world.GetCharacterService().LeaveBody(*entity, pOwn, acMessage.IsDead, acMessage.Raised, acMessage.RaiserPlayerId))
            return;
        if (pForm && m_world.GetStoryService().PartWays(*entity, pOwn, acMessage.IsDead, acMessage.KillerPlayerId))
            return;
        m_world.remove<DeathReview>(*entity);
        auto& replica = m_world.get<RemoteComponent>(*entity);
        replica.Damage = {};
        replica.Posture = {};
        const bool ownKill = std::exchange(replica.KilledAt, 0) != 0;
        if (acMessage.IsDead && !m_world.all_of<PlayerComponent>(*entity))
        {
            auto& review = m_world.emplace<DeathReview>(*entity, DeathReview{Gardner::g_boundary.Capture(), acMessage.Id,
                acMessage.OwnershipEpoch, std::chrono::steady_clock::now(), acMessage.DeathItems});
            if (ownKill)
                review.Known = std::move(replica.KnownBody);
            // A body this player has already looted is not filled a second time.
            if (const auto* pBody = m_world.try_get<FormIdComponent>(*entity); ownKill && pBody && pBody->Touched)
                review.Additions = {};
        }
        if (auto* pPending = m_world.try_get<WaitingFor3D>(*entity); pPending && !pPending->SpawnRequest.IsPlayer)
        {
            // The final setup pass runs after this message and must not undo the newer owner decision.
            auto& pending = pPending->SpawnRequest;
            pending.OwnershipEpoch = acMessage.OwnershipEpoch;
            pending.IsDead = acMessage.IsDead;
            if (acMessage.IsDead)
                pending.InitialActorValues.ActorValuesList[Gardner::kHealth] = 0.f;
        }
    }
    const auto* pFormIdComponent = entity ? m_world.try_get<FormIdComponent>(*entity) : nullptr;
    if (!pFormIdComponent)
    {
        const auto cEntity = Utils::FindEntityByServerId(acMessage.Id);
        spdlog::info(
            "Dropped death state {} for server id {:X} at epoch {}, entity found: {}, has form id: {}, waiting for 3D: {}", acMessage.IsDead, acMessage.Id, acMessage.OwnershipEpoch,
            cEntity.has_value(), cEntity && m_world.all_of<FormIdComponent>(*cEntity), cEntity && m_world.all_of<WaitingFor3D>(*cEntity));
        // Whoever a partner has raised is no double any more.
        if (!cEntity && acMessage.Raised && !acMessage.IsDead)
            m_world.GetCharacterService().ShowAgain(acMessage.Id);
        return;
    }

    Actor* pActor = Cast<Actor>(TESForm::GetById(pFormIdComponent->Id));

    if (!pActor)
        return;

    ActorExtension* pExtension = pActor->GetExtension();
    // Players should never be killed
    if (pExtension->IsPlayer())
        return;

    pExtension->SetRemoteCorpse(acMessage.IsDead);
    if (pActor->IsDead() != acMessage.IsDead)
    {
        spdlog::info("Applying death state {} to remote actor {:X}, server id: {:X}", acMessage.IsDead, pActor->formID, acMessage.Id);
        auto* pKiller = acMessage.IsDead ? m_world.GetStoryService().Killer(*entity, pActor, acMessage.KillerPlayerId) : nullptr;
        if (auto* pReview = m_world.try_get<DeathReview>(*entity))
            pReview->OwnCredit = pKiller != nullptr;
        if (acMessage.IsDead)
            m_world.GetStoryService().Disown(*entity, pActor, acMessage.KillerPlayerId);
        acMessage.IsDead ? pActor->Kill(pKiller) : pActor->Respawn();
    }
    if (acMessage.IsDead)
        spdlog::info("Owner death on {:X} settled {} ready {}", pActor->formID, pActor->IsDead(), pActor->GetNiNode() != nullptr);
}
