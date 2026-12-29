#pragma once

#include <Gardner/SessionBoundary.h>
#include <Structs/Inventory.h>
#include <chrono>
#include <optional>

struct DeathReview
{
    Gardner::SessionBoundary::Stamp Session{};
    uint32_t Id{}, Epoch{};
    std::chrono::steady_clock::time_point Started{};
    Inventory Additions{};
    bool Retried{};
    bool RestoredOwner{};
    bool OwnCredit{};
    // Only for a kill of this player that another game confirmed: what the body held without this game's own roll.
    std::optional<Inventory> Known{};
};
