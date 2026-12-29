#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

#include <Gardner/Lair.h>
#include <Gardner/Routine.h>

struct RemoteAnimationComponent
{
    List<ActionEvent> TimePoints;
    ActionEvent LastRanAction;
    ActionEvent LastProcessedAction;
    uint32_t ReplayCount{};
    bool ResetAnimationGraphForReplay{false};
    Gardner::Lair Lair{};
    Gardner::Legs Legs{};
    // How many moves of its owner this body did not take
    uint32_t Refused{};
};
