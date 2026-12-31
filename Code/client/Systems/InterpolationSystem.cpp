#include <TiltedOnlinePCH.h>

#include <Systems/InterpolationSystem.h>
#include <Components.h>
#include <Gardner/Furniture.h>

#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <AI/AIProcess.h>
#include <Misc/MiddleProcess.h>

#include <Games/References.h>
#include <Games/ActorExtension.h>
#include <World.h>

namespace
{
// Past the newest snapshot the actor keeps moving for at most this long, then holds still until data arrives
constexpr double cMaxExtrapolation = 150.0;
// Consecutive snapshots further apart than this are a teleport, not movement to interpolate across
constexpr float cTeleportDistance = 1024.f;
// In units per ms. A dragon in flight gets to 7.4, and no fall is long enough for more than this. Two snapshots that are even
// further apart have a gap between them that their ticks do not show, and carrying on like that would throw the actor away.
constexpr double cMaxExtrapolatedSpeed = 10.0;
// Larger corrections snap instead of sliding the actor into place
constexpr float cMaxPositionCorrection = 256.f;
// Time constant of the correction fading out, ~95% of it is gone after three times this
constexpr double cPositionCorrectionTime = 50.0;
constexpr size_t cMaxTimePoints = 64;

void Walk(Actor* apActor, InterpolationComponent& aInterpolationComponent, const bool aStill, const bool aWalking) noexcept
{
    if (const char* pName = aInterpolationComponent.Halt.Set(aStill, aWalking))
    {
        BSFixedString event(pName);
        apActor->SendAnimationEvent(&event);
    }
}
} // namespace

void InterpolationSystem::Update(Actor* apActor, InterpolationComponent& aInterpolationComponent, const double aNow) noexcept
{
    auto& clock = aInterpolationComponent.Clock;
    const double cDeltaTime = clock.Advance(aNow);

    // Also while there is nothing to show yet, or nothing any more
    auto& away = aInterpolationComponent.SentAway;
    const uint32_t cSpace = apActor && apActor->parentCell ? (apActor->GetWorldSpace() ? apActor->GetWorldSpace()->formID : apActor->parentCell->formID) : 0;
    if (apActor && !apActor->GetExtension()->IsPlayer())
    {
        const auto before = away;
        const auto order = apActor->GetExtension()->MoveQueue.Take();
        away.Hear(order, aNow);
        if (away.Known != before.Known || away.Doubt != before.Doubt || away.Since != before.Since)
            spdlog::info("Move {} of copy {:X}: this save has another place {}, {} {} {} in {:X}, sent back {}, shown in {:X}", order.Number, apActor->formID,
                         away.Known, away.X, away.Y, away.Z, away.Space, away.Doubt, away.ShownSpace);
    }

    auto& movements = aInterpolationComponent.TimePoints;

    if (movements.size() < 2)
    {
        if (apActor && !movements.empty() && !apActor->GetExtension()->IsPlayer() && !apActor->IsInCombat() &&
            clock.GetRenderTick() > static_cast<double>(movements.front().Tick) + 450.0 && Gardner::MovingOnFoot(movements.front().Variables))
        {
            auto resting = movements.front().Variables;
            Gardner::SettleFeet(resting);
            apActor->LoadAnimationVariables(resting);
            Walk(apActor, aInterpolationComponent, true, true);
        }
        return;
    }

    const double cRenderTick = clock.GetRenderTick();

    while (movements.size() > 2)
    {
        const auto& second = *(++movements.begin());
        if (cRenderTick >= static_cast<double>(second.Tick))
            movements.pop_front();
        else
            break;
    }

    const auto& first = *(movements.begin());
    const auto& second = *(++movements.begin());

    const auto tickDelta = static_cast<double>(second.Tick - first.Tick);
    const bool cIsTeleport = glm::distance(first.Position, second.Position) > cTeleportDistance;

    glm::vec3 position{};
    auto delta = 1.f;
    bool isExtrapolating = false;

    if (cRenderTick <= static_cast<double>(second.Tick))
    {
        if (tickDelta > 0.0)
            delta = static_cast<float>(std::clamp((cRenderTick - static_cast<double>(first.Tick)) / tickDelta, 0.0, 1.0));

        // Stay at the old position until the teleport happens
        if (cIsTeleport && delta < 1.f)
            delta = 0.f;

        position = TiltedPhoques::Lerp(first.Position, second.Position, delta);
    }
    else
    {
        // The next snapshot is late, keep going the way the actor was moving rather than freezing it
        position = second.Position;

        if (!cIsTeleport && tickDelta > 0.0 && glm::distance(first.Position, second.Position) <= cMaxExtrapolatedSpeed * tickDelta)
        {
            const double cExtrapolationTime = std::min(cRenderTick - static_cast<double>(second.Tick), cMaxExtrapolation);
            position = TiltedPhoques::Lerp(first.Position, second.Position, static_cast<float>(1.0 + cExtrapolationTime / tickDelta));
            isExtrapolating = true;
        }
    }

    auto& positionError = aInterpolationComponent.PositionError;

    // The late snapshot arrived, so the actor is no longer where extrapolation put it
    if (aInterpolationComponent.HasNewTimePoint && aInterpolationComponent.IsExtrapolating)
        positionError = aInterpolationComponent.Position - position;

    if (cIsTeleport || glm::length(positionError) > cMaxPositionCorrection)
        positionError = {};
    else
        positionError *= static_cast<float>(std::exp(-cDeltaTime / cPositionCorrectionTime));

    aInterpolationComponent.HasNewTimePoint = false;
    aInterpolationComponent.IsExtrapolating = isExtrapolating;
    aInterpolationComponent.Position = position + positionError;

    // Don't try to move a null actor
    if (!apActor)
        return;

    const bool knew = away.Known;
    away.Look(apActor->position.x, apActor->position.y, apActor->position.z, cSpace, aNow);
    if (away.Known && !knew)
        spdlog::info("This save has another place for copy {:X}: {} {} {} in {:X}", apActor->formID, away.X, away.Y, away.Z, away.Space);

    // Let a stable furniture animation control the root between fresh samples.
    // Continual rotation and controller resets fight the smith's hammer stroke.
    const auto pose = Gardner::ReadPose(second.Variables);
    if (Gardner::AtStation(pose) && Gardner::HoldStation(Gardner::ReadPose(first.Variables), pose,
            glm::distance(first.Position, second.Position), glm::distance(glm::vec3(apActor->position), second.Position)))
    {
        aInterpolationComponent.Stride = {};
        aInterpolationComponent.Halt = {};
        const bool preserveSeat = pose == Gardner::Pose::Seated &&
                                  glm::distance(glm::vec3(apActor->position), second.Position) <= 8.f;
        if (!aInterpolationComponent.StationTick && !preserveSeat)
        {
            apActor->ForcePosition(second.Position);
            apActor->SetRotation(second.Rotation.x, second.Rotation.y, second.Rotation.z);
        }
        if (aInterpolationComponent.StationTick != second.Tick)
            apActor->LoadAnimationVariables(second.Variables);
        aInterpolationComponent.StationTick = second.Tick;
        away.Show(second.Position.x, second.Position.y, second.Position.z, cSpace, aNow);
        return;
    }
    aInterpolationComponent.StationTick = 0;
    apActor->ForcePosition(aInterpolationComponent.Position);
    away.Show(aInterpolationComponent.Position.x, aInterpolationComponent.Position.y, aInterpolationComponent.Position.z, cSpace, aNow);
    const bool walking = Gardner::MovingOnFoot(second.Variables);
    auto& stride = aInterpolationComponent.Stride;
    const bool wasHeld = stride.Held;
    const bool stuck = stride.Observe(second.Tick, second.Position.x, second.Position.y, second.Position.z,
                                      walking && !cIsTeleport && !apActor->GetExtension()->IsPlayer() && !apActor->IsInCombat());
    if (stuck && !wasHeld)
        spdlog::info("Settled stationary walk on {:X}", apActor->formID);
    const bool still = stuck || (cRenderTick > static_cast<double>(second.Tick) + 450.0 && walking);
    if (still)
    {
        // Do not leave the last running graph spinning over a frozen root.
        auto resting = second.Variables;
        Gardner::SettleFeet(resting);
        apActor->LoadAnimationVariables(resting);
    }
    else
        apActor->LoadAnimationVariables(second.Variables);
    Walk(apActor, aInterpolationComponent, still, walking);

    if (apActor->currentProcess && apActor->currentProcess->middleProcess)
    {
        apActor->currentProcess->middleProcess->direction = second.Direction;
    }

    auto rotA = first.Rotation;
    auto rotB = second.Rotation;

    const auto deltaX = TiltedPhoques::DeltaAngle(rotA.x, rotB.x, true) * delta;
    const auto deltaY = TiltedPhoques::DeltaAngle(rotA.y, rotB.y, true) * delta;
    const auto deltaZ = TiltedPhoques::DeltaAngle(rotA.z, rotB.z, true) * delta;

    auto finalX = TiltedPhoques::Mod(rotA.x + deltaX, float(TiltedPhoques::Pi * 2));
    if (finalX > 0.f && finalX > float(TiltedPhoques::Pi / 2))
        finalX -= TiltedPhoques::Pi * 2;

    const auto finalY = TiltedPhoques::Mod(rotA.y + deltaY, float(TiltedPhoques::Pi * 2));
    const auto finalZ = TiltedPhoques::Mod(rotA.z + deltaZ, float(TiltedPhoques::Pi * 2));

    apActor->SetRotation(finalX, finalY, finalZ);
}

