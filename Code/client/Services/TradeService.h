#pragma once

#include <Gardner/SessionBoundary.h>
#include <Gardner/Trade.h>
#include <chrono>
#include <string>
#include <string_view>

struct World;
struct TransportService;
struct NotifyPartyTrade;
struct UpdateEvent;
struct DisconnectedEvent;

struct TradeService
{
    using Clock = std::chrono::steady_clock;

    TradeService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    TP_NOCOPYMOVE(TradeService);
    bool IsTrading() const noexcept { return m_trade.Active() || m_pending != 0; }
    // Both have agreed, and one half may have been handed over already.
    bool Owes() const noexcept { return m_trade.Phase == TradePhase::Agreed && Clock::now() - m_agreed < std::chrono::seconds(90); }
    void Command(const std::string& acArgs) noexcept;
    void Offered(uint32_t aBase, Clock::time_point aCreated) noexcept;
    void Placed(uint32_t aOwner, uint64_t aToken) noexcept;
    // The receiver placed nothing and ignores any later release. A new explicit request is safe.
    void Refused(uint64_t aToken) noexcept
    {
        if (m_claim == aToken && !m_placed)
            m_claim = 0;
    }

private:
    // A typed command needs the game in front and closed menus. A trade that merely
    // stays open does not, or checking the own bag would end it.
    bool Nearby(uint32_t aOther, bool aCommand = true) noexcept;
    void OnNotify(const NotifyPartyTrade& acMessage) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnect(const DisconnectedEvent&) noexcept;
    void Reset() noexcept;
    void Print(const std::string& acMessage) noexcept;
    void Describe() noexcept;
    void Request(TradeAction aAction, TradeItem aItem = TradeItem::Empty) noexcept;
    bool Choose(std::string_view aTyped, TradeItem& aItem) noexcept;

    World& m_world;
    TransportService& m_transport;
    Gardner::SessionBoundary::Stamp m_stamp{};
    Gardner::Trade m_trade{};
    TradeOffer m_consent{};
    size_t m_side{};
    uint64_t m_sequence{}, m_pending{}, m_latest{};
    Clock::time_point m_sent{}, m_agreed{}, m_check{};
    uint64_t m_claim{};
    bool m_offered{}, m_placed{};
    entt::scoped_connection m_update, m_notify, m_disconnect;
};
