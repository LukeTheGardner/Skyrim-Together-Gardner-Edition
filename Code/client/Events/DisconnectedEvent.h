#pragma once

/**
 * @brief Dispatched when the client disconnects from the server.
 */
struct DisconnectedEvent
{
    bool WasOnline{};
    bool ChangedSave{};
    // The server's time when it ended. The clock starts over before anybody hears of it.
    uint64_t Tick{};
    bool Returns{}; // The game goes on trying by itself.
};
