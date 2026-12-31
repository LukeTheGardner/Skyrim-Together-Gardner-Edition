#include <Services/RealmService.h>
#include <Services/ObjectService.h>

#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <Events/PlayerJoinEvent.h>

RealmService::RealmService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
    , m_joinConnection(aDispatcher.sink<PlayerJoinEvent>().connect<&RealmService::OnPlayerJoin>(this))
{
}

bool RealmService::Inhabited(const Gardner::Realm aRealm, const Player* apExcept) const noexcept
{
    for (const Player* pPlayer : m_world.GetPlayerManager())
        if (pPlayer != apExcept && pPlayer->GetRealm() == aRealm)
            return true;
    return false;
}

// Every load ends the connection. The party keeps a place for whoever is on the way back.
std::vector<std::string> RealmService::MembersOf(const Gardner::Realm aRealm) const noexcept
{
    std::vector<std::string> names;
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        if (pPlayer->GetRealm() != aRealm)
            continue;
        names.emplace_back(pPlayer->GetUsername().c_str());
        const auto party = pPlayer->GetParty().JoinedPartyId;
        const auto* pParty = party ? m_world.GetPartyService().GetById(*party) : nullptr;
        if (pParty && pParty->LeaderPlayerId == pPlayer->GetId())
            for (const auto& place : pParty->Places)
                names.push_back(place.Name);
    }
    return names;
}

void RealmService::OnPlayerJoin(const PlayerJoinEvent& acEvent) noexcept
{
    Settle(acEvent.pPlayer);
    Forget();
}

void RealmService::Forget() noexcept
{
    for (auto it = m_memories.begin(); it != m_memories.end();)
    {
        if (Inhabited(it->first, nullptr))
        {
            ++it;
            continue;
        }
        // Outdoors, chests and doors that somebody has only walked past are still there.
        m_world.ctx().at<ObjectService>().LeaveRealm(it->first);
        it = m_memories.erase(it);
    }
}

void RealmService::Settle(Player* apPlayer) noexcept
{
    const auto from = apPlayer->GetRealm();
    const auto party = apPlayer->GetParty().JoinedPartyId;
    const auto to = !GameServer::Get()->SeparatesWorlds() ? Gardner::Realm{} :
                    party ? Gardner::Realm::OfParty(*party) : Gardner::Realm::OfPlayer(apPlayer->GetId());
    if (from == to)
        return;

    const bool company = Inhabited(from, apPlayer) || Inhabited(to, apPlayer);
    apPlayer->SetRealm(to);
    m_world.GetCalendarService().ChangeRealm(from, to);
    spdlog::info("Player {:X} moves from world {:X} to {:X}, {}", apPlayer->GetId(), from.Key, to.Key,
                 company ? "others live in one of them" : "alone");
    if (!company)
    {
        // Founding a party or being the last to leave one changes nothing for anybody. Keep every NPC and chest as it is.
        // Whoever had one of their own beside that of an earlier party brings it along as the only one.
        for (auto entity : m_world.view<RealmComponent>())
        {
            auto& home = m_world.get<RealmComponent>(entity).Home;
            if (home != from)
                continue;
            home = to;
            if (party)
                m_world.remove<OwnOneComponent>(entity);
        }
        if (auto memory = m_memories.extract(from))
        {
            memory.key() = to;
            m_memories.erase(to);
            m_memories.insert(std::move(memory));
        }
        return;
    }

    m_world.GetCharacterService().ChangeRealm(apPlayer, from, to);
    m_world.ctx().at<ObjectService>().LeaveRealm(from);
    Forget();
}
