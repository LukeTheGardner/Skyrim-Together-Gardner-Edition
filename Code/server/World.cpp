#include <World.h>
#include <Components.h>

#include <Services/CharacterService.h>
#include <Services/ObjectService.h>
#include <Services/QuestService.h>
#include <Services/ActorValueService.h>
#include <Services/InventoryService.h>
#include <Services/MagicService.h>
#include <Services/OverlayService.h>
#include <Services/CommandService.h>
#include <Services/StringCacheService.h>
#include <Services/CombatService.h>
#include <Services/WeatherService.h>
#include <Services/ScriptService.h>
#include <Services/MapService.h>
#include <Services/TradeService.h>
#include <Services/RideService.h>
#include <Services/ShelfService.h>

#include <es_loader/ESLoader.h>

World::World()
{
    // Number 0 stands for nobody in many messages, for example a spell without a caster. Nobody may get it.
    static_cast<void>(create());

    ctx().emplace<CharacterService>(*this, m_dispatcher);
    ctx().emplace<PlayerService>(*this, m_dispatcher);
    ctx().emplace<ObjectService>(*this, m_dispatcher);
    ctx().emplace<ModsComponent>();
    // Lab servers never instantiate the upstream announcement service, even for private listings.
    ctx().emplace<QuestService>(*this, m_dispatcher);
    ctx().emplace<RealmService>(*this, m_dispatcher);
    // Starts the clock of the world that a new player has just been given.
    ctx().emplace<CalendarService>(*this, m_dispatcher);
    ctx().emplace<PartyService>(*this, m_dispatcher);
    ctx().emplace<ActorValueService>(*this, m_dispatcher);
    ctx().emplace<InventoryService>(*this, m_dispatcher);
    ctx().emplace<MagicService>(*this, m_dispatcher);
    ctx().emplace<OverlayService>(*this, m_dispatcher);
    ctx().emplace<CommandService>(*this, m_dispatcher);
    ctx().emplace<StringCacheService>(*this, m_dispatcher);
    ctx().emplace<CombatService>(*this, m_dispatcher);
    ctx().emplace<WeatherService>(*this, m_dispatcher);
    ctx().emplace<MapService>(*this, m_dispatcher);
    ctx().emplace<TradeService>(*this, m_dispatcher);
    ctx().emplace<RideService>(*this, m_dispatcher);
    ctx().emplace<ShelfService>(*this, m_dispatcher);

    ESLoader::ESLoader loader;
    // emplace loaded mods into modscomponent.
    m_recordCollection = loader.BuildRecordCollection();
    for (const auto& it : loader.GetLoadOrder())
    {
        ctx().emplace<ModsComponent>().AddServerMod(it);
    }

    // late initialize the ScriptService to ensure all components are valid
    m_pScriptService = TiltedPhoques::MakeUnique<ScriptService>(*this, m_dispatcher);
}

World::~World()
{
    m_pScriptService.reset();
}

bool World::Shares(const Player* apPlayer, const entt::entity aEntity) const noexcept
{
    const auto* pRealm = valid(aEntity) ? try_get<RealmComponent>(aEntity) : nullptr;
    if (!pRealm)
        return true;
    const auto own = Gardner::Realm::OfPlayer(apPlayer->GetId());
    if (pRealm->Home != apPlayer->GetRealm())
        return pRealm->Home == own && all_of<OwnOneComponent>(aEntity);
    // Whoever has a horse or a companion of their own here can't have the party's one with the same reference as well.
    const auto* pForm = try_get<FormIdComponent>(aEntity);
    const auto others = view<const OwnOneComponent, const RealmComponent, const FormIdComponent>();
    return !pForm || std::none_of(others.begin(), others.end(), [&](const entt::entity aOther)
    {
        return aOther != aEntity && others.get<const RealmComponent>(aOther).Home == own && others.get<const FormIdComponent>(aOther).Id == pForm->Id;
    });
}

bool World::Sees(const Player* apPlayer, const entt::entity aEntity) const noexcept
{
    if (Shares(apPlayer, aEntity) || get<RealmComponent>(aEntity).Shown)
        return true;
    // The companion of a partner, and one of the two has the other as well. Nobody outside the party sees them.
    const auto* pOwner = try_get<OwnerComponent>(aEntity);
    const auto* pPartner = pOwner && pOwner->Along ? pOwner->GetOwner() : nullptr;
    return pPartner && pPartner->GetRealm() == apPlayer->GetRealm();
}

bool World::Owns(const Player* apPlayer, const entt::entity aEntity) const noexcept
{
    const auto* pOwner = valid(aEntity) ? try_get<OwnerComponent>(aEntity) : nullptr;
    return pOwner && pOwner->GetOwner() == apPlayer;
}
