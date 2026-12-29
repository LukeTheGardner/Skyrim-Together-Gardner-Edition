#include <Services/MagicService.h>
#include <Components.h>

#include <GameServer.h>
#include <World.h>

#include <Messages/SpellCastRequest.h>
#include <Messages/InterruptCastRequest.h>
#include <Messages/AddTargetRequest.h>

#include <Messages/NotifySpellCast.h>
#include <Messages/NotifyInterruptCast.h>
#include <Messages/NotifyAddTarget.h>
#include <Messages/NotifyRemoveSpell.h>

MagicService::MagicService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_spellCastConnection = aDispatcher.sink<PacketEvent<SpellCastRequest>>().connect<&MagicService::OnSpellCastRequest>(this);
    m_interruptCastConnection = aDispatcher.sink<PacketEvent<InterruptCastRequest>>().connect<&MagicService::OnInterruptCastRequest>(this);
    m_addTargetConnection = aDispatcher.sink<PacketEvent<AddTargetRequest>>().connect<&MagicService::OnAddTargetRequest>(this);
    m_removeSpellConnection = aDispatcher.sink<PacketEvent<RemoveSpellRequest>>().connect<&MagicService::OnRemoveSpellRequest>(this);
}

namespace
{
// A real spell or arrow from a stranger's hand would strike people who only exist in the viewer's own world.
std::optional<Gardner::Realm> Audience(const Player* apSender) noexcept
{
    return GameServer::Get()->AllowsPvp() ? std::nullopt : std::optional(apSender->GetRealm());
}
}

void MagicService::OnSpellCastRequest(const PacketEvent<SpellCastRequest>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;

    NotifySpellCast notify;
    notify.CasterId = message.CasterId;
    notify.SpellFormId = message.SpellFormId;
    notify.CastingSource = message.CastingSource;
    notify.IsDualCasting = message.IsDualCasting;
    notify.DesiredTarget = message.DesiredTarget;

    const auto entity = static_cast<entt::entity>(message.CasterId);
    if (!m_world.Owns(acMessage.pPlayer, entity))
        return;
    if (!GameServer::Get()->SendToPlayersInRange(notify, entity, acMessage.GetSender(), Audience(acMessage.pPlayer)))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void MagicService::OnInterruptCastRequest(const PacketEvent<InterruptCastRequest>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;

    NotifyInterruptCast notify;
    notify.CasterId = message.CasterId;
    notify.CastingSource = message.CastingSource;

    const auto entity = static_cast<entt::entity>(message.CasterId);
    if (!m_world.Owns(acMessage.pPlayer, entity))
        return;
    if (!GameServer::Get()->SendToPlayersInRange(notify, entity, acMessage.GetSender(), Audience(acMessage.pPlayer)))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void MagicService::OnAddTargetRequest(const PacketEvent<AddTargetRequest>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;

    NotifyAddTarget notify;
    notify.TargetId = message.TargetId;
    notify.CasterId = message.CasterId;
    notify.SpellId = message.SpellId;
    notify.EffectId = message.EffectId;
    notify.Magnitude = message.Magnitude;
    notify.IsDualCasting = message.IsDualCasting;
    notify.ApplyHealPerkBonus = message.ApplyHealPerkBonus;
    notify.ApplyStaminaPerkBonus = message.ApplyStaminaPerkBonus;

    // The game that simulates the target or the caster saw this effect land. Nobody else can report it.
    const auto entity = static_cast<entt::entity>(message.TargetId);
    const auto caster = static_cast<entt::entity>(message.CasterId);
    const bool hasCaster = message.CasterId != 0;
    if (!m_world.valid(entity) || !m_world.all_of<CharacterComponent, CellIdComponent>(entity) || !m_world.Shares(acMessage.pPlayer, entity))
        return;
    if (message.Raises)
        return m_world.GetCharacterService().HandOverBody(acMessage.pPlayer, entity);
    if (!m_world.Owns(acMessage.pPlayer, entity) && !(hasCaster && m_world.Owns(acMessage.pPlayer, caster)))
        return;

    // Strangers see what a player's own magic does to a player, for example a werewolf. They do not know this world's NPCs.
    const auto* pTarget = m_world.try_get<CharacterComponent>(entity);
    const auto* pCaster = hasCaster && m_world.valid(caster) ? m_world.try_get<CharacterComponent>(caster) : nullptr;
    const bool between = pTarget->IsPlayer() && (!hasCaster || (pCaster && pCaster->IsPlayer()));
    if (!GameServer::Get()->SendToPlayersInRange(notify, entity, acMessage.GetSender(),
                                                 between ? std::nullopt : std::optional(acMessage.pPlayer->GetRealm())))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void MagicService::OnRemoveSpellRequest(const PacketEvent<RemoveSpellRequest>& acMessage) const noexcept
{
    const auto& message = acMessage.Packet;
    
    NotifyRemoveSpell notify;
    notify.TargetId = message.TargetId;
    notify.SpellId = message.SpellId;

    //spdlog::info(__FUNCTION__ ": TargetId: {}, Spell baseId: {}", notify.TargetId, notify.SpellId.BaseId);

    const auto entity = static_cast<entt::entity>(message.TargetId);
    if (!m_world.Owns(acMessage.pPlayer, entity))
        return;
    if (!GameServer::Get()->SendToPlayersInRange(notify, entity, acMessage.GetSender()))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}