void InterpolationSystem::AddPoint(InterpolationComponent& aInterpolationComponent, InterpolationComponent::TimePoint aPoint, const double aArrivalTime) noexcept
{
    if (!aInterpolationComponent.Clock.AddSample(aArrivalTime, aPoint.Tick, aPoint.Calm))
        return;

    auto& timePoints = aInterpolationComponent.TimePoints;

    // Snapshots are unreliable and can arrive out of order
    auto itor = std::begin(timePoints);
    while (itor != std::end(timePoints) && itor->Tick < aPoint.Tick)
        ++itor;

    timePoints.insert(itor, std::move(aPoint));
    aInterpolationComponent.HasNewTimePoint = true;

    while (timePoints.size() > cMaxTimePoints)
        timePoints.pop_front();
}

uint64_t InterpolationSystem::GetPlaybackTick(const InterpolationComponent& acInterpolationComponent) noexcept
{
    // The render tick stays at 0 until the first snapshot arrives
    return static_cast<uint64_t>(std::max(acInterpolationComponent.Clock.GetRenderTick(), 0.0));
}

InterpolationComponent& InterpolationSystem::Setup(World& aWorld, const entt::entity aEntity) noexcept
{
    // What this save wants of them does not depend on who runs them.
    const auto* pFormer = aWorld.try_get<InterpolationComponent>(aEntity);
    const auto away = pFormer ? pFormer->SentAway : Gardner::SentAway{};
    auto& made = aWorld.emplace_or_replace<InterpolationComponent>(aEntity);
    made.SentAway = away;
    return made;
}

void InterpolationSystem::Clean(World& aWorld, const entt::entity aEntity) noexcept
{
    if (aWorld.all_of<InterpolationComponent>(aEntity))
        aWorld.remove<InterpolationComponent>(aEntity);
}
