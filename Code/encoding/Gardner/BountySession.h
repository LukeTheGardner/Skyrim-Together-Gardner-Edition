#pragma once

#include <Gardner/BountyJournal.h>
#include <Messages/RequestBounty.h>
#include <Messages/NotifyBounty.h>

namespace Gardner
{
// The real game and the headless client use the same decisions. Neither input contains a stage to set.
struct BountySession
{
    using Task = BountyJournal::Task;
    using Stage = BountyJournal::Stage;
    enum class Mode : uint8_t { Off, Observe, Allow };

    struct Observation
    {
        Snapshot Local{};
        uint32_t Actor{};
        uint32_t Epoch{};
        Reason Block{};

        [[nodiscard]] bool Bound() const noexcept { return Epoch && Block == Reason::None; }
        [[nodiscard]] bool Identical(const Attempt& acClaim) const noexcept
        {
            return Bound() && Local.Matches(acClaim) && Actor == acClaim.Actor && Epoch == acClaim.Epoch;
        }
    };

    struct Slot
    {
        BountyJournal Journal{};
        Attempt Invoked{}; // Suppress another attempt on this same quest instance after any local call.
        Reason Last{};
        bool Accepted{};
        bool Settled{};
        bool MayApply{};
        bool Dispatched{};

        [[nodiscard]] bool AlreadyAttempted(const Attempt& acClaim) const noexcept
        {
            return Invoked.Rule == acClaim.Rule && Invoked.Instance == acClaim.Instance && Invoked.Target == acClaim.Target;
        }
    };

    struct Command
    {
        Task Action{};
        Attempt Claim{};
        uint64_t Receipt{};
        Reason Outcome{};

        bool Packet(uint64_t& aSequence, RequestBounty& aPacket) const noexcept
        {
            if (!Claim.Valid() || aSequence == UINT64_MAX)
                return false;
            switch (Action)
            {
            case Task::Watch: aPacket.Action = Intent::Watch; break;
            case Task::Withdraw: aPacket.Action = Intent::Withdraw; break;
            case Task::Witness: aPacket.Action = Intent::Witness; break;
            case Task::Recover: aPacket.Action = Intent::Recover; break;
            case Task::Acknowledge: aPacket.Action = Intent::Acknowledge; break;
            case Task::Decline: aPacket.Action = Intent::Decline; break;
            default: return false; // Apply and None are never sent to a server.
            }
            aPacket.Claim = Claim;
            aPacket.Receipt = Receipt;
            aPacket.Detail = Outcome;
            aPacket.Sequence = ++aSequence;
            return true;
        }
    };

    Mode Policy{Mode::Observe};
    std::array<Slot, kRules> Slots{};

    [[nodiscard]] Slot* Lookup(Bounty aRule) noexcept
    {
        return QuestBase(aRule) ? &Slots[static_cast<size_t>(aRule) - 1] : nullptr;
    }

    static Command Result(const Slot& acSlot, Task aTask) noexcept
    {
        const auto& journal = acSlot.Journal;
        return {aTask, journal.Claim, journal.Receipt, journal.Outcome};
    }

    // Mutating policy or leaving explicitly cancels rather than suspending pending work.
    // A save load also forgets the character and restores the observation default.
    template <class Send> void Cancel(Mode aMode, bool aNewSave, Send&& aSend) noexcept
    {
        for (auto& slot : Slots)
        {
            const auto& journal = slot.Journal;
            if (journal.State == Stage::Watching)
                aSend(Result(slot, Task::Withdraw));
            else if (journal.Receipt && journal.State != Stage::Finished)
                aSend(Result(slot, Task::Decline));

            const Attempt prior = slot.Invoked;
            slot = {};
            if (!aNewSave)
                slot.Invoked = prior;
        }
        Policy = aNewSave ? Mode::Observe : aMode;
    }

    void Disconnected(bool aRecover) noexcept
    {
        for (auto& slot : Slots)
        {
            slot.Journal.Disconnected(aRecover && Policy != Mode::Off);
            slot.Accepted = false;
        }
    }

