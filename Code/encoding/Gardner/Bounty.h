#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <TiltedCore/Buffer.hpp>
#include <Structs/GameId.h>

namespace Gardner
{
// Only these Skyrim.esm records are reviewed. No packet carries a requested stage.
enum class Bounty : uint8_t { None, BQ01, BQ02, BQ03, BQ04 };
constexpr size_t kRules = 4;
constexpr std::array<uint32_t, kRules> kQuestIds{0x95125, 0xBD77F, 0xBD78C, 0xCBA9A};
constexpr uint32_t kTargetAlias = 7;
constexpr uint16_t kKillObjective = 10;
constexpr uint16_t kAfterKill = 100;
constexpr uint16_t kTurnIn = 200;
constexpr uint64_t kWatchMs = 3500;
constexpr uint64_t kLocationMs = 3000;
constexpr uint64_t kImpactMs = 6000;
constexpr uint64_t kWitnessMs = 8000;
constexpr uint64_t kRecoveryMs = 120000;
constexpr float kParticipationRadius = 2048.f;

enum class Intent : uint8_t { Watch, Withdraw, Witness, Recover, Acknowledge, Decline };
enum class Reply : uint8_t { Watching, Offer, Grant, Settled, Rejected };
enum class Reason : uint8_t
{
    None, Disabled, Unreviewed, NoParty, NoCharacter, NoTarget, Mismatch, NotAlive, TooFar,
    WrongCell, Stale, NoImpact, NoSpace, NotEarned, Loading, Incompatible, Natural, Observed,
    Applied, Unconfirmed, Superseded, NotReady, Declined
};

[[nodiscard]] constexpr uint32_t QuestBase(Bounty aRule) noexcept
{
    const size_t index = static_cast<size_t>(aRule);
    return index && index <= kRules ? kQuestIds[index - 1] : 0;
}

[[nodiscard]] constexpr bool Fresh(uint64_t aNow, uint64_t aWhen, uint64_t aWindow) noexcept
{
    return aWhen != 0 && aWhen <= aNow && aNow - aWhen < aWindow;
}

struct Capability
{
    uint64_t Low{};
    uint64_t High{};
    bool operator==(const Capability&) const noexcept = default;
};

struct Attempt
{
    Bounty Rule{};
    GameId Target{};
    uint32_t Actor{};
    uint32_t Epoch{};
    uint32_t Instance{};
    uint64_t Membership{};
    Capability Key{};

    bool operator==(const Attempt&) const noexcept = default;
    [[nodiscard]] bool Valid() const noexcept
    {
        return QuestBase(Rule) && Target.ModId != UINT32_MAX && Target.BaseId && Target.BaseId != 0x14 &&
               Target.BaseId <= 0xFFFFFF && Epoch && Instance != UINT32_MAX && Membership && Key.High && Key.Low;
    }
    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;
    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;
};

struct Location
{
    GameId Cell{};
    GameId World{};
    float X{}, Y{}, Z{};
    uint64_t Received{};
};

[[nodiscard]] inline Reason InRange(const Location& acPlayer, const Location& acTarget, uint64_t aNow) noexcept
{
    if (!Fresh(aNow, acPlayer.Received, kLocationMs) || !Fresh(aNow, acTarget.Received, kLocationMs))
        return Reason::Stale;
    if (!acPlayer.Cell || !acTarget.Cell || acPlayer.World != acTarget.World ||
        (!acPlayer.World && acPlayer.Cell != acTarget.Cell))
        return Reason::WrongCell;

    const float dx = acPlayer.X - acTarget.X;
    const float dy = acPlayer.Y - acTarget.Y;
    const float dz = acPlayer.Z - acTarget.Z;
    const float distance = dx * dx + dy * dy + dz * dz;
    return std::isfinite(distance) && distance <= kParticipationRadius * kParticipationRadius ? Reason::None : Reason::TooFar;
}

// A locally read attempt. The engine adapter must validate native calls before setting Known.
struct Snapshot
{
    bool Known{};
    bool Running{};
    bool Completed{};
    bool Failed{};
    bool Busy{};
    bool Prerequisite{};
    bool Displayed{};
    bool ObjectiveDone{};
    bool ObjectiveFailed{};
    bool KillDone{};
    bool TurnedIn{};
    bool Dead{};
    bool Repeatable{};
    uint16_t Stage{};
    uint32_t Instance{};
    GameId Target{};

    [[nodiscard]] bool Eligible() const noexcept
    {
        return Known && Running && !Completed && !Failed && !Busy && Prerequisite && Displayed &&
               !ObjectiveDone && !ObjectiveFailed && !KillDone && !TurnedIn && Stage == kKillObjective &&
               Instance != UINT32_MAX && Target.BaseId && Target.BaseId != 0x14 && Target.ModId != UINT32_MAX;
    }

    [[nodiscard]] bool Matches(const Attempt& acAttempt) const noexcept
    {
        return acAttempt.Valid() && Known && Instance == acAttempt.Instance && Target == acAttempt.Target;
    }

    [[nodiscard]] bool Natural(const Attempt& acAttempt) const noexcept
    {
        return Matches(acAttempt) && !Failed && !ObjectiveFailed && (ObjectiveDone || KillDone || TurnedIn || Completed);
    }
};
}
