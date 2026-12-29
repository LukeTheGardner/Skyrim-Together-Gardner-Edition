#pragma once

#include <Events/PacketEvent.h>
#include <Gardner/Trade.h>
#include <chrono>
#include <map>

struct Player;
struct World;
struct PlayerLeaveEvent;
struct UpdateEvent;
struct RequestPartyTrade;

struct TradeService
{
    TradeService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    TP_NOCOPYMOVE(TradeService);
    bool CanHandOff(Player* apOwner, Player* apReceiver, uint32_t aBase) noexcept;

private:
    using Clock = std::chrono::steady_clock;
    struct Negotiation
    {
        Gardner::Trade Trade{};
        GameId Cell{};
        Clock::time_point Start{}, Changed{};
    };

    void OnRequest(const PacketEvent<RequestPartyTrade>& acEvent) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnLeave(const PlayerLeaveEvent& acEvent) noexcept;
    bool Available(const Negotiation& acState) noexcept;
    bool Busy(uint32_t aPlayer) const noexcept;
    void Broadcast(const Gardner::Trade& acTrade, Player* apSender, uint64_t aSequence) noexcept;

    World& m_world;
    uint64_t m_nextId{};
    std::map<uint32_t, uint64_t> m_sequences;
    std::map<uint64_t, Negotiation> m_active;
    std::map<uint64_t, Gardner::Trade> m_receipts;
    struct Handoff { TradeOffer Terms{}; Clock::time_point Until{}; };
    std::map<std::pair<uint32_t, uint32_t>, Handoff> m_protected;
    entt::scoped_connection m_request, m_update, m_leave;
};
