#pragma once

#include <Gardner/Bounty.h>

namespace Gardner
{
// Bounded, volatile state. Never persist an identity, journal, quest history or reusable grant.
class BountyLedger
{
public:
    struct Watch
    {
        uint32_t Player{};
        uint32_t Character{};
        Attempt Claim{};
        uint64_t From{};
        uint64_t Pulse{};
        uint64_t Hit{};
        Reason AtHit{Reason::NoImpact};
    };

    enum class Phase : uint8_t { Empty, Offered, Earned, Closed };

    struct Receipt
    {
        Phase State{};
        uint64_t Id{};
        uint32_t Player{};
        uint32_t Character{};
        Attempt Claim{};
        uint64_t Since{};
        uint64_t LastSent{};
        uint8_t Sends{};
        Reason Outcome{};

        [[nodiscard]] bool Live(uint64_t aNow) const noexcept
        {
            return State != Phase::Empty && Fresh(aNow, Since, State == Phase::Offered ? kWitnessMs : kRecoveryMs);
        }
        [[nodiscard]] bool Matches(const Attempt& acClaim, uint64_t aId) const noexcept
        {
            return Id && Id == aId && Claim == acClaim;
        }
    };

    // One live attempt per player and rule. Refresh does not move the original start.
    Reason Register(uint64_t aNow, uint32_t aPlayer, uint32_t aCharacter, const Attempt& acClaim, bool& aChanged) noexcept
    {
        aChanged = false;
        if (!aNow || !aPlayer || !acClaim.Valid())
            return Reason::Unreviewed;
        Watch* pFree = nullptr;
        for (auto& watch : m_watches)
        {
            if (!Fresh(aNow, watch.Pulse, kWatchMs))
            {
                watch = {};
                if (!pFree)
                    pFree = &watch;
                continue;
            }
            if (watch.Player == aPlayer && watch.Claim.Rule == acClaim.Rule)
            {
                if (watch.Claim == acClaim && watch.Character == aCharacter)
                {
                    watch.Pulse = aNow;
                    return Reason::None;
                }
                pFree = &watch;
            }
            else if (watch.Claim.Key == acClaim.Key)
                return Reason::Mismatch;
        }
        for (const auto& slot : m_receipts)
        {
            if (slot.Live(aNow) && slot.Claim.Key == acClaim.Key)
                return Reason::Superseded;
        }
        if (!pFree)
            return Reason::NoSpace;
        *pFree = Watch{aPlayer, aCharacter, acClaim, aNow, aNow};
        aChanged = true;
        return Reason::None;
    }

    void Withdraw(uint32_t aPlayer, const Attempt& acClaim) noexcept
    {
        for (auto& watch : m_watches)
        {
            if (watch.Player == aPlayer && watch.Claim == acClaim)
                watch = {};
        }
    }

    void Depart(uint32_t aPlayer, bool aCanRecover) noexcept
    {
        for (auto& watch : m_watches)
        {
            if (watch.Player == aPlayer)
                watch = {};
        }
        for (auto& receipt : m_receipts)
        {
            if (receipt.Player != aPlayer)
                continue;
            if (aCanRecover && receipt.State == Phase::Earned)
                receipt.Player = 0; // Only the original per-attempt capability can resume this receipt.
            else if (receipt.State != Phase::Closed)
                receipt = {};
        }
    }

    // Capture the exact candidates already present when a positive-to-zero hit is processed.
    // Arrival times alone cannot distinguish two requests within the same server millisecond.
    template <class Validate>
    void RecordImpact(uint64_t aNow, uint32_t aActor, uint32_t aEpoch, Validate&& aValidate) noexcept
    {
        for (auto& watch : m_watches)
        {
            if (!watch.Player || watch.Claim.Actor != aActor)
                continue;
            watch.Hit = aNow;
            watch.AtHit = watch.Claim.Epoch == aEpoch && Fresh(aNow, watch.Pulse, kWatchMs)
                ? aValidate(watch) : Reason::Stale;
        }
    }

    // Consume candidates at the first live-to-dead transition, even if validation fails.
    template <class Validate, class Notify>
    void Resolve(uint64_t aNow, uint32_t aActor, uint32_t aEpoch, uint64_t aImpactTick, Validate&& aValidate, Notify&& aNotify) noexcept
    {
        for (auto& item : m_watches)
        {
            if (!item.Player || item.Claim.Actor != aActor)
                continue;
            const Watch watch = item;
            item = {};
            Reason why = Reason::None;
            if (watch.Claim.Epoch != aEpoch || !Fresh(aNow, watch.Pulse, kWatchMs))
                why = Reason::Stale;
            else if (watch.Hit != aImpactTick || watch.From > aImpactTick || !Fresh(aNow, aImpactTick, kImpactMs))
                why = Reason::NoImpact;
            else if (watch.AtHit != Reason::None)
                why = watch.AtHit;
            else
                why = aValidate(watch);

            uint64_t receiptId = 0;
            if (why == Reason::None)
            {
                for (auto& receipt : m_receipts)
                {
                    if (receipt.Live(aNow))
                        continue;
                    receiptId = m_nextReceipt++;
                    receipt = Receipt{Phase::Offered, receiptId, watch.Player, watch.Character, watch.Claim, aNow, aNow, 1};
                    break;
                }
                if (!receiptId)
                    why = Reason::NoSpace;
            }
            aNotify(watch, receiptId, why);
        }
    }

