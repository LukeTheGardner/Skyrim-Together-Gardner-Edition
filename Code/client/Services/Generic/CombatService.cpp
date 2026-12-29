#include <Services/CombatService.h>
#include <Services/CharacterService.h>
#include <Services/TransportService.h>

#include <Events/UpdateEvent.h>
#include <Events/ProjectileLaunchedEvent.h>
#include <Events/HitEvent.h>

#include <Messages/ProjectileLaunchRequest.h>
#include <Messages/NotifyProjectileLaunch.h>

#include <Systems/ModSystem.h>
#include <World.h>

#include <Projectiles/Projectile.h>
#include <Forms/TESObjectWEAP.h>
#include <Forms/TESAmmo.h>
#include <Games/ActorExtension.h>
#include <Gardner/Guard.h>
#include <Forms/TESNPC.h>
#include <Forms/TESRace.h>
#include <Forms/TESFaction.h>
#include <PlayerCharacter.h>
#include <Services/PartyService.h>
#include <Services/PapyrusService.h>
#include <Games/Skyrim/Interface/UI.h>

namespace
{
// An NPC can turn on this save's player because its hold still counts them as an enemy, with or
// without a fine to settle. A partner's crimes are in their own save and cannot be read here.
struct HoldMemory
{
    uint32_t Form{};
    bool Enemy{}, Owed{};
};

HoldMemory ReadHold(const Actor* apActor) noexcept
{
    const auto& vm = World::Get().ctx().at<PapyrusService>();
    const void* getFaction = vm.Get("Actor", "GetCrimeFaction");
    const void* getGold = vm.Get("Faction", "GetCrimeGold");
    const auto* pHold = getFaction ? PapyrusFunction<TESFaction*, Actor>(getFaction)(apActor) : nullptr;
    if (!pHold)
        return {};
    return {pHold->formID, pHold->IsPlayerEnemy(), getGold && PapyrusFunction<int32_t, TESFaction>(getGold)(pHold) > 0};
}
}

CombatService::CombatService(World& aWorld, TransportService& aTransport, entt::dispatcher& aDispatcher)
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&CombatService::OnUpdate>(this);
    m_hitConnection = aDispatcher.sink<HitEvent>().connect<&CombatService::OnHitEvent>(this);
    m_localComponentRemoved = m_world.on_destroy<LocalComponent>().connect<&CombatService::OnLocalComponentRemoved>(this);
    m_projectileLaunchedConnection = aDispatcher.sink<ProjectileLaunchedEvent>().connect<&CombatService::OnProjectileLaunchedEvent>(this);
    m_projectileLaunchConnection = aDispatcher.sink<NotifyProjectileLaunch>().connect<&CombatService::OnNotifyProjectileLaunch>(this);
}

void CombatService::OnUpdate(const UpdateEvent& acEvent) const noexcept
{
    RunTargetUpdates(static_cast<float>(acEvent.Delta));
}

void CombatService::OnLocalComponentRemoved(entt::registry& aRegistry, entt::entity aEntity) const noexcept
{
    m_world.remove<CombatComponent>(aEntity);
}

void CombatService::OnProjectileLaunchedEvent(const ProjectileLaunchedEvent& acEvent) const noexcept
{
    ModSystem& modSystem = m_world.Get().GetModSystem();

    uint32_t shooterFormId = acEvent.ShooterID;
    auto view = m_world.view<FormIdComponent, LocalComponent>();
    const auto shooterEntityIt = std::find_if(std::begin(view), std::end(view), [shooterFormId, view](entt::entity entity) { return view.get<FormIdComponent>(entity).Id == shooterFormId; });

    if (shooterEntityIt == std::end(view))
        return;

    LocalComponent& localComponent = view.get<LocalComponent>(*shooterEntityIt);

    ProjectileLaunchRequest request{};

    request.OriginX = acEvent.Origin.x;
    request.OriginY = acEvent.Origin.y;
    request.OriginZ = acEvent.Origin.z;

    modSystem.GetServerModId(acEvent.ProjectileBaseID, request.ProjectileBaseID);
    modSystem.GetServerModId(acEvent.WeaponID, request.WeaponID);
    modSystem.GetServerModId(acEvent.AmmoID, request.AmmoID);

    request.ShooterID = localComponent.Id;

    request.ZAngle = acEvent.ZAngle;
    request.XAngle = acEvent.XAngle;
    request.YAngle = acEvent.YAngle;

    modSystem.GetServerModId(acEvent.ParentCellID, request.ParentCellID);
    modSystem.GetServerModId(acEvent.SpellID, request.SpellID);

    request.CastingSource = acEvent.CastingSource;

    request.Area = acEvent.Area;
    request.Power = acEvent.Power;
    request.Scale = acEvent.Scale;

    request.AlwaysHit = acEvent.AlwaysHit;
    request.NoDamageOutsideCombat = acEvent.NoDamageOutsideCombat;
    request.AutoAim = acEvent.AutoAim;
    request.DeferInitialization = acEvent.DeferInitialization;
    request.ForceConeOfFire = acEvent.ForceConeOfFire;

    request.UnkBool1 = acEvent.UnkBool1;
    request.UnkBool2 = acEvent.UnkBool2;

    m_transport.Send(request);
}

