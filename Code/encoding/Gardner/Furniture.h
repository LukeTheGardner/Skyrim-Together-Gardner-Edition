#pragma once

#include <Structs/AnimationVariables.h>
#include <Structs/AnimationGraphDescriptorManager.h>
#include <Structs/Skyrim/AnimationGraphDescriptor_Master_Behavior.h>
#include <algorithm>
#include <cmath>
#include <string_view>

namespace Gardner
{
using HumanGraph = AnimationGraphDescriptor_Master_Behavior;

inline bool MatchingGraph(const AnimationVariables& acInput, uint64_t aKey, const AnimationGraphDescriptor& acDescriptor) noexcept
{
    return aKey && aKey == acInput.GraphKey &&
           acInput.Booleans.size() == acDescriptor.BooleanLookUpTable.size() &&
           acInput.Integers.size() == acDescriptor.IntegerLookupTable.size() &&
           acInput.Floats.size() == acDescriptor.FloatLookupTable.size() &&
           std::all_of(acInput.Floats.begin(), acInput.Floats.end(), [](float value) { return std::isfinite(value); });
}

// The masks use the published graph description, never a raw offset in an actor.
struct HumanSlots
{
    size_t Booleans{}, Integers{}, Floats{};
    size_t Furniture{}, Sitting{}, Riding{}, Moving{};
    size_t Speed{}, Sampled{}, Damped{}, Turn{};

    HumanSlots() noexcept
    {
        const auto* pGraph = AnimationGraphDescriptorManager::Get().GetDescriptor(HumanGraph::m_key);
        if (!pGraph)
            return;
        const auto& ids = pGraph->BooleanLookUpTable;
        Booleans = ids.size();
        Integers = pGraph->IntegerLookupTable.size();
        Floats = pGraph->FloatLookupTable.size();
        Furniture = std::find(ids.begin(), ids.end(), HumanGraph::kFurniture) - ids.begin();
        Sitting = std::find(ids.begin(), ids.end(), HumanGraph::kSitting) - ids.begin();
        Riding = std::find(ids.begin(), ids.end(), HumanGraph::kRiding) - ids.begin();
        Moving = std::find(ids.begin(), ids.end(), HumanGraph::kGraphMoving) - ids.begin();
        const auto& values = pGraph->FloatLookupTable;
        const auto index = [&](uint32_t aKey) { return std::find(values.begin(), values.end(), aKey) - values.begin(); };
        Speed = index(HumanGraph::kGraphSpeed);
        Sampled = index(HumanGraph::kGraphSampled);
        Damped = index(HumanGraph::kGraphDamped);
        Turn = index(HumanGraph::kGraphTurn);
    }
    bool Valid(const AnimationVariables& acInput) const noexcept
    {
        return acInput.GraphKey == HumanGraph::m_key && Sitting < Booleans && Riding < Booleans && Furniture < Booleans &&
               acInput.Booleans.size() == Booleans && acInput.Integers.size() == Integers && acInput.Floats.size() == Floats;
    }
};

inline const HumanSlots& Slots() noexcept
{
    static const HumanSlots slots;
    return slots;
}

enum class Pose { Unknown, Free, Working, Seated, Mounted };

inline Pose ReadPose(const AnimationVariables& acInput) noexcept
{
    if (acInput.GraphKey != HumanGraph::m_key)
        return Pose::Unknown;
    const auto& slots = Slots();
    if (!slots.Valid(acInput))
        return Pose::Unknown;
    if (acInput.Booleans[slots.Riding])
        return Pose::Mounted;
    if (acInput.Booleans[slots.Sitting])
        return Pose::Seated;
    return acInput.Booleans[slots.Furniture] ? Pose::Working : Pose::Free;
}

inline bool HasMotionSlots(const AnimationVariables& acInput) noexcept
{
    const auto& slots = Slots();
    return ReadPose(acInput) == Pose::Free && slots.Moving < slots.Booleans && slots.Speed < slots.Floats &&
           slots.Sampled < slots.Floats && slots.Damped < slots.Floats && slots.Turn < slots.Floats;
}

inline bool MovingOnFoot(const AnimationVariables& acInput) noexcept
{
    const auto& s = Slots();
    return HasMotionSlots(acInput) && (acInput.Floats[s.Speed] >= 45.f || acInput.Floats[s.Sampled] >= 45.f);
}

inline bool SettleFeet(AnimationVariables& aInput) noexcept
{
    if (!HasMotionSlots(aInput))
        return false;
    const auto& s = Slots();
    aInput.Booleans[s.Moving] = false;
    aInput.Floats[s.Speed] = aInput.Floats[s.Sampled] = aInput.Floats[s.Damped] = aInput.Floats[s.Turn] = 0.f;
    return true;
}

inline bool AtStation(Pose aPose) noexcept
{
    return aPose == Pose::Working || aPose == Pose::Seated;
}

inline bool HoldStation(Pose aFirst, Pose aSecond, float aSnapshotDistance, float aLocalError) noexcept
{
    return AtStation(aFirst) && aFirst == aSecond && aSnapshotDistance >= 0.f && aSnapshotDistance <= 4.f &&
           aLocalError >= 0.f && aLocalError <= 16.f;
}

inline bool SeatEvent(std::string_view aEvent) noexcept
{
    return aEvent.starts_with("IdleChair") || aEvent.starts_with("IdleJarlChair") ||
           aEvent.starts_with("IdleSitCrossLegged") || aEvent.starts_with("IdleSitLedge");
}

inline bool WorkEvent(std::string_view aEvent) noexcept
{
    return aEvent.starts_with("IdleBlackSmith") || aEvent.starts_with("IdleHammer");
}

inline bool StationEntry(std::string_view aEvent) noexcept
{
    return (SeatEvent(aEvent) || WorkEvent(aEvent)) && aEvent.find("Enter") != std::string_view::npos;
}
}
