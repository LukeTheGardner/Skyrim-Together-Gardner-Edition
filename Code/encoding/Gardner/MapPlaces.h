#pragma once

#include <Gardner/PartyMap.h>
#include <algorithm>
#include <iterator>
#include <optional>

namespace Gardner::PartyMap
{
// Cities, valleys behind a cave and large caverns are worlds of their own. The game's records say where each of them lies on
// the map of the land around it: its positions times a scale, plus an offset. All ways out were compared with the doors they
// lead to. Darkwater Crossing's cave and Red Eagle Redoubt already have the coordinates of the land, their entries are not used.
// Below Skyrim, in Blackreach, the ways up are far from where the records have them. That is good enough for a map, but no
// straight line leads there, see Beside. A scale below zero means that the place is not on that map.
struct Chart
{
    uint32_t World, Land;
    float Scale, X, Y, Z;
};

inline constexpr uint32_t Tamriel = 0x3C, Solstheim = 0x4000800;

inline constexpr Chart Charts[] = {
    {0x1691D, Tamriel, 1.f, 0.f, 0.f, 0.f}, // WindhelmWorld
    {0x16BB4, Tamriel, 1.f, 0.f, 0.f, 0.f}, // RiftenWorld
    {0x16D71, Tamriel, 1.f, 0.f, 0.f, 0.f}, // MarkarthWorld
    {0x1A26F, Tamriel, 1.f, 0.f, 0.f, 0.f}, // WhiterunWorld
    {0x1CDD3, Tamriel, 1.f, 0.f, 0.f, -4096.f}, // LabyrinthianWorld
    {0x1CDD9, Tamriel, 1.f, 0.f, 0.f, 0.f}, // LabyrinthianWorld03
    {0x1E49D, Tamriel, 1.f, 0.f, 8192.f, 0.f}, // MossMotherCavernWorld
    {0x1EE62, Tamriel, 2.5f, -8192.f, 73728.f, -20480.f}, // Blackreach
    {0x1FAE2, Tamriel, 1.f, -37683.2f, -37683.2f, -4096.f}, // BloatedMansGrottoWorld
    {0x204C7, Tamriel, 0.f, 22528.f, -8192.f, 10240.f}, // FallowstoneCaveWorldEnd
    {0x20BFE, Tamriel, 1.f, -110592.f, -40960.f, 8192.f}, // SouthfringeWorld
    {0x20DCB, Tamriel, 1.f, 0.f, 0.f, 0.f}, // BlindCliffCaveWorld
    {0x21EDB, Tamriel, 1.f, 0.f, 0.f, 0.f}, // LabyrinthianWorld04
    {0x243DE, Tamriel, 0.f, 191283.2f, -87654.4f, 12288.f}, // FallowstoneCaveWorldStart
    {0x278DD, Tamriel, 1.f, 0.f, 0.f, 0.f}, // SkuldafnWorld
    {0x29AB7, Tamriel, 1.f, 0.f, 0.f, 0.f}, // DeepwoodRedoubtWorld
    {0x2A9D8, Tamriel, 1.f, -79872.f, 117760.f, -12288.f}, // ShadowgreenCavernWorld
    {0x2B101, Tamriel, 1.f, 0.f, 0.f, 0.f}, // RedEagleRedoubtWorld
    {0x2C965, Tamriel, 1.f, 0.f, 0.f, 0.f}, // DarkwaterWorld
    {0x2EE41, Tamriel, -1.f, 0.f, 0.f, 0.f}, // Sovngarde
    {0x34240, Tamriel, 1.f, 0.f, 0.f, 0.f}, // BluePalaceWingWorld
    {0x35699, Tamriel, 1.f, -272179.2f, 9011.2f, -8192.f}, // KarthspireRedoubtWorld
    {0x37EDF, Tamriel, 1.f, 0.f, 0.f, 0.f}, // SolitudeWorld
    {0x3A9D6, Tamriel, 1.f, 0.f, 0.f, -12288.f}, // EldergleamSanctuaryWorld
    {0x46033, Tamriel, 1.f, 0.f, 0.f, 0.f}, // WhiterunDragonsreachWorld
    {0x4F838, Tamriel, 0.f, -70451.2f, 94617.6f, -14336.f}, // EastEmpireWarehouse
    {0x50015, Tamriel, 0.f, -56115.2f, 129433.6f, -12288.f}, // BrinewaterGrottoWorld
    {0x69857, Tamriel, 0.001f, 79872.f, 77824.f, -2048.f}, // AlftandWorld
    {0x94B35, Tamriel, 1.f, 163840.f, 122880.f, 0.f}, // JaphetsFollyWorld
    {0xC350D, Tamriel, 1.f, 0.f, 0.f, 0.f}, // KatariahWorld
    {0xC97EB, Tamriel, 1.f, 6144.f, 65536.f, -4096.f}, // FrostmereCryptWorld
    {0xD45F0, Tamriel, 1.f, 0.f, 0.f, 0.f}, // WindhelmPitWorldspace
    {0x104217, Tamriel, 1.f, -16384.f, 40960.f, 0.f}, // LabyrinthianMazeWorld
    {0x2000BB5, Tamriel, 0.5f, -204800.f, 69632.f, 0.f}, // DLC01FalmerValley
    {0x2001408, Tamriel, -1.f, 0.f, 0.f, 0.f}, // DLC01SoulCairn
    {0x2001DB8, Tamriel, 1.f, 212992.f, -110592.f, 16384.f}, // DLC1HunterHQWorld
    {0x2002F64, Tamriel, 0.f, -87449.6f, 65945.6f, -10035.2f}, // DLC1ForebearsHoldout
    {0x20048C7, Tamriel, 0.f, -15564.8f, -97484.8f, 8192.f}, // DLC1AncestorsGladeWorld
    {0x2004BEA, Tamriel, 1.f, 0.f, 0.f, 0.f}, // DLC1DarkfallPassageWorld
    {0x200528D, Tamriel, -1.f, 0.f, 0.f, 0.f}, // DLC01Boneyard
    {0x2007202, Tamriel, 0.f, -176128.f, 147456.f, -10649.6f}, // DLC1VampireCastleCourtyard
    {0x401C0B2, Solstheim, -1.f, 0.f, 0.f, 0.f}, // DLC2ApocryphaWorld
};

struct Spot
{
    uint32_t Land{};
    float X{}, Y{}, Z{};
};

inline const Chart* FindChart(uint32_t aWorld) noexcept
{
    const auto* chart = std::lower_bound(std::begin(Charts), std::end(Charts), aWorld, [](const Chart& a, uint32_t b) { return a.World < b; });
    return chart != std::end(Charts) && chart->World == aWorld ? chart : nullptr;
}

inline uint32_t LandOf(uint32_t aWorld) noexcept
{
    const auto* chart = FindChart(aWorld);
    return chart ? chart->Land : aWorld;
}

// Whether a place lies on the map as large as it is, or is a single point there. Then the way to it can be followed.
inline bool Beside(uint32_t aWorld) noexcept
{
    const auto* chart = FindChart(aWorld);
    return !chart || chart->Scale == 1.f || (chart->Scale >= 0.f && chart->Scale < .01f);
}

inline std::optional<Spot> OnMap(uint32_t aWorld, float aX, float aY, float aZ) noexcept
{
    const auto* chart = FindChart(aWorld);
    if (!chart)
        return Spot{aWorld, aX, aY, aZ};
    if (chart->Scale < 0.f)
        return std::nullopt;
    return Spot{chart->Land, aX * chart->Scale + chart->X, aY * chart->Scale + chart->Y, aZ * chart->Scale + chart->Z};
}

// For a name in a list: "north", "south-west"
inline const char* Toward(float aX, float aY) noexcept
{
    static constexpr const char* names[] = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};
    const int part = static_cast<int>(std::lround(Bearing(aX, aY, 0.f) / 0.78539816f));
    return names[(part + 8) % 8];
}
}
