#pragma once

#include <Gardner/Activation.h>

/**
 * @brief In-game activation (i.e. interacting with an object).
 */
struct ActivateEvent
{
    ActivateEvent(const Gardner::Touched& acObject, uint32_t aActivatorId)
        : Object(acObject)
        , ActivatorId(aActivatorId)
    {
    }

    Gardner::Touched Object; // as it was before the activation
    uint32_t ActivatorId;
};