void CombatService::OnNotifyProjectileLaunch(const NotifyProjectileLaunch& acMessage) const noexcept
{
    ModSystem& modSystem = World::Get().GetModSystem();

    auto remoteView = m_world.view<RemoteComponent, FormIdComponent>();
    const auto remoteIt = std::find_if(std::begin(remoteView), std::end(remoteView), [remoteView, Id = acMessage.ShooterID](auto entity) { return remoteView.get<RemoteComponent>(entity).Id == Id; });

    if (remoteIt == std::end(remoteView))
    {
        spdlog::warn("Shooter with remote id {:X} not found.", acMessage.ShooterID);
        return;
    }

    FormIdComponent formIdComponent = remoteView.get<FormIdComponent>(*remoteIt);

    Projectile::LaunchData launchData{};

    // Projectile::Launch relies on pParentCell being valid.
    // TODO: it's possible that more of these values must have a value, should probably check for that in the game code.
    const uint32_t cParentCellId = modSystem.GetGameId(acMessage.ParentCellID);
    launchData.pParentCell = Cast<TESObjectCELL>(TESForm::GetById(cParentCellId));

    if (!launchData.pParentCell)
    {
        spdlog::warn("Cannot launch projectile, invalid parent cell: {:X}", cParentCellId);
        return;
    }

    launchData.pShooter = Cast<TESObjectREFR>(TESForm::GetById(formIdComponent.Id));

    launchData.Origin.x = acMessage.OriginX;
    launchData.Origin.y = acMessage.OriginY;
    launchData.Origin.z = acMessage.OriginZ;

    const uint32_t cProjectileBaseId = modSystem.GetGameId(acMessage.ProjectileBaseID);
    launchData.pProjectileBase = TESForm::GetById(cProjectileBaseId);

    const uint32_t cFromWeaponId = modSystem.GetGameId(acMessage.WeaponID);
    launchData.pFromWeapon = Cast<TESObjectWEAP>(TESForm::GetById(cFromWeaponId));

    const uint32_t cFromAmmoId = modSystem.GetGameId(acMessage.AmmoID);
    launchData.pFromAmmo = Cast<TESAmmo>(TESForm::GetById(cFromAmmoId));

    launchData.fZAngle = acMessage.ZAngle;
    launchData.fXAngle = acMessage.XAngle;
    launchData.fYAngle = acMessage.YAngle;

    const uint32_t cSpellId = modSystem.GetGameId(acMessage.SpellID);
    launchData.pSpell = Cast<MagicItem>(TESForm::GetById(cSpellId));

    launchData.eCastingSource = (MagicSystem::CastingSource)acMessage.CastingSource;

    launchData.iArea = acMessage.Area;
    launchData.fPower = acMessage.Power;
    launchData.fScale = acMessage.Scale;

    launchData.bAlwaysHit = acMessage.AlwaysHit;
    launchData.bNoDamageOutsideCombat = acMessage.NoDamageOutsideCombat;
    launchData.bAutoAim = acMessage.AutoAim;

    launchData.bForceConeOfFire = acMessage.ForceConeOfFire;

    // always use origin, or it'll recalculate it and it desyncs
    launchData.bUseOrigin = true;

    launchData.bUnkBool1 = acMessage.UnkBool1;
    launchData.bUnkBool2 = acMessage.UnkBool2;

    BSPointerHandle<Projectile> result;

    Projectile::Launch(&result, launchData);
}

void CombatService::OnHitEvent(const HitEvent& acEvent) const noexcept
{
    if (m_transport.IsOnline())
        m_world.GetCharacterService().RecordMountImpact(acEvent.HitteeId, acEvent.HitterId);
}

