#pragma once

/**
 * @brief Dispatched when the local player confirms the sleep/wait menu while others live by the same clock.
 */
struct TimeSkipRequestEvent
{
    float Hours;
};