    // A pending offer is never recoverable. A witness must reach the server from the
    // same connected character, while that membership and objective are still valid.
    Receipt* Confirm(uint64_t aNow, uint32_t aPlayer, uint32_t aCharacter, uint64_t aMembership,
                     const Attempt& acClaim, uint64_t aId) noexcept
    {
        auto* pReceipt = Find(aNow, acClaim, aId);
        if (!pReceipt || pReceipt->State != Phase::Offered || !aPlayer || pReceipt->Player != aPlayer ||
            pReceipt->Character != aCharacter || pReceipt->Claim.Membership != aMembership)
            return nullptr;
        pReceipt->State = Phase::Earned;
        pReceipt->Since = pReceipt->LastSent = aNow;
        pReceipt->Sends = 1;
        return pReceipt;
    }

    Receipt* Recover(uint64_t aNow, uint32_t aPlayer, const Attempt& acClaim, uint64_t aId) noexcept
    {
        auto* pReceipt = Find(aNow, acClaim, aId);
        if (!pReceipt || pReceipt->State != Phase::Earned || pReceipt->Player != 0 || !aPlayer ||
            pReceipt->Sends >= kMaxSends)
            return nullptr;
        pReceipt->Player = aPlayer;
        pReceipt->LastSent = aNow;
        ++pReceipt->Sends;
        return pReceipt;
    }

    bool Finish(uint64_t aNow, uint32_t aPlayer, const Attempt& acClaim, uint64_t aId, Reason aOutcome) noexcept
    {
        auto* pReceipt = Find(aNow, acClaim, aId);
        if (!pReceipt || !aPlayer || pReceipt->Player != aPlayer || pReceipt->State == Phase::Closed)
            return false;
        if (pReceipt->State == Phase::Offered && aOutcome != Reason::Natural && aOutcome != Reason::Declined)
            return false;
        pReceipt->State = Phase::Closed;
        pReceipt->Outcome = aOutcome;
        return true;
    }

    template <class Notify> void Tick(uint64_t aNow, Notify&& aNotify) noexcept
    {
        for (auto& watch : m_watches)
        {
            if (watch.Player && !Fresh(aNow, watch.Pulse, kWatchMs))
                watch = {};
        }
        for (auto& receipt : m_receipts)
        {
            if (!receipt.Live(aNow))
            {
                receipt = {};
                continue;
            }
            // Reserve two sends for a resumed connection.
            if (!receipt.Player || receipt.State == Phase::Closed || receipt.Sends >= kMaxSends - 2)
                continue;
            const uint64_t backoff = 500ull << (receipt.Sends - 1);
            if (aNow < receipt.LastSent || aNow - receipt.LastSent < backoff)
                continue;
            receipt.LastSent = aNow;
            ++receipt.Sends;
            aNotify(receipt);
        }
    }

    struct Counts { uint32_t Watching{}, Offered{}, Earned{}, Settled{}; };

    [[nodiscard]] Counts Count(uint32_t aPlayer, uint64_t aNow) const noexcept
    {
        Counts result{};
        for (const auto& watch : m_watches)
            if (aPlayer && watch.Player == aPlayer && Fresh(aNow, watch.Pulse, kWatchMs))
                ++result.Watching;
        for (const auto& receipt : m_receipts)
        {
            if (!aPlayer || receipt.Player != aPlayer || !receipt.Live(aNow))
                continue;
            if (receipt.State == Phase::Offered)
                ++result.Offered;
            else if (receipt.State == Phase::Earned)
                ++result.Earned;
            else if (receipt.State == Phase::Closed)
                ++result.Settled;
        }
        return result;
    }

private:
    Receipt* Find(uint64_t aNow, const Attempt& acClaim, uint64_t aId) noexcept
    {
        if (!acClaim.Valid() || !aId)
            return nullptr;
        for (auto& receipt : m_receipts)
            if (receipt.Live(aNow) && receipt.Matches(acClaim, aId))
                return &receipt;
        return nullptr;
    }

    static constexpr uint8_t kMaxSends = 7;
    uint64_t m_nextReceipt{1};
    std::array<Watch, 64> m_watches{};
    std::array<Receipt, 128> m_receipts{};
};
}
