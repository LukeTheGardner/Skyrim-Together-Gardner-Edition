#pragma once

#include <Gardner/GeneratedMissions.h>
#include <Gardner/GeneratedRecall.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <map>
#include <span>
#include <tuple>
#include <vector>

// Read-only comparison. Only the established StepService can actually take an offered step.
// An observation never constitutes an offer and a missing observation is never a negative answer.
namespace Gardner::Missions
{
inline constexpr uint32_t Running = 1, Completed = 2, Failed = 4, Accepted = 8, Tracked = 16, Scene = 32, Busy = 64;
inline constexpr uint32_t Blade = 0x32926, Embassy = 0x35D5F, Wall = 0x36192, Meadery = 0x2154F, Barrow = 0x04018B15;
inline constexpr uint64_t kFresh = 12000, kActionAge = 2600;
inline constexpr size_t kCount = std::size(Catalog);
// The installed catalog has objective IDs 0..4102. On the matching-build wire,
// open IDs sort first and failed IDs have bit 15 set. Reject unknown wider IDs.
inline constexpr uint16_t kFailedGoal = 0x8000;

[[nodiscard]] inline const Entry* Find(uint32_t aQuest) noexcept
{
    const auto* p = std::lower_bound(std::begin(Catalog), std::end(Catalog), aQuest,
                                     [](const Entry& acEntry, uint32_t aId) { return acEntry.Quest < aId; });
    return p != std::end(Catalog) && p->Quest == aQuest ? p : nullptr;
}

struct State
{
    uint16_t Current{};
    uint32_t Flags{}, Round{};
    std::vector<uint16_t> Done{}, Goals{}, FailedGoals{};

    bool operator==(const State&) const noexcept = default;
    [[nodiscard]] bool Has(uint16_t aStage) const noexcept { return std::binary_search(Done.begin(), Done.end(), aStage); }
    [[nodiscard]] bool Open() const noexcept { return (Flags & Running) && !(Flags & (Completed | Failed)); }
    [[nodiscard]] bool Started() const noexcept { return Open() && (Flags & Accepted); }
    [[nodiscard]] bool Relevant() const noexcept { return (Flags & (Running | Completed | Failed)) || Current || !Done.empty(); }
    [[nodiscard]] bool SameStory(const State& acOther) const noexcept
    {
        return Current == acOther.Current && Round == acOther.Round && Done == acOther.Done && Goals == acOther.Goals &&
               FailedGoals == acOther.FailedGoals &&
               ((Flags ^ acOther.Flags) & (Running | Completed | Failed | Accepted)) == 0;
    }
};

struct Sample
{
    State Value{};
    uint64_t At{}, Since{};
    unsigned Looks{};

    void Observe(State aValue, uint64_t aNow) noexcept
    {
        if (!Fresh(aNow, kActionAge) || Value != aValue)
        {
            Since = aNow;
            Looks = 1;
        }
        else if (aNow > At && Looks < 3)
            ++Looks;
        Value = std::move(aValue);
        At = aNow;
    }

    [[nodiscard]] bool Fresh(uint64_t aNow, uint64_t aMax = kFresh) const noexcept
    {
        return Looks && aNow >= At && aNow - At <= aMax;
    }

    [[nodiscard]] bool Settled(uint64_t aNow) const noexcept
    {
        return Looks >= 2 && Fresh(aNow, kActionAge) && aNow >= Since + 450;
    }
};

// Sequence is per packet, not per row. Each row is complete, so gaps can never
// be mistaken for stage deltas. A gap still invalidates every old comparison.
struct Peer
{
    uint64_t Membership{}, Epoch{}, Sequence{};
    std::map<uint32_t, Sample> Quests{};

