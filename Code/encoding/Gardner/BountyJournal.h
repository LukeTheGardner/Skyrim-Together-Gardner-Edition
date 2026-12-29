#pragma once

#include <Gardner/Bounty.h>

namespace Gardner
{
// Single loaded character, one slot per reviewed rule. Every new enrollment uses a new capability.
// The engine adapter calls Step on the game thread, then handles only the returned action.
struct BountyJournal
{
    enum class Stage : uint8_t { Empty, Watching, Offered, Witnessed, Granted, Applying, Finished };
    enum class Task : uint8_t { None, Watch, Withdraw, Witness, Recover, Apply, Acknowledge, Decline };

    Stage State{};
    Attempt Claim{};
    uint64_t Receipt{};
    uint64_t Since{};
    uint64_t OfferedAt{};
    uint64_t LastSent{};
    uint8_t Retries{};
    bool Recovering{};
    bool Recovered{};
    Reason Outcome{};

    [[nodiscard]] bool Matches(const Attempt& acAttempt, uint64_t aId) const noexcept
    {
        return acAttempt.Valid() && Claim == acAttempt && Receipt == aId && aId != 0;
    }

    Task Enroll(uint64_t aNow, const Attempt& acClaim, const Snapshot& acSnapshot) noexcept
    {
        if (!aNow || !acSnapshot.Matches(acClaim) || !acSnapshot.Eligible() || acSnapshot.Dead ||
            (State != Stage::Empty && State != Stage::Finished) || Claim.Key == acClaim.Key)
            return Task::None;

        *this = {};
        State = Stage::Watching;
        Claim = acClaim;
        Since = LastSent = aNow;
        return Task::Watch;
    }

    // A server offer is only a question about an already watched objective. It cannot start one.
    void Offer(uint64_t aNow, const Attempt& acAttempt, uint64_t aId, uint64_t aMembership) noexcept
    {
        if (State != Stage::Watching || !aId || Claim != acAttempt || aMembership != Claim.Membership ||
            !Fresh(aNow, LastSent, kWatchMs))
            return;
        Receipt = aId;
        State = Stage::Offered;
        OfferedAt = Since = aNow;
    }

    Task Grant(uint64_t aNow, const Attempt& acAttempt, uint64_t aId) noexcept
    {
        if (!Matches(acAttempt, aId) || !Fresh(aNow, OfferedAt, kRecoveryMs))
            return Task::None;
        if (State == Stage::Finished)
            return Outcome == Reason::Declined ? Task::Decline : Task::Acknowledge;
        if (State == Stage::Applying && Recovering)
        {
            Recovering = false;
            Recovered = true;
        }
        if (State == Stage::Witnessed)
        {
            State = Stage::Granted;
            Since = aNow;
            // Retain authorization for the recovered receipt only, even outside a party.
            Recovered = Recovering;
            Recovering = false;
        }
        return Task::None;
    }

    // Only a round trip already witnessed on the original connection can be recovered.
    // An explicit party departure or save load instead discards the entire slot.
    void Disconnected(bool aRecoveryEnabled) noexcept
    {
        if (aRecoveryEnabled && (State == Stage::Witnessed || State == Stage::Granted || State == Stage::Applying))
        {
            if (State == Stage::Granted)
                State = Stage::Witnessed;
            Recovering = true;
            LastSent = 0;
            Retries = 0;
            return;
        }
        *this = {};
    }

    Task Finish(uint64_t aNow, Reason aOutcome) noexcept
    {
        State = Stage::Finished;
        Since = aNow;
        Outcome = aOutcome;
        return aOutcome == Reason::Declined ? Task::Decline : Task::Acknowledge;
    }

    Task Step(uint64_t aNow, const Snapshot& acSnapshot, bool aAllowWrite, bool aSameMembership) noexcept
    {
        if (State == Stage::Empty || State == Stage::Finished)
            return Task::None;
        if (State == Stage::Watching && (!Fresh(aNow, LastSent, kWatchMs) || !aSameMembership))
        {
            State = Stage::Finished;
            Outcome = aSameMembership ? Reason::Stale : Reason::NoParty;
            Since = aNow;
            return Task::Withdraw;
        }
        if (!Fresh(aNow, OfferedAt, kRecoveryMs) && State != Stage::Watching)
            return Finish(aNow, Reason::Declined);
        if (Recovering)
        {
            if (acSnapshot.Known && !acSnapshot.Matches(Claim))
                return Finish(aNow, Reason::Declined);
            if (!acSnapshot.Known || Retries >= 12 || (LastSent && Fresh(aNow, LastSent, 3000)))
                return Task::None;
            ++Retries;
            LastSent = aNow;
            return Task::Recover;
        }

        if (State == Stage::Applying)
        {
            if (acSnapshot.Natural(Claim))
                return Finish(aNow, Reason::Applied);
            // A script can be asynchronous. Never call it twice, even if confirmation never arrives.
            return Fresh(aNow, Since, 6000) ? Task::None : Finish(aNow, Reason::Unconfirmed);
        }
        if (!aSameMembership && !Recovering && !Recovered)
            return Finish(aNow, Reason::Declined);

        if (State == Stage::Watching)
        {
            // A normal death or vanilla progression can precede the offer. Keep a short window,
            // without refreshing the lease for a target no longer alive.
            if (!acSnapshot.Matches(Claim) || !acSnapshot.Eligible() || acSnapshot.Dead)
            {
                if ((acSnapshot.Dead || acSnapshot.Natural(Claim)) && acSnapshot.Matches(Claim) &&
                    Fresh(aNow, LastSent, kWatchMs))
                    return Task::None;
                State = Stage::Finished;
                Outcome = Reason::Incompatible;
                Since = aNow;
                return Task::Withdraw;
            }
            if (!Fresh(aNow, LastSent, 900))
            {
                LastSent = aNow;
                return Task::Watch;
            }
            return Task::None;
        }

        if (acSnapshot.Natural(Claim))
            return Finish(aNow, Reason::Natural);
        if (acSnapshot.Known && (!acSnapshot.Matches(Claim) || acSnapshot.Failed || acSnapshot.ObjectiveFailed))
            return Finish(aNow, Reason::Declined);

        if (State == Stage::Offered)
        {
            if (!Fresh(aNow, Since, kWitnessMs))
                return Finish(aNow, Reason::Declined);
            if (acSnapshot.Matches(Claim) && acSnapshot.Eligible() && acSnapshot.Dead)
            {
                State = Stage::Witnessed;
                Since = aNow;
                return Task::Witness;
            }
        }
        else if (State == Stage::Granted && !Fresh(aNow, Since, 2000))
        {
            if (!acSnapshot.Matches(Claim) || !acSnapshot.Eligible() || !acSnapshot.Dead)
                return Finish(aNow, Reason::Declined);
            if (!aAllowWrite || acSnapshot.Repeatable || Claim.Rule == Bounty::BQ01)
                return Finish(aNow, Reason::Observed);
            State = Stage::Applying; // latch before asking the engine, including re-entrant events
            Since = aNow;
            return Task::Apply;
        }
        return Task::None;
    }
};
}
