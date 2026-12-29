#pragma once

#include <Interface/IMenu.h>

struct SleepWaitMenu final : IMenu
{
    static bool IsOpen() noexcept;

    // Starts sleeping or waiting for aHours, as if the player confirmed the open menu. 0 takes back what has not begun.
    static void Confirm(float aHours) noexcept;
    // A confirmed skip waits for the menu's next update to start.
    static bool IsConfirmPending() noexcept;
};
