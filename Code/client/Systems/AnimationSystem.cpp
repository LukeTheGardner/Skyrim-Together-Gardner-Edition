#include <TiltedOnlinePCH.h>

#include <Systems/AnimationSystem.h>
#include <Systems/OwnershipSystem.h>
#include <Systems/ModSystem.h>

#include <Games/Animation/TESActionData.h>
#include <Games/Animation/ActorMediator.h>

#include <Games/References.h>
#include <Games/ActorExtension.h>

#include <Forms/BGSAction.h>
#include <AI/AIProcess.h>
#include <Misc/MiddleProcess.h>

#include <Messages/RequestActionEvents.h>
#include <Structs/Movement.h>

#include <Components.h>
#include <Gardner/Furniture.h>
#include <Gardner/Moves.h>
#include <Gardner/PartyDrop.h>
#include <Gardner/Realm.h>
#include <World.h>

#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>

void AnimationSystem::EncodeTarget(World& aWorld, ActionEvent& aAction) noexcept
{
    const uint32_t local = aAction.TargetId;
    aAction.TargetId = aAction.TargetMod = 0;
    if (!local)
        return;
    if (const auto actor = OwnershipSystem::FindUniqueActor(aWorld, local))
    {
        aAction.TargetMod = ActionEvent::NetworkActor;
        aAction.TargetId = actor->ServerId;
        return;
    }
    // Never interpret the sender's player (0x14) or temporary reference as
    // the same actor on another computer, even during an ownership handoff.
    auto* pTarget = Cast<TESObjectREFR>(TESForm::GetById(local));
    if (!pTarget || local == 0x14 || pTarget->formType == Actor::Type || pTarget->IsTemporary())
        return;
    if (!aWorld.GetModSystem().GetServerModId(local, aAction.TargetMod, aAction.TargetId))
        aAction.TargetId = aAction.TargetMod = 0;
}

// Somebody of another party swings at an enemy this game does not show. The engine would land the blow on whoever stands
// there in this world, and a struck shopkeeper draws a weapon. A partner can't see those whom only this game knows either, and
// the partner's guards can't see this save's guards of the other side.
static bool SomebodyInReach(World& aWorld, Actor* apActor) noexcept
{
    const auto* pExtension = apActor->GetExtension();
    const bool outsider = pExtension->IsOutsider();
    const auto view = aWorld.view<FormIdComponent>(entt::exclude<ObjectComponent>);
    return std::any_of(view.begin(), view.end(), [&](const entt::entity aEntity)
    {
        const auto& form = view.get<FormIdComponent>(aEntity);
        auto* pOther = Cast<Actor>(TESForm::GetById(form.Id));
        return pOther && !pOther->GetExtension()->IsPlayer() && !pOther->GetExtension()->IsOutsider() && !pOther->IsDeleted() && !pOther->IsDisabled() &&
               (outsider || pExtension->KeepsApart(*pOther->GetExtension()) ||
                (pExtension->IsPlayer() && pOther->GetExtension()->IsPrivate() && !Gardner::Fights(form.Want.Kind))) &&
               pOther->GetNiNode() && Gardner::WithinReach(pOther->position, apActor->position, 450.f) && !pOther->IsDead();
    });
}