    [[nodiscard]] bool Begin(uint64_t aMember, uint64_t aEpoch, uint64_t aSequence) noexcept
    {
        if (!aMember || !aEpoch || !aSequence ||
            std::tie(aMember, aEpoch, aSequence) <= std::tie(Membership, Epoch, Sequence))
            return false;
        if (aMember != Membership || aEpoch != Epoch || aSequence != Sequence + 1)
            Quests.clear();
        Membership = aMember;
        Epoch = aEpoch;
        Sequence = aSequence;
        return true;
    }
};

enum class Difference : uint8_t
{
    None,
    LocalAcceptance,
    PeerAcceptance,
    DifferentRun,
    DifferentHistory,
    DifferentGoals,
    LocalFinished,
    PeerFinished,
    VisitVillage,
    WaitInVillage,
    MoundFirst,
    PastFight,
    Attic,
    Cellar,
    Entrance,
    UseExit
};

// Never order two quests by currentStage. Branches, stopped jobs, new rounds and
// objective fragments have independent meanings. The two sides deliberately need
// not take the same action.
[[nodiscard]] inline Difference Compare(uint32_t aQuest, const State& a, const State& b) noexcept
{
    using D = Difference;
    if (a.Round != b.Round)
        return D::DifferentRun;
    if (a.SameStory(b))
        return D::None;
    if (a.Flags & (Completed | Failed) || b.Flags & (Completed | Failed))
    {
        if (a.Open() != b.Open())
            return a.Open() ? D::PeerFinished : D::LocalFinished;
        return D::DifferentHistory;
    }
    if (aQuest == Blade && a.Open() && b.Open())
    {
        if (!a.Has(10) && a.Has(5) && a.Current == 5 && b.Has(10))
            return D::Attic;
        if (a.Has(50) && !a.Has(65) && !a.Has(75) && a.Current >= 50 && a.Current < 70)
        {
            if (b.Has(150))
                return D::PastFight;
            if (b.Has(75))
                return D::MoundFirst;
            if (b.Has(65))
                return D::VisitVillage;
        }
        if (a.Has(65) && !a.Has(75) && b.Has(50) && !b.Has(65) && !b.Has(75) && b.Current < 70)
            return D::WaitInVillage;
    }
    if (a.Started() != b.Started())
        return b.Started() ? D::LocalAcceptance : D::PeerAcceptance;
    if (a.Started() && b.Started())
    {
        if (aQuest == Meadery && a.Current == 30 && a.Has(30) && !a.Has(40) && b.Has(40))
            return D::Cellar;
        if (aQuest == Wall && a.Has(60) && !a.Has(110) && !a.Has(140) && a.Current < 110 && b.Has(110))
            return D::Entrance;
        if (aQuest == Barrow && a.Has(30) && !a.Has(50) && a.Current < 50 && b.Has(50))
            return D::UseExit;
    }
    if (a.Current != b.Current || a.Done != b.Done || (a.Flags & Running) != (b.Flags & Running))
        return D::DifferentHistory;
    return D::DifferentGoals;
}

[[nodiscard]] inline const Plain* Reviewed(uint32_t aQuest, uint16_t aStage) noexcept
{
    for (const auto& rule : CatchUps)
        if (rule.Quest == aQuest && rule.Stage == aStage)
            return &rule;
    return nullptr;
}

[[nodiscard]] inline const RecallRule* Manual(uint32_t aQuest, uint16_t aStage) noexcept
{
    for (const auto& rule : Recoverable)
        if (rule.Quest == aQuest && rule.Stage == aStage)
            return &rule;
    return nullptr;
}

template<class Rule>
[[nodiscard]] inline bool VerifiedGoals(const Rule& acRule, const State& a, const State& b) noexcept
{
    // A failed objective can disappear from the open list just like a successful
    // hand-in. Neither a retained line nor a server recovery can resolve that.
    if (!a.FailedGoals.empty() || !b.FailedGoals.empty())
        return false;
    auto goals = a.Goals;
    const auto has = [&](uint16_t aGoal) { return std::binary_search(goals.begin(), goals.end(), aGoal); };
    if (!has(acRule.Required) || (acRule.Also && !has(acRule.Also)) || (acRule.Next && has(acRule.Next)))
        return false;
    if (acRule.Removed)
        std::erase(goals, acRule.Removed);
    if (acRule.Next)
        goals.insert(std::lower_bound(goals.begin(), goals.end(), acRule.Next), acRule.Next);
    return goals == b.Goals;
}

// A missing bit alone cannot determine a predecessor. Only a strict one-stage
// extension of a running, accepted, nonrepeating quest can request its original
// dialogue record. This test does not authorize applying a stage.
[[nodiscard]] inline uint16_t SingleGap(uint32_t aQuest, const Sample& acLocal, const Sample& acPeer, uint64_t aNow) noexcept
{
    const auto* pQuest = Find(aQuest);
    if (!pQuest || !pQuest->Once || pQuest->Repeats || !acLocal.Settled(aNow) || !acPeer.Settled(aNow))
        return 0;
    const auto& a = acLocal.Value;
    const auto& b = acPeer.Value;
    if (!a.Started() || !b.Started() || a.Round || b.Round || ((a.Flags | b.Flags) & (Scene | Busy)) ||
        a.Goals.empty() || a.Done.empty() || !a.Has(a.Current) || a.Has(b.Current) || !b.Has(b.Current) ||
        b.Done.size() != a.Done.size() + 1 || !std::includes(b.Done.begin(), b.Done.end(), a.Done.begin(), a.Done.end()))
        return 0;
    const auto* rule = Manual(aQuest, b.Current);
    return rule && rule->Before == a.Current && VerifiedGoals(*rule, a, b) ? b.Current : 0;
}

// A retained, single-stage dialogue can be considered only after normal StepService
// checks have found a legal local way. Require exact history on both sides and
// precisely the open-objective change in the reviewed fragment. An extra difference vetoes it.
[[nodiscard]] inline bool Matches(const Plain& acRule, uint32_t aSpeaker, std::span<const uint16_t> aBefore,
                                  const Sample& acLocal, const Sample& acPeer, uint64_t aNow) noexcept
{
    const Entry* pQuest = Find(acRule.Quest);
    if (!pQuest || !pQuest->Once || pQuest->Repeats || !acLocal.Settled(aNow) || !acPeer.Settled(aNow))
        return false;
    const auto& a = acLocal.Value;
    const auto& b = acPeer.Value;
    if (!a.Started() || !b.Started() || a.Round || b.Round || ((a.Flags | b.Flags) & (Scene | Busy)) ||
        a.Current != acRule.Before || b.Current != acRule.Stage || !a.Has(acRule.Before) || a.Has(acRule.Stage) ||
        !b.Has(acRule.Stage) || !aSpeaker || aSpeaker != acRule.Speaker || a.Goals.empty() ||
        b.Done.size() != a.Done.size() + 1 || !std::binary_search(aBefore.begin(), aBefore.end(), acRule.Before) ||
        !std::includes(a.Done.begin(), a.Done.end(), aBefore.begin(), aBefore.end()) ||
        !std::includes(b.Done.begin(), b.Done.end(), a.Done.begin(), a.Done.end()))
        return false;
    // The original offer projects only the marks known to Story. The snapshots
    // above compare ALL visited stages. Every unrelated open goal must survive.
    return VerifiedGoals(acRule, a, b);
}

// Each page is independently meaningful. Always reserve room for old rows even
// during continuous activity. A failed send leaves the dirty marks intact.
struct Schedule
{
    struct Slot
    {
        uint64_t Sent{};
        bool Dirty{}, SentOnce{};
    };
    std::array<Slot, kCount> Slots{};
    size_t Cursor{}, Priority{};

