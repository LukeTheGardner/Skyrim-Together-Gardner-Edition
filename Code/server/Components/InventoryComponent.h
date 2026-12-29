#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

#include <Structs/Inventory.h>
#include <Gardner/BodyTakes.h>
#include <Gardner/DeathLoot.h>

struct InventoryComponent
{
    Inventory Content{};
    Gardner::DeathLoot Death{};
    Gardner::BodyTakes Takes{};
};
