#pragma once

/**
 * @brief Dispatched when the player of this game has picked a lock.
 */
struct LockChangeEvent
{
    LockChangeEvent(uint32_t aFormId)
        : FormId(aFormId)
    {
    }

    uint32_t FormId;
};
