#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>
#include <catch2/catch.hpp>
#include <Gardner/Trade.h>
#include <Messages/NotifyPartyTrade.h>
#include <Messages/RequestPartyTrade.h>

namespace
{
constexpr auto Heal = static_cast<TradeItem>(0x3EADD), Cheese = static_cast<TradeItem>(0x669A3), Sword = static_cast<TradeItem>(0x12EB7);

Gardner::Trade Invitation()
{
    Gardner::Trade trade{};
    trade.Phase = TradePhase::Invited;
    trade.Terms.Id = 0x100000001ULL;
    trade.Terms.Players = {17, 23};
    trade.Terms.Members = {0x200000003ULL, 0x300000004ULL};
    return trade;
}

template <class T> void RoundTrip(const T& acValue)
{
    TiltedPhoques::Buffer buffer(256);
    TiltedPhoques::Buffer::Writer writer(&buffer);
    acValue.SerializeRaw(writer);
    writer.WriteBits(0x5A, 8);
    TiltedPhoques::Buffer::Reader reader(&buffer);
    T copy;
    copy.DeserializeRaw(reader);
    REQUIRE(copy == acValue);
    uint64_t end{};
    reader.ReadBits(end, 8);
    REQUIRE(end == 0x5A);
}
}

TEST_CASE("Both players must confirm the very same two offers", "[gardner.trade]")
{
    auto trade = Invitation();
    auto& terms = trade.Terms;
    using enum TradeItem;
    using enum TradeAction;
    for (auto item : {Heal, Cheese, Sword})
        REQUIRE(Gardner::TradeBase(item) == static_cast<uint32_t>(item));
    // Gold, a lockpick, a soul gem, a player and a form of another plugin are not on the list.
    for (uint32_t other : {0u, 0xAu, 0xFu, 0x14u, 0xFFu, 0x2E4E2u, 0x02012EB7u, 0xFF000812u, UINT32_MAX})
        REQUIRE_FALSE(Gardner::TradeBase(static_cast<TradeItem>(other)));
    REQUIRE(trade.Valid());
    REQUIRE_FALSE(trade.Apply(0, Accept, terms, Empty));
    REQUIRE(trade.Apply(1, Accept, terms, Empty));
    REQUIRE_FALSE(trade.Apply(1, Confirm, terms, Empty));
    REQUIRE(trade.Apply(0, Edit, terms, Heal));
    REQUIRE_FALSE(trade.Apply(1, Edit, terms, Heal));
    REQUIRE_FALSE(trade.Apply(1, Edit, terms, static_cast<TradeItem>(255)));
    REQUIRE_FALSE(trade.Apply(1, Edit, terms, static_cast<TradeItem>(0xF)));
    REQUIRE_FALSE(trade.Apply(1, Confirm, terms, Empty));
    REQUIRE(trade.Apply(1, Edit, terms, Cheese));
    const auto old = terms;
    REQUIRE(trade.Apply(0, Confirm, old, Empty));
    REQUIRE_FALSE(trade.Apply(0, Confirm, old, Empty));
    REQUIRE(trade.Ready == 1);
    REQUIRE(trade.Apply(1, Edit, old, Empty));
    REQUIRE(trade.Ready == 0);
    REQUIRE(trade.Apply(1, Edit, terms, Cheese));
    REQUIRE_FALSE(trade.Apply(1, Confirm, old, Empty));
    auto forged = terms;
    forged.Items[0] = Empty;
    REQUIRE_FALSE(trade.Apply(1, Confirm, forged, Empty));
    forged = terms;
    ++forged.Members[1];
    REQUIRE_FALSE(trade.Apply(1, Confirm, forged, Empty));
    REQUIRE_FALSE(trade.Apply(2, Confirm, terms, Empty));
    REQUIRE(trade.Apply(1, Confirm, terms, Empty));
    REQUIRE(trade.Apply(0, Confirm, terms, Empty));
    REQUIRE(trade.Phase == TradePhase::Agreed);
    REQUIRE(trade.Valid());
    REQUIRE_FALSE(trade.Apply(1, Confirm, terms, Empty));
    REQUIRE_FALSE(trade.Apply(1, Cancel, terms, Empty));
    REQUIRE_FALSE(trade.Apply(1, Edit, terms, Empty));
    REQUIRE(trade.Ready == 3);
    REQUIRE(terms.Revision == 5);
}

TEST_CASE("A crossed cancellation closes only its original pair", "[gardner.trade]")
{
    auto trade = Invitation();
    auto original = trade.Terms;
    REQUIRE(trade.Apply(1, TradeAction::Accept, original, TradeItem::Empty));
    REQUIRE(trade.Apply(0, TradeAction::Edit, trade.Terms, Heal));
    auto other = original;
    ++other.Id;
    REQUIRE_FALSE(trade.Apply(1, TradeAction::Cancel, other, TradeItem::Empty));
    REQUIRE(trade.Apply(1, TradeAction::Cancel, original, TradeItem::Empty));
    REQUIRE_FALSE(trade.Active());
    REQUIRE(trade.Valid());
    REQUIRE_FALSE(trade.Apply(1, TradeAction::Accept, original, TradeItem::Empty));
    trade.Phase = TradePhase::Agreed;
    REQUIRE_FALSE(trade.Valid());
}

TEST_CASE("A typed name finds one item without guessing", "[gardner.trade]")
{
    using Gardner::MatchName;
    using enum Gardner::NameMatch;
    REQUIRE(MatchName("Iron Sword", "iron sword") == Full);
    REQUIRE(MatchName("Iron Sword of Embers", "iron sword") == Part);
    REQUIRE(MatchName("Mammoth Cheese Bowl", "CHEESE") == Part);
    REQUIRE(MatchName("Iron Sword", "steel") == None);
    REQUIRE(MatchName("Iron", "iron sword") == None);
    REQUIRE(MatchName("Iron Sword", "") == None);
    REQUIRE(MatchName("", "iron") == None);
    REQUIRE(MatchName("", "") == None);
}

TEST_CASE("The wire preserves full party identities and revision-specific acknowledgements", "[gardner.trade]")
{
    auto trade = Invitation();
    RequestPartyTrade request;
    request.Terms = trade.Terms;
    request.Sequence = 0x100000002ULL;
    request.Action = TradeAction::Edit;
    request.Item = Sword;
    RoundTrip(request);
    NotifyPartyTrade response;
    response.Terms = trade.Terms;
    response.Terms.Revision = 123;
    response.Terms.Items = {Cheese, Sword};
    response.Ready = 3;
    response.Sequence = request.Sequence;
    response.Phase = TradePhase::Agreed;
    RoundTrip(response);
}