void AnimationSystem::Update(World& aWorld, Actor* apActor, RemoteAnimationComponent& aAnimationComponent, const uint64_t aTick) noexcept
{
    auto& actions = aAnimationComponent.TimePoints;
    if (apActor->GetExtension()->IsRemoteCorpse())
    {
        actions.clear();
        aAnimationComponent.ReplayCount = 0;
        aAnimationComponent.ResetAnimationGraphForReplay = false;
        return;
    }

    // A chain with only an exit has no actions to pop, but still needs a reset.
    if (aAnimationComponent.ResetAnimationGraphForReplay)
    {
        if (!apActor->animationGraphHolder.IsReady())
            return;
        // A body that still sleeps would only look as if it stood there. If the owner's one is up, it leaves its furniture first.
        if (!aAnimationComponent.Lair.Sleeps)
        {
            apActor->animationGraphHolder.RevertAnimationGraphManager();
            // The graph starts over with the weapon put away.
            apActor->actorState.flags2 &= ~(7u << 5);
            aAnimationComponent.Legs = {};
        }
        aAnimationComponent.ResetAnimationGraphForReplay = false;
        return;
    }
    if (!aAnimationComponent.ReplayCount && !actions.empty() && actions.front().Tick + Gardner::kLateMove < aTick)
        Gardner::Shorten(actions, 0, aTick - Gardner::kLateMove);
    const auto it = std::begin(actions);
    if (it != std::end(actions) && it->Tick <= aTick)
    {
        // Check if animation graph is ready before attempting to play animations
        if (!apActor->animationGraphHolder.IsReady())
        {
            // Animation graph not ready, keep the action in queue and try again later
            return;
        }
        const auto& first = *it;
        if (aAnimationComponent.ReplayCount && first.ActionId == 0 && first.IdleId == 0 &&
            Gardner::StationEntry(first.EventName) && first.EventName.ends_with("Instant"))
        {
            // A reconstructed station has no action object or native target. Keep
            // local actor flags and let the animation graph take the known event.
            BSFixedString event(first.EventName.c_str());
            apActor->SendAnimationEvent(&event);
            apActor->LoadAnimationVariables(first.Variables);
            aAnimationComponent.LastRanAction = first;
            --aAnimationComponent.ReplayCount;
            actions.pop_front();
            return;
        }

        const auto actionId = first.ActionId;
        const auto targetId = first.TargetId;
        if (aAnimationComponent.Lair.Ignores(actionId, first.State1, first.EventName, aWorld.GetTick()))
        {
            if (aAnimationComponent.ReplayCount > 0)
                aAnimationComponent.ReplayCount--;
            actions.pop_front();
            return;
        }

        // A blow of the partner's guard counts if it can be meant for this player or for somebody whom the guard fights here.
        const auto* pPlayer = PlayerCharacter::Get();
        const bool astray = apActor->GetExtension()->IsTheirSoldier() && !apActor->IsInCombat() && pPlayer &&
                            !Gardner::WithinReach(pPlayer->position, apActor->position, 450.f);
        if ((astray || apActor->GetExtension()->IsOutsider() || apActor->GetExtension()->IsRemotePlayer()) &&
            Gardner::Swing(actionId, first.EventName) && SomebodyInReach(aWorld, apActor))
        {
            if (aAnimationComponent.ReplayCount > 0)
                aAnimationComponent.ReplayCount--;
            actions.pop_front();
            return;
        }

        const auto pAction = Cast<BGSAction>(TESForm::GetById(actionId));
        TESObjectREFR* pTarget = nullptr;
        if (first.TargetMod == ActionEvent::NetworkActor)
            pTarget = Utils::GetByServerId<Actor>(targetId);
        else if (targetId)
        {
            const uint32_t local = aWorld.GetModSystem().GetGameId(first.TargetMod, targetId);
            auto* pObject = local ? Cast<TESObjectREFR>(TESForm::GetById(local)) : nullptr;
            if (pObject && pObject->formType != Actor::Type && !pObject->IsTemporary())
                pTarget = pObject;
        }

        // Never turn a corpse back into a living actor with a queued attack,
        // or put a living player into bleedout with somebody else's animation.
        constexpr uint32_t life = 0x1E00000;
        apActor->actorState.flags1 = (first.State1 & ~life) | (apActor->actorState.flags1 & life);
        apActor->actorState.flags2 = apActor->GetExtension()->FollowStance(apActor->actorState.flags2, first.State2);

        apActor->LoadAnimationVariables(first.Variables);

        aAnimationComponent.LastRanAction = first;

        // Play the animation
        TESActionData actionData(first.Type & 0x3, apActor, pAction, pTarget);
        actionData.eventName = BSFixedString(first.EventName.c_str());
        actionData.idleForm = Cast<TESIdleForm>(TESForm::GetById(first.IdleId));
        actionData.someFlag = ((first.Type & 0x4) != 0) ? 1 : 0;

        if (ActorMediator::Get()->ForceAction(&actionData))
        {
            apActor->GetExtension()->PlayedMove(actionId, first.EventName.c_str());
            aAnimationComponent.Legs.Played(first.EventName);
            if (Gardner::Lair::GetsUp(actionId, first.State1, first.EventName))
                aAnimationComponent.Lair.Sleeps = false;
            // A blow of a partner's player is told by itself, see ActorValueService.
            if (!aAnimationComponent.ReplayCount && Gardner::Swing(actionId, first.EventName) && !apActor->GetExtension()->IsPlayer() &&
                !apActor->GetExtension()->IsOutsider())
                aWorld.GetCharacterService().WakeStruck(apActor);
        }
        else
            ++aAnimationComponent.Refused;

        if (aAnimationComponent.ReplayCount > 0)
            aAnimationComponent.ReplayCount--;

        actions.pop_front();
    }
}

void AnimationSystem::StartWalking(Actor* apActor, RemoteAnimationComponent& aAnimationComponent, InterpolationComponent& aInterpolationComponent, const uint64_t aNow) noexcept
{
    auto& legs = aAnimationComponent.Legs;
    auto& halt = aInterpolationComponent.Halt;
    if (std::exchange(halt.Started, false))
        legs.Played("moveStart");
    if (halt.Halted)
    {
        legs = {};
        return;
    }
    const auto& poses = aInterpolationComponent.TimePoints;
    if (aAnimationComponent.ReplayCount || aAnimationComponent.ResetAnimationGraphForReplay || poses.size() < 2 ||
        apActor->IsInCombat() || !apActor->GetNiNode() || !apActor->animationGraphHolder.IsReady())
        return;
    const auto& first = *poses.begin();
    const auto& second = *std::next(poses.begin());
    // Their legs only have to move if they get anywhere. Of an animal or a monster only the way that it covers can be told.
    const float way = glm::distance(first.Position, second.Position);
    const bool walks = second.Variables.GraphKey == Gardner::HumanGraph::m_key ? Gardner::MovingOnFoot(second.Variables) && way > 1.f :
                                                                                  !apActor->IsDragon() && Gardner::CoversGround(way, second.Tick - first.Tick);
    if (!legs.Observe(aNow, walks))
        return;
    spdlog::info("Began the walk of actor {:X}, who was on their way without it", apActor->formID);
    BSFixedString event("moveStart");
    apActor->SendAnimationEvent(&event);
}

