#pragma once

#include <Gardner/PlainItems.h>
#include <Structs/TradeOffer.h>
#include <string_view>

namespace Gardner
{
inline uint32_t TradeBase(TradeItem aItem) noexcept
{
    const auto base = static_cast<uint32_t>(aItem);
    return PlainBase(base) ? base : 0;
}

enum class NameMatch : uint8_t { None, Part, Full };

// Players type an item's name, or enough of it to tell it from the others they carry.
inline NameMatch MatchName(std::string_view aName, std::string_view aTyped) noexcept
{
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    const auto found = std::search(aName.begin(), aName.end(), aTyped.begin(), aTyped.end(),
                                   [&](char a, char b) { return lower(a) == lower(b); });
    return aTyped.empty() || found == aName.end() ? NameMatch::None :
           aName.size() == aTyped.size()          ? NameMatch::Full : NameMatch::Part;
}

inline bool SamePair(const TradeOffer& a, const TradeOffer& b) noexcept
{
    return a.Id && a.Id == b.Id && a.Players == b.Players && a.Members == b.Members;
}

inline bool BothOffered(const TradeOffer& a) noexcept
{
    return TradeBase(a.Items[0]) && TradeBase(a.Items[1]) && a.Items[0] != a.Items[1];
}

// Agreement is a receipt for the terms only. A later physical handover is
// separate. No packet in this protocol represents a debit or a delivery.
struct Trade
{
    TradeOffer Terms{};
    TradePhase Phase{};
    uint8_t Ready{};

    bool Active() const noexcept { return Phase == TradePhase::Invited || Phase == TradePhase::Open; }

    bool Valid() const noexcept
    {
        if (!Terms.Id || !Terms.Members[0] || !Terms.Members[1] || Terms.Members[0] == Terms.Members[1] ||
            Terms.Players[0] == Terms.Players[1] || Ready > 3)
            return false;
        for (auto item : Terms.Items)
            if (item != TradeItem::Empty && !TradeBase(item))
                return false;
        if ((!Terms.Revision && (Terms.Items[0] != TradeItem::Empty || Terms.Items[1] != TradeItem::Empty)) ||
            (Terms.Items[0] != TradeItem::Empty && Terms.Items[0] == Terms.Items[1]) ||
            (Ready && !BothOffered(Terms)))
            return false;
        switch (Phase)
        {
        case TradePhase::Invited: return Terms.Revision == 0;
        case TradePhase::Open: return Terms.Revision != 0 && Ready != 3;
        case TradePhase::Agreed: return Terms.Revision != 0 && Ready == 3;
        case TradePhase::Cancelled:
        case TradePhase::Expired: return Ready == 0;
        default: return false;
        }
    }

    bool Apply(size_t aSide, TradeAction aAction, const TradeOffer& acEcho, TradeItem aItem) noexcept
    {
        if (aSide >= 2 || !Active() || !SamePair(Terms, acEcho) ||
            (aAction != TradeAction::Edit && aItem != TradeItem::Empty))
            return false;
        // Cancellation still works if a simultaneous edit crossed the wire.
        if (aAction == TradeAction::Cancel)
        {
            Phase = TradePhase::Cancelled;
            Ready = 0;
            return true;
        }
        if (Terms != acEcho)
            return false;
        if (Phase == TradePhase::Invited)
        {
            if (aSide != 1 || aAction != TradeAction::Accept)
                return false;
            Terms.Revision = 1;
            Phase = TradePhase::Open;
            return true;
        }
        if (aAction == TradeAction::Edit)
        {
            if ((aItem != TradeItem::Empty && (!TradeBase(aItem) || aItem == Terms.Items[1 - aSide])) ||
                aItem == Terms.Items[aSide] || Terms.Revision == UINT32_MAX)
                return false;
            Terms.Items[aSide] = aItem;
            ++Terms.Revision;
            Ready = 0;
            return true;
        }
        if (aAction != TradeAction::Confirm || !BothOffered(Terms) || (Ready & (1u << aSide)))
            return false;
        Ready |= static_cast<uint8_t>(1u << aSide);
        if (Ready == 3)
            Phase = TradePhase::Agreed;
        return true;
    }
};
}