    template <class Period>
    [[nodiscard]] std::vector<size_t> Due(uint64_t aNow, size_t aLimit, Period aPeriod) noexcept
    {
        std::vector<size_t> out;
        if (!aLimit)
            return out;
        enum Tier : uint8_t { Skip, Ordinary, ActiveRow, Changed, Window };
        std::array<Tier, kCount> due{};
        out.reserve(std::min(kCount, aLimit));
        for (size_t i = 0; i < kCount; ++i)
        {
            const uint64_t period = aPeriod(i);
            const auto& slot = Slots[i];
            if (!period || (slot.SentOnce && !slot.Dirty && aNow >= slot.Sent && aNow - slot.Sent < period))
                continue;
            // Only a handful of reviewed dialogue or route windows are sampled
            // at 500 ms. Reserve bandwidth for these even on all-active saves.
            due[i] = period <= 500 ? Window : slot.Dirty ? Changed : period <= 1500 ? ActiveRow : Ordinary;
        }
        const auto take = [&](size_t i)
        {
            out.push_back(i);
            due[i] = Skip;
        };
        for (auto tier : {Window, Changed, ActiveRow})
        {
            const size_t base = Priority;
            for (size_t off = 0; off < kCount && out.size() < aLimit / 2; ++off)
            {
                const size_t i = (base + off) % kCount;
                if (due[i] == tier)
                {
                    take(i);
                    Priority = (i + 1) % kCount;
                }
            }
        }
        for (size_t visited = 0; visited < kCount && out.size() < aLimit; ++visited)
        {
            const size_t i = Cursor;
            Cursor = (Cursor + 1) % kCount;
            if (due[i])
                take(i);
        }
        return out;
    }
};
}
