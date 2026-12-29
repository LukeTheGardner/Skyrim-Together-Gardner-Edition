#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

struct WaitingForAssignmentComponent
{
    uint32_t Cookie;
    bool Cancelled{false};
    bool LeftDead{};
    bool Ridden{}; // this player sat on it when the game asked
};
