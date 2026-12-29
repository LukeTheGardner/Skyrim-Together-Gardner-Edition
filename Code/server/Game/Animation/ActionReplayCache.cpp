#include "ActionReplayCache.h"
#include <Game/Animation/AnimationEventLists.h>
#include <optional>
#include <Gardner/Furniture.h>

void ActionReplayCache::SeedStation(const ActionEvent& acAction) noexcept
{
    const auto pose = Gardner::ReadPose(acAction.Variables);
    const bool matching = (pose == Gardner::Pose::Working && Gardner::WorkEvent(acAction.EventName)) ||
                          (pose == Gardner::Pose::Seated && Gardner::SeatEvent(acAction.EventName));
    if (!matching || !FindInstantCounterpartForAction(acAction.EventName))
        return;
    // Keep just the approved idle and current pose. No prior target, combat action or actor flags.
    auto& initial = m_actions.emplace_back();
    initial.EventName = acAction.EventName;
    initial.Variables = acAction.Variables;
}

ActionReplayChain ActionReplayCache::FormRefinedReplayChain(const AnimationVariables* apState) const noexcept
{
    // Preparing a late join must not rewrite the cache for the next observer.
    auto copy = *this;
    const bool reset = copy.RefineReplayCache();
    ActionReplayChain chain;
    chain.ResetAnimationGraph = reset;
    const auto pose = apState ? Gardner::ReadPose(*apState) : Gardner::Pose::Unknown;
    bool hasEntry = false;
    for (size_t i = reset ? 1 : 0; i < copy.m_actions.size(); ++i)
    {
        auto& action = copy.m_actions[i];
        if (Gardner::StationEntry(action.EventName))
        {
            if (pose == Gardner::Pose::Free || pose == Gardner::Pose::Mounted ||
                (pose == Gardner::Pose::Seated && Gardner::WorkEvent(action.EventName)) ||
                (pose == Gardner::Pose::Working && Gardner::SeatEvent(action.EventName)))
                continue;
            if (hasEntry && !chain.Actions.empty() && chain.Actions.back().EventName == action.EventName)
                continue;
            hasEntry = true;
            if (Gardner::AtStation(pose))
                action.Variables = *apState;
        }
        chain.Actions.push_back(std::move(action));
    }

    // The chair entry may predate discovery. Never guess a workbench, bed or mount.
    if (!reset && !hasEntry && chain.Actions.empty() && pose == Gardner::Pose::Seated &&
        apState->Booleans[Gardner::Slots().Furniture])
    {
        auto& entry = chain.Actions.emplace_back();
        entry.EventName = "IdleChairEnterInstant";
        entry.Variables = *apState;
    }
    return chain;
}

void ActionReplayCache::AppendAll(const Vector<ActionEvent>& acActions) noexcept
{
    for (const auto& action : acActions)
    {
        if (ShouldIgnoreAction(action))
            continue;
        m_actions.push_back(action);
    }

    if (m_actions.size() > kReplayCacheMaxSize)
        m_actions.erase(m_actions.begin(), m_actions.end() - kReplayCacheMaxSize);
}

bool ActionReplayCache::RefineReplayCache() noexcept
{
    int32_t dropAllUpToIndex = -1;

    for (int32_t i = static_cast<int32_t>(m_actions.size()) - 1; i >= 0; --i)
    {
        ActionEvent& action = m_actions[i];

        // Instant counterparts of actions are highly preferred for animation replay
        if (auto instantAnimName = FindInstantCounterpartForAction(action.EventName))
        {
            action.EventName = String{*instantAnimName};
            action.TargetEventName = String{*instantAnimName};
            action.ActionId = 0;
            action.IdleId = 0;
        }

        if (IsExitAction(action))
        {
            // An "exit" action is found, meaning the actor has likely returned to its root/normal
            // state, and the clients should reset the animation state before running replay
            dropAllUpToIndex = i;
            break;
        }
    }

    if (dropAllUpToIndex == -1)
        return false;

    m_actions.erase(m_actions.begin(), m_actions.begin() + dropAllUpToIndex);
    return true;
}

bool ActionReplayCache::IsExitAction(const ActionEvent& acAction) noexcept
{
    if (AnimationEventLists::kExitSpecial.contains(acAction.EventName))
        return true;

    // Not found in special exit actions, let's check the suffix
    const String& originalName = acAction.EventName;
    String lowercaseName{acAction.EventName};
    std::transform(originalName.begin(), originalName.end(), lowercaseName.begin(),
                   [](unsigned char c) { return std::tolower(c); });

    return lowercaseName.starts_with("idle") &&
           (lowercaseName.ends_with("exit") || lowercaseName.ends_with("exitstart"));
}

bool ActionReplayCache::ShouldIgnoreAction(const ActionEvent& acAction) noexcept
{
    return AnimationEventLists::kIgnore.contains(acAction.EventName);
}

std::optional<std::string_view> ActionReplayCache::FindInstantCounterpartForAction(std::string_view aAction) noexcept
{
    auto it = AnimationEventLists::kIdleToInstant.find(aAction);
    if (it == AnimationEventLists::kIdleToInstant.end())
        return std::nullopt;

    auto& [_, instantAnimationName] = *it;
    if (!instantAnimationName.empty())
    {
        return {instantAnimationName};
    }
    return std::nullopt;
}

void ActionReplayCache::Clear() noexcept
{
    m_actions.clear();
}