    Command Receive(uint64_t aNow, const NotifyBounty& acMessage, uint64_t aMembership) noexcept
    {
        auto* pSlot = Lookup(acMessage.Claim.Rule);
        if (!pSlot || Policy == Mode::Off || !acMessage.Claim.Valid())
            return {};
        auto& journal = pSlot->Journal;
        if (journal.Claim != acMessage.Claim || journal.State == Stage::Empty)
            return {};

        switch (acMessage.Action)
        {
        case Reply::Watching:
            if (!acMessage.Receipt && journal.State == Stage::Watching)
            {
                pSlot->Accepted = true;
                pSlot->Last = Reason::None;
            }
            break;
        case Reply::Offer:
            journal.Offer(aNow, acMessage.Claim, acMessage.Receipt, aMembership);
            break;
        case Reply::Grant:
            if (!journal.Recovering && !journal.Recovered && aMembership != journal.Claim.Membership)
                break;
            return Result(*pSlot, journal.Grant(aNow, acMessage.Claim, acMessage.Receipt));
        case Reply::Settled:
            if (journal.State == Stage::Finished && journal.Matches(acMessage.Claim, acMessage.Receipt) &&
                acMessage.Detail == journal.Outcome)
                pSlot->Settled = true;
            break;
        case Reply::Rejected:
            // Heartbeat rejections can cross an offer. Never undo a receipt, or lose a recoverable
            // grant because the previous connection has not timed out at the server yet.
            if (acMessage.Receipt == journal.Receipt && journal.State != Stage::Finished)
            {
                pSlot->Last = acMessage.Detail;
                if (journal.State == Stage::Watching)
                    pSlot->Accepted = false;
            }
            break;
        default: break;
        }
        return {};
    }

    template <class KeySource>
    Command Poll(uint64_t aNow, Bounty aRule, const Observation& acView, uint64_t aMembership,
                 bool aServerAllowsWrite, KeySource&& aMakeKey) noexcept
    {
        auto* pSlot = Lookup(aRule);
        if (!pSlot || Policy == Mode::Off)
            return {};

        auto& journal = pSlot->Journal;
        const auto& local = acView.Local;
        if (journal.State == Stage::Empty || journal.State == Stage::Finished)
        {
            if (!aMembership || !local.Eligible() || local.Dead || !acView.Bound())
            {
                if (journal.State == Stage::Empty)
                    pSlot->Last = !aMembership ? Reason::NoParty : acView.Block;
                return {};
            }

            Attempt claim{aRule, local.Target, acView.Actor, acView.Epoch, local.Instance, aMembership, {}};
            if (pSlot->AlreadyAttempted(claim))
                return {};
            claim.Key = aMakeKey();
            const Task start = journal.Enroll(aNow, claim, local);
            if (start != Task::Watch)
                return {};
            pSlot->Accepted = pSlot->Settled = pSlot->Dispatched = false;
            pSlot->Last = Reason::None;
            pSlot->MayApply = Policy == Mode::Allow && aServerAllowsWrite;
            return Result(*pSlot, start);
        }

        // A reconnect may reassign the exact same permanent reference. Only a previously witnessed
        // claim is allowed to take that path. Never accept another live target after an ownership swap.
        const bool recover = journal.Recovered || journal.Recovering;
        Snapshot sample = local;
        if (!acView.Bound() || (!recover && !acView.Identical(journal.Claim)))
        {
            sample.Busy = true;
            if (sample.Known && sample.Matches(journal.Claim) && journal.State != Stage::Applying)
                sample.Known = false;
            pSlot->Last = acView.Bound() ? Reason::Mismatch : acView.Block;
        }
        pSlot->MayApply &= Policy == Mode::Allow && aServerAllowsWrite;
        const Task task = journal.Step(aNow, sample, pSlot->MayApply, aMembership == journal.Claim.Membership);
        if (task == Task::Apply)
            pSlot->Invoked = journal.Claim; // latch before any call or re-entrant engine event
        return Result(*pSlot, task);
    }

    Command SkipWrite(uint64_t aNow, const Command& acCommand, const Snapshot& acFresh) noexcept
    {
        auto* pSlot = Lookup(acCommand.Claim.Rule);
        if (!pSlot || pSlot->Journal.State != Stage::Applying ||
            !pSlot->Journal.Matches(acCommand.Claim, acCommand.Receipt))
            return {};
        const Reason why = acFresh.Natural(acCommand.Claim) ? Reason::Natural : Reason::Declined;
        return Result(*pSlot, pSlot->Journal.Finish(aNow, why));
    }

    // The caller must perform one last independent read immediately before dispatch.
    [[nodiscard]] bool TakeWrite(const Command& acCommand, const Observation& acFresh, uint64_t aMembership,
                               bool aServerAllowsWrite) noexcept
    {
        auto* pSlot = Lookup(acCommand.Claim.Rule);
        if (!pSlot || !pSlot->MayApply || !aServerAllowsWrite || Policy != Mode::Allow || acCommand.Action != Task::Apply)
            return false;
        const auto& journal = pSlot->Journal;
        if (pSlot->Dispatched || journal.State != Stage::Applying || journal.Recovering ||
            !journal.Matches(acCommand.Claim, acCommand.Receipt))
            return false;

        pSlot->Dispatched = true; // a failed last check consumes this opportunity too
        return acCommand.Claim.Rule != Bounty::BQ01 && !acFresh.Local.Repeatable && acFresh.Bound() &&
               acFresh.Local.Eligible() && acFresh.Local.Dead && acFresh.Local.Matches(journal.Claim) &&
               (journal.Recovered || (aMembership == journal.Claim.Membership && acFresh.Identical(journal.Claim)));
    }
};
}
