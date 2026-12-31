#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

#include <Structs/GridCellCoords.h>

struct CellIdComponent
{
    CellIdComponent() {}

    CellIdComponent(GameId aCellId)
        : Cell(aCellId)
    {
    }

    CellIdComponent(GameId aCellId, GameId aWorldSpaceId, GridCellCoords aCenterCoords)
        : Cell(aCellId)
        , WorldSpaceId(aWorldSpaceId)
        , CenterCoords(aCenterCoords)
    {
    }

    bool operator==(const CellIdComponent& acRhs) const noexcept { return Cell == acRhs.Cell; }

    bool operator!=(const CellIdComponent& acRhs) const noexcept { return !operator==(acRhs); }

    operator bool() const noexcept { return *this != CellIdComponent{}; }

    bool IsInInteriorCell() const noexcept { return !WorldSpaceId; }

    // Two players can both have the same home, and each of them lives in their own. Nobody else is in there, unless they visit. A room
    // that a game knows by the same number is another place then.
    bool IsSameRoom(const CellIdComponent& acRhs) const noexcept { return Cell == acRhs.Cell && House == acRhs.House; }

    // In whose home somebody is whom this player's game runs. They are where their player is. If the player has just left, they still
    // are where they were (acBefore).
    uint32_t HouseIn(const GameId& acCell, const CellIdComponent& acBefore = {}) const noexcept
    {
        return Cell == acCell ? House : acBefore.Cell == acCell ? acBefore.House : 0;
    }

    // Outdoors a whole land is one place, and a step over the edge of a cell changes nothing. A room is a place of its own.
    const GameId& Place() const noexcept { return WorldSpaceId ? WorldSpaceId : Cell; }

    bool IsInRange(const CellIdComponent& acRhs, bool aIsDragon) const noexcept
    {
        if (IsInInteriorCell())
            return IsSameRoom(acRhs);

        if (WorldSpaceId != acRhs.WorldSpaceId)
            return false;

        return GridCellCoords::IsCellInGridCell(acRhs.CenterCoords, CenterCoords, aIsDragon);
    }

    GameId Cell{};
    GameId WorldSpaceId{};
    GridCellCoords CenterCoords{};
    uint32_t House{}; // whose home it is, nothing anywhere else
};
