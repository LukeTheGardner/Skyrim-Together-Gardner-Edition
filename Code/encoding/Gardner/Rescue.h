#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace Gardner
{
// The plain healing potions of the base game, weakest first. The dose is fixed by this protocol,
// whichever of them is spent. No message carries an arbitrary item or health value.
inline constexpr std::array<uint32_t, 6> kRescuePotions{0x3EADD, 0x3EADE, 0x3EADF, 0x3EAE3, 0x39BE4, 0x39BE5};

// The place in this list, or its size for every other item.
constexpr size_t RescuePotion(uint32_t aBase) noexcept
{
    return static_cast<size_t>(std::find(kRescuePotions.begin(), kRescuePotions.end(), aBase) - kRescuePotions.begin());
}

inline constexpr uint64_t kRescueWindow = 30000, kRescueMargin = 5000, kRescueLease = 2000;

enum class RescueAction : uint8_t
{
    None, Down, Heartbeat, Window, Claim, Check, Armed, Spend, Spent, Apply, Standing, Cancel, Closed, Saved
};

struct RescueSignal
{
    RescueAction Action{};
    uint32_t Target{}, Actor{}, Epoch{};
    uint64_t Cycle{}, Membership{};
    uint32_t Helper{}, HelperActor{}, HelperEpoch{};
    uint64_t HelperMembership{}, Consent{}, Deadline{};

    bool operator==(const RescueSignal&) const noexcept = default;
    bool SameDown(const RescueSignal& rhs) const noexcept
    {
        return Target && Cycle && Epoch && Membership && Target == rhs.Target && Actor == rhs.Actor &&
               Epoch == rhs.Epoch && Cycle == rhs.Cycle && Membership == rhs.Membership;
    }
    bool SameWindow(const RescueSignal& rhs) const noexcept
    {
        return SameDown(rhs) && Deadline && Deadline == rhs.Deadline && Helper && Helper != Target &&
               HelperEpoch && HelperMembership && Helper == rhs.Helper && HelperActor == rhs.HelperActor &&
               HelperEpoch == rhs.HelperEpoch && HelperMembership == rhs.HelperMembership;
    }
    bool SameClaim(const RescueSignal& rhs) const noexcept
    {
        return SameWindow(rhs) && Consent && Consent == rhs.Consent;
    }
    bool TimeLeft(uint64_t now, uint64_t margin = 0) const noexcept
    {
        return now && Deadline > now && Deadline - now <= kRescueWindow + 500 && Deadline - now > margin;
    }
};

inline bool RescueRange(float squared) noexcept
{
    return std::isfinite(squared) && squared >= 0.f && squared <= 200.f * 200.f;
}

inline float RescueHealth(float maximum) noexcept
{
    return std::isfinite(maximum) && maximum > 0.f ? std::min(maximum, std::max(maximum * .25f, 25.f)) : 0.f;
}

// One server decision per player down cycle. Never re-elect a helper after a possible spend.
// Ownership, location, current membership and sender are checked separately by PlayerService.
struct RescueDecision
{
    RescueSignal Winner{};
    uint64_t LastPulse{}, ReservedAt{};
    RescueAction Phase{};

    bool Live(uint64_t now, uint64_t deadline) const noexcept
    {
        return LastPulse && now >= LastPulse && now - LastPulse <= 2000 && now < deadline &&
               ((Phase != RescueAction::Check && Phase != RescueAction::Spend) ||
                (now >= ReservedAt && now - ReservedAt < kRescueLease));
    }
    // The helper must stay close until the payment is authorized, and checks that again before
    // paying. From then on only the target can end the rescue. The potion is already gone.
    bool NeedsHelper() const noexcept { return Phase == RescueAction::Check; }
    bool Reserve(const RescueSignal& claim, uint64_t now) noexcept
    {
        if (Phase != RescueAction::None || claim.Action != RescueAction::Claim || !claim.SameClaim(claim) || !claim.TimeLeft(now, kRescueMargin) ||
            !Live(now, claim.Deadline))
            return false;
        Winner = claim;
        ReservedAt = now;
        Phase = RescueAction::Check;
        return true;
    }
    bool Advance(const RescueSignal& reply, uint64_t now) noexcept
    {
        if (!Winner.SameClaim(reply) || !Live(now, Winner.Deadline))
            return false;
        if (Phase == RescueAction::Check && reply.Action == RescueAction::Armed && Winner.TimeLeft(now, kRescueMargin))
            Phase = RescueAction::Spend;
        else if (Phase == RescueAction::Spend && reply.Action == RescueAction::Spent && Winner.TimeLeft(now, 3000))
            Phase = RescueAction::Apply;
        else if (Phase == RescueAction::Apply && reply.Action == RescueAction::Standing)
            Phase = RescueAction::Saved;
        else
            return false;
        return true;
    }
};
}
