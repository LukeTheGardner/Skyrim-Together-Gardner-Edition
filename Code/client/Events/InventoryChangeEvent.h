#pragma once

#include <Structs/Inventory.h>
#include <ExtraData/ExtraDataList.h>

/**
 * @brief Dispatched when the contents of an object or actor inventory changes locally.
 *
 * The event has a Drop member variable, since dropped items need to be handled differently.
 */
struct InventoryChangeEvent
{
    InventoryChangeEvent(const uint32_t aFormId, Inventory::Entry arItem)
        : FormId(aFormId)
        , Item(std::move(arItem))
    {
    }

    InventoryChangeEvent(const uint32_t aFormId, Inventory::Entry arItem, bool aDrop)
        : FormId(aFormId)
        , Item(std::move(arItem))
        , Drop(aDrop)
    {
    }

    InventoryChangeEvent(const uint32_t aFormId, Inventory::Entry arItem, bool aDrop, bool aUpdateClients)
        : FormId(aFormId)
        , Item(std::move(arItem))
        , Drop(aDrop)
        , UpdateClients(aUpdateClients)
    {
    }

    uint32_t FormId{};
    Inventory::Entry Item{};
    // The game's own number of what a player moves. The one in Item is the server's, so there is none without a connection.
    uint32_t Base{};
    bool Drop = false;
    bool UpdateClients = true;
    // The item moved to or from the local player, e.g. looting or pickpocketing an actor owned by someone else
    bool IsPlayerTransfer = false;
    // The player has a container open. Without one a quest or the law moved their things.
    bool ByHand = false;
    // Its number among the moves that are not reported yet, see Gardner/MovingItems.h
    uint64_t Move{};
};