void AnimationSystem::Setup(World& aWorld, const entt::entity aEntity) noexcept
{
    auto& legs = aWorld.emplace_or_replace<RemoteAnimationComponent>(aEntity).Legs;
    // Whoever has a body here already may be walking.
    const auto* pForm = aWorld.try_get<FormIdComponent>(aEntity);
    auto* pActor = pForm ? Cast<Actor>(TESForm::GetById(pForm->Id)) : nullptr;
    if (!pActor || !pActor->GetNiNode() || !pActor->animationGraphHolder.IsReady())
        return;
    AnimationVariables own;
    pActor->SaveAnimationVariables(own);
    legs.Go = Gardner::MovingOnFoot(own);
}

void AnimationSystem::Clean(World& aWorld, const entt::entity aEntity) noexcept
{
    if (aWorld.all_of<RemoteAnimationComponent>(aEntity))
        aWorld.remove<RemoteAnimationComponent>(aEntity);
}

void AnimationSystem::AddActionsForReplay(RemoteAnimationComponent& aAnimationComponent,
                                          const ActionReplayChain& acReplay) noexcept
{
    // A replay rebuilds past state, so it is due right away rather than when playback reaches the original ticks
    for (auto action : acReplay.Actions)
    {
        action.Tick = 0;
        aAnimationComponent.TimePoints.push_back(std::move(action));
    }

    aAnimationComponent.ReplayCount = acReplay.Actions.size();
    aAnimationComponent.ResetAnimationGraphForReplay = acReplay.ResetAnimationGraph;
}

void AnimationSystem::AddAction(RemoteAnimationComponent& aAnimationComponent, const std::string& acActionDiff) noexcept
{
    auto itor = std::begin(aAnimationComponent.TimePoints);
    const auto end = std::cend(aAnimationComponent.TimePoints);

    auto& lastProcessedAction = aAnimationComponent.LastProcessedAction;

    TiltedPhoques::ViewBuffer buffer((uint8_t*)acActionDiff.data(), acActionDiff.size());
    Buffer::Reader reader(&buffer);

    lastProcessedAction.ApplyDifferential(reader);

    aAnimationComponent.TimePoints.push_back(lastProcessedAction);
}

void AnimationSystem::SerializeMovement(World& aWorld, Actor* apActor, Movement& aMovement) noexcept
{
    if (const auto pCell = apActor->parentCell)
        aWorld.GetModSystem().GetServerModId(pCell->formID, aMovement.CellId.ModId, aMovement.CellId.BaseId);

    if (const auto pWorldSpace = apActor->GetWorldSpace())
        aWorld.GetModSystem().GetServerModId(pWorldSpace->formID, aMovement.WorldSpaceId.ModId, aMovement.WorldSpaceId.BaseId);

    aMovement.Position = apActor->position;

    aMovement.Rotation.x = apActor->rotation.x;
    aMovement.Rotation.y = apActor->rotation.z;

    apActor->SaveAnimationVariables(aMovement.Variables);

    if (apActor->currentProcess && apActor->currentProcess->middleProcess)
    {
        aMovement.Direction = apActor->currentProcess->middleProcess->direction;
    }
}

void AnimationSystem::SerializeActions(RequestActionEvents& aMessage, LocalComponent& localComponent, LocalAnimationComponent& animationComponent) noexcept
{
    if (animationComponent.Actions.empty())
        return;

    for (auto& action : animationComponent.Actions)
        EncodeTarget(World::Get(), action);
    localComponent.CurrentAction = animationComponent.Actions.back();

    aMessage.OwnershipEpochs[localComponent.Id] = localComponent.OwnershipEpoch;
    aMessage.Actions[localComponent.Id] = std::move(animationComponent.Actions);
    animationComponent.Actions.clear();
}

bool AnimationSystem::Serialize(World& aWorld, const ActionEvent& aActionEvent, const ActionEvent& aLastProcessedAction, std::string* apData)
{
    uint32_t actionBaseId = 0;
    uint32_t actionModId = 0;
    if (!aWorld.GetModSystem().GetServerModId(aActionEvent.ActionId, actionModId, actionBaseId))
        return false;

    uint32_t targetBaseId = 0;
    uint32_t targetModId = 0;
    if (!aWorld.GetModSystem().GetServerModId(aActionEvent.TargetId, targetModId, targetBaseId))
        return false;

    uint8_t scratch[1 << 14];
    TiltedPhoques::ViewBuffer buffer(scratch, std::size(scratch));
    Buffer::Writer writer(&buffer);
    aActionEvent.GenerateDifferential(aLastProcessedAction, writer);

    apData->assign(buffer.GetData(), buffer.GetData() + writer.Size());

    return true;
}
