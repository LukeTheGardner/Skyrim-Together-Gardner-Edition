#pragma once

/**
 * @brief Dispatched when a script of this game sets a weather and holds it, for a quest, a scene or a shout.
 */
struct WeatherHeldEvent
{
    WeatherHeldEvent(uint32_t aFormId)
        : FormId(aFormId)
    {
    }

    uint32_t FormId;
};