void CombatService::RunTargetUpdates(const float acDelta) const noexcept
{
    (void)acDelta;
    static std::chrono::steady_clock::time_point last;
    const auto clock = std::chrono::steady_clock::now();
    if (!m_transport.IsOnline() || clock - last < 250ms)
        return;
    last = clock;
    auto* pPlayer = PlayerCharacter::Get();
    auto* pUI = UI::Get();
    if (!pPlayer || !pPlayer->parentCell || pPlayer->IsStillLoading() || !pUI ||
        pUI->GetMenuOpen(BSFixedString("Loading Menu")) || pUI->GetMenuOpen(BSFixedString("Main Menu")))
        return;
    const auto now = m_world.GetTick();
    const auto localId = m_transport.GetLocalPlayerId();
    const auto& party = m_world.GetPartyService();
    const auto& members = party.GetPartyMembers();
    const auto playerFor = [&](uint32_t aId) -> Actor*
    {
        if (aId == localId)
            return pPlayer;
        if (!party.IsInParty() || std::find(members.begin(), members.end(), aId) == members.end())
            return nullptr;
        return m_world.GetCharacterService().ResolveRemotePlayer(aId);
    };

    auto view = m_world.view<LocalComponent, FormIdComponent>(entt::exclude<PlayerComponent>);
    Vector<entt::entity> entities(view.begin(), view.end());
    for (const auto entity : entities)
    {
        if (!m_world.valid(entity) || !m_world.all_of<LocalComponent, FormIdComponent>(entity))
            continue;
        auto& local = m_world.get<LocalComponent>(entity);
        auto& fight = local.Fight;
        auto* pActor = Cast<Actor>(TESForm::GetById(m_world.get<FormIdComponent>(entity).Id));
        if (!pActor || !pActor->race)
            continue;
        // One local observation per new player target, rate-limited per
        // actor. No names or messages. A preceding hit is context, not proof.
        if (!pActor->IsDeleted() && !pActor->IsDisabled() && !pActor->IsStillLoading() &&
            pActor->parentCell && pActor->GetNiNode() && !pActor->GetExtension()->IsPlayer() && !pActor->IsDead())
        {
            auto* target = pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr;
            const auto ref = target && target->GetExtension()->IsPlayer() ? target->formID : 0u;
            if (ref && ref != local.ObservedPlayerTarget && now >= local.NextTargetReport)
            {
                const bool struck = fight.Striker && now >= fight.LastStrike && now - fight.LastStrike <= 4000 &&
                                    playerFor(fight.Striker) == target;
                const auto hold = ReadHold(pActor);
                spdlog::info("Observed pursuit {:X} guest {} recentStrike {} guard {} epoch {} aggression {} hold {:X} enemy {} owed {}",
                             pActor->formID, target != pPlayer, struck, Gardner::GuardMember(pActor->GetFactions()), local.OwnershipEpoch,
                             static_cast<int>(pActor->GetActorValue(ActorValueInfo::kAggression)), hold.Form, hold.Enemy, hold.Owed);
                local.NextTargetReport = now + 1500;
            }
            local.ObservedPlayerTarget = ref;
        }
        if (local.Review.At && (now < local.Review.At || now - local.Review.At >= 1250))
        {
            // Proximity is not proof of a witnessed crime. Only count targets
            // seen by this AI owner. Never change a bystander or a bounty.
            const auto review = local.Review;
            local.Review = {};
            auto* guestActor = playerFor(review.Attacker);
            if (now >= review.At && now - review.At <= 3500 && review.Membership && review.Membership == party.GetMembershipId() &&
                guestActor && pActor->IsDead() && pActor->parentCell && !pActor->IsDeleted() && !pActor->IsStillLoading())
            {
                uint32_t nearby{}, combat{}, guestTarget{}, localTarget{};
                for (auto other : entities)
                {
                    if (entity == other || !m_world.valid(other) || !m_world.all_of<LocalComponent, FormIdComponent>(other))
                        continue;
                    auto* npc = Cast<Actor>(TESForm::GetById(m_world.get<FormIdComponent>(other).Id));
                    if (!npc || npc->parentCell != pActor->parentCell || npc->IsDeleted() || npc->IsDisabled() ||
                        npc->IsStillLoading() || !npc->GetNiNode() || npc->IsDead() || npc->GetExtension()->IsPlayer() ||
                        npc->GetExtension()->IsRemote() || glm::length(glm::vec3(npc->position - pActor->position)) > 1200.f)
                        continue;
                    ++nearby;
                    if (!npc->IsInCombat())
                        continue;
                    ++combat;
                    auto* target = npc->GetCombatTarget();
                    guestTarget += target == guestActor;
                    localTarget += target == pPlayer;
                }
                spdlog::info("Guest death review {:X} nearby {} combat {} guestTarget {} localTarget {}",
                             pActor->formID, nearby, combat, guestTarget, localTarget);
            }
        }
        if (fight.Striker && m_world.GetCharacterService().IsRecovering(fight.Striker, now))
        {
            // A new direct attack cancels this player's protection. No
            // earlier hit may re-open the fight on a replacement avatar.
            fight = {};
            continue;
        }
        const bool giant = pActor->race->formID == 0x131F9;
        const bool checking = fight.Checking(now);
        if (!giant && !fight.Fresh(now) && !checking)
            continue;
        if (local.IsDead || pActor->IsDeleted() || pActor->IsDisabled() || pActor->IsStillLoading() || !pActor->GetNiNode() ||
            pActor->GetExtension()->IsPlayer() || pActor->GetExtension()->IsRemote() || pActor->IsDead() || pActor->IsEssential() ||
            pActor->actorState.IsBleedingOut() || pActor->IsMount() || pActor->IsDragon() || pActor->GetCommandingActor() ||
            !pActor->parentCell || pActor->extraData.Contains(ExtraDataType::AliasInstanceArray) ||
            pActor->extraData.HasQuestObjectAlias() || pActor->GetCurrentScene())
            continue;
        const auto factions = pActor->GetFactions();
        if (Gardner::PlayerFollower(factions))
            continue;
        const bool guard = Gardner::GuardMember(factions);
        const bool patrol = Gardner::PatrolOrTroll(factions);
        const bool guest = fight.Striker != localId && party.IsInParty() && fight.Membership &&
                           fight.Membership == party.GetMembershipId();
        if ((guard && !guest) || (!guest && !giant && !pActor->GetLeveledPick()))
            continue;

        auto* pCurrent = pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr;
        const bool pursuingPlayer = pCurrent && pCurrent->GetExtension()->IsPlayer();
        if (giant && fight.AbandonChase(now, pActor->position.x, pActor->position.y, pursuingPlayer))
        {
            if (now == fight.Retreat)
                spdlog::info("Ended distant giant pursuit on {:X}", pActor->formID);
            pActor->StopCombat();
            continue;
        }
        if ((fight.Membership && !guest) || (!fight.Fresh(now) && !checking) || (pCurrent && !pursuingPlayer))
            continue;
        auto* pAttacker = playerFor(fight.Striker);
        if (!pAttacker || pAttacker->IsDeleted() || pAttacker->IsDisabled() || !pAttacker->parentCell ||
            pAttacker->IsStillLoading() || !pAttacker->GetNiNode() || pAttacker->IsDead() || pAttacker->actorState.IsBleedingOut())
            continue;
        if (pActor->parentCell != pAttacker->parentCell &&
            (!pActor->GetWorldSpace() || pActor->GetWorldSpace() != pAttacker->GetWorldSpace()))
            continue;

        const auto distance = [&](Actor* apTarget) { return glm::length(glm::vec3(pActor->position - apTarget->position)); };
        const float range = distance(pAttacker);
        const bool contact = guest && fight.CloseContact(now, party.GetMembershipId(), range);
        if (checking)
        {
            fight.Expected = 0;
            fight.CheckAt = 0;
            spdlog::info("Guest target review {:X} guard {} acquired {}", pActor->formID, guard, pCurrent == pAttacker);
        }
        if (pCurrent == pAttacker)
        {
            fight.Pending = false;
            continue;
        }
        if (guard && !contact)
            continue;
        // A neutral bystander or an unrelated duel must never be drafted
        // into a fight just because it received a damage packet.
        if (pCurrent && pCurrent != pPlayer)
        {
            bool partyTarget = false;
            for (const auto member : members)
                if (playerFor(member) == pCurrent)
                    partyTarget = true;
            if (!partyTarget)
                continue;
        }
        if (checking && contact && (guard || patrol) && !pCurrent)
        {
            // The first target request need not survive an AI update. Retry
            // once only while this exact recent victim still has no target.
            fight.Pending = false;
            pActor->StartCombat(pAttacker);
            continue;
        }
        if (!fight.Fresh(now))
            continue;
        if ((!pCurrent && !(contact && (guard || patrol))) ||
            (!giant && !guard && !patrol && !pActor->GetLeveledPick()))
        {
            const auto* pHostile = m_world.ctx().at<PapyrusService>().Get("Actor", "IsHostileToActor");
            if (!pHostile || !PapyrusFunction<bool, Actor, Actor*>(pHostile)(pActor, pAttacker))
                continue;
        }
        const bool needsTarget = !pCurrent || pCurrent->IsDead() || pCurrent->actorState.IsBleedingOut();
        if (!fight.PreferStriker(now, range, needsTarget ? 0.f : distance(pCurrent), needsTarget, contact && (guard || patrol)))
            continue;
        if (guest)
            fight.VerifyTarget(now);
        spdlog::info("Responded to nearby striker on actor {:X} idle {}", pActor->formID, !pCurrent);
        if (pCurrent)
            pActor->SetCombatTargetEx(pAttacker);
        else
            pActor->StartCombat(pAttacker);
    }
}
