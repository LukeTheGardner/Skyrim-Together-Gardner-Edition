#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

#include <Structs/Factions.h>

struct CacheComponent
{
    CacheComponent() = default;

    // What the server was told last. Nothing if it only knows what an earlier owner's save says.
    std::optional<Factions> FactionsContent{};
};
