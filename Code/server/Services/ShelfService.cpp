#include <Services/ShelfService.h>

#include <GameServer.h>
#include <World.h>
#include <Messages/NotifyShelves.h>
#include <Messages/RequestShelves.h>

namespace
{
constexpr uint64_t kPause = 1000;
}

ShelfService::ShelfService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_shelvesConnection = aDispatcher.sink<PacketEvent<RequestShelves>>().connect<&ShelfService::OnShelves>(this);
}

void ShelfService::OnShelves(const PacketEvent<RequestShelves>& acMessage) noexcept
{
    const auto& news = acMessage.Packet.News;
    auto* pSender = acMessage.pPlayer;
    auto* pTarget = m_world.GetPlayerManager().GetById(news.Player);
    const auto* pParty = m_world.GetPartyService().GetPlayerParty(pSender);
    if (!news.Valid() || !pTarget || pTarget == pSender || !pParty || m_world.GetPartyService().GetPlayerParty(pTarget) != pParty)
        return;

    const auto now = GameServer::Get()->GetTick();
    std::erase_if(m_latest, [now](const auto& acLatest) { return now - acLatest.second >= kPause; });
    if (!m_latest.try_emplace({pSender->GetId(), pTarget->GetId(), news.Asks}, now).second)
        return;

    NotifyShelves notify;
    notify.News = news;
    notify.News.Player = pSender->GetId();
    pTarget->Send(notify);
}
