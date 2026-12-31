#include <TiltedOnlinePCH.h>

#include <Services/BossService.h>
#include <Services/PapyrusService.h>
#include <Services/PartyService.h>
#include <Services/TransportService.h>

#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyBossWound.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/RequestBossWound.h>

#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Forms/TESNPC.h>
#include <Forms/TESQuest.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <World.h>

namespace
{
bool InGame() noexcept
{
    const auto* pPlayer = PlayerCharacter::Get();
    auto* pUI = UI::Get();
    return pPlayer && pPlayer->parentCell && !pPlayer->IsStillLoading() && pUI && !pUI->GetMenuOpen(BSFixedString("Loading Menu")) &&
           !pUI->GetMenuOpen(BSFixedString("Main Menu"));
}

// This save's own boss while the fight with them goes on
Actor* FindBoss(const Gardner::BossFight& acFight) noexcept
{
    auto* pQuest = Cast<TESQuest>(TESForm::GetById(acFight.Quest));
    const auto* pRole = pQuest ? pQuest->GetAliasedRef(acFight.Role) : nullptr;
    auto* pBoss = pRole ? Cast<Actor>(TESForm::GetById(pRole->formID)) : nullptr;
    const bool here = pBoss && !pBoss->IsDead() && !pBoss->IsDeleted() && !pBoss->IsDisabled() && !pBoss->IsStillLoading() && pBoss->GetNiNode();
    return here && !pBoss->GetExtension()->IsRemote() && pBoss->IsInCombat() ? pBoss : nullptr;
}

float MostHealth(Actor* apBoss) noexcept
{
    const float most = apBoss->GetActorPermanentValue(ActorValueInfo::kHealth) + apBoss->healthModifiers.temporaryModifier;
    return std::isfinite(most) && most > 1.f ? most : 0.f;
}

// In some steps the quest's script lets nobody touch the boss. Miraak's even waits until their health is full again.
bool CanBeHurt(World& aWorld, Actor* apBoss) noexcept
{
    const auto& papyrus = aWorld.ctx().at<PapyrusService>();
    const auto* pGhost = papyrus.Get("Actor", "IsGhost");
    const auto* pInvulnerable = papyrus.Get("ActorBase", "IsInvulnerable");
    const auto* pBase = Cast<TESNPC>(apBoss->baseForm);
    return pGhost && pInvulnerable && pBase && !PapyrusFunction<bool, Actor>(pGhost)(apBoss) && !PapyrusFunction<bool, TESNPC>(pInvulnerable)(pBase);
}
}

BossService::BossService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_dispatcher(aDispatcher)
    , m_transport(aTransport)
{
    m_updateConnection = m_dispatcher.sink<UpdateEvent>().connect<&BossService::OnUpdate>(this);
    m_disconnectedConnection = m_dispatcher.sink<DisconnectedEvent>().connect<&BossService::OnDisconnected>(this);
    m_woundConnection = m_dispatcher.sink<NotifyBossWound>().connect<&BossService::OnBossWound>(this);
}

void BossService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto now = m_world.GetTick();
    if (now < m_nextLook)
        return;
    m_nextLook = now + 500;

    const bool ready = m_transport.IsOnline() && m_world.GetPartyService().IsInParty() && InGame();
    for (uint8_t i = 0; i < m_fights.size(); ++i)
    {
        auto* pBoss = ready ? FindBoss(Gardner::kBossFights[i]) : nullptr;
        const float most = pBoss ? MostHealth(pBoss) : 0.f;
        const float left = most ? pBoss->GetActorValue(ActorValueInfo::kHealth) / most : NAN;
        if (!std::isfinite(left))
        {
            m_fights[i].Health = {};
            continue;
        }
        RequestBossWound request;
        request.Wound = {i, m_fights[i].Health.Look(pBoss->formID, std::clamp(left, 0.f, 1.f))};
        if (request.Wound.Valid())
            m_transport.Send(request);
    }
}

void BossService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_fights = {};
    m_nextLook = 0;
}

void BossService::OnBossWound(const NotifyBossWound& acMessage) noexcept
{
    const auto& wound = acMessage.Wound;
    auto* pBoss = wound.Valid() && InGame() ? FindBoss(Gardner::kBossFights[wound.Fight]) : nullptr;
    const float most = pBoss && CanBeHurt(m_world, pBoss) ? MostHealth(pBoss) : 0.f;
    const float health = most ? pBoss->GetActorValue(ActorValueInfo::kHealth) : NAN;
    if (!std::isfinite(health))
        return;

    auto& fight = m_fights[wound.Fight];
    if (const float left = fight.Health.Take(health, most, wound.Share); left < health)
        pBoss->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, left);
    if (fight.Told)
        return;
    fight.Told = true;
    const char* pName = pBoss->baseForm->GetName();
    NotifyChatMessageBroadcast local;
    local.MessageType = kLocalChat;
    local.PlayerName = "Gardner (private)";
    local.ChatMessage = fmt::format("{} fights each of you in your own game. While all of you fight, blows count for everybody. The last blow is your own.", pName && *pName ? pName : "The enemy");
    m_dispatcher.trigger(local);
}
