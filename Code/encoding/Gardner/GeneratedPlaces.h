#pragma once

// Numbers from the game's own data. Tools/closed_places.py in the lab writes this file, checks it and has the reason for each place.
#include <Gardner/Travel.h>

namespace Gardner::Places
{
using Story::Fact;
using Story::Relation;

inline constexpr Story::Check Checks[] = {
    {0x36192, 200, 1, Fact::Done, Relation::Equal, false},
    {0x35D5F, 230, 1, Fact::Done, Relation::Equal, false},
    {0x2154E, 30, 1, Fact::Done, Relation::Equal, false},
    {0x21551, 35, 1, Fact::Done, Relation::Equal, false},
    {0x906D4, 10, 1, Fact::Done, Relation::Equal, false},
    {0x1F252, 50, 1, Fact::Done, Relation::Equal, false},
    {0x1F256, 30, 1, Fact::Done, Relation::Equal, false},
    {0x4E4E1, 200, 1, Fact::Done, Relation::Equal, false},
    {0x3E897, 20, 1, Fact::Done, Relation::Equal, false},
    {0x35354, 10, 1, Fact::Done, Relation::Equal, false},
    {0x6E803, 30, 1, Fact::Done, Relation::Equal, false},
    {0x2D75C, 30, 1, Fact::Done, Relation::Equal, true},
    {0x2610B, 30, 1, Fact::Done, Relation::Equal, false},
    {0x242BA, 160, 1, Fact::Done, Relation::Equal, false},
    {0x40A5E, 5, 1, Fact::Done, Relation::Equal, false},
    {0x85D40, 30, 1, Fact::Done, Relation::Equal, false},
    {0x22F08, 70, 1, Fact::Done, Relation::Equal, false},
    {0x22F08, 500, 0, Fact::Done, Relation::Equal, false},
    {0x1EA56, 40, 1, Fact::Done, Relation::Equal, false},
    {0x1EA58, 200, 1, Fact::Done, Relation::Equal, false},
    {0x1F257, 10, 1, Fact::Done, Relation::Equal, false},
    {0x8ADFA, 30, 1, Fact::Done, Relation::Equal, false},
    {0x3B681, 80, 1, Fact::Done, Relation::Equal, false},
    {0x240B8, 10, 1, Fact::Done, Relation::Equal, false},
    {0x21551, 50, 1, Fact::Done, Relation::Equal, false},
    {0x26C4D, 100, 1, Fact::Done, Relation::Equal, false},
    {0x9DD77, 40, 1, Fact::Done, Relation::Equal, false},
    {0x4E4E1, 400, 1, Fact::Done, Relation::Equal, false},
    {0x21555, 30, 1, Fact::Done, Relation::Equal, false},
    {0x8998D, 40, 1, Fact::Done, Relation::Equal, false},
    {0x3ED82, 3, 1, Fact::Done, Relation::Equal, false},
    {0x6CD54, 30, 1, Fact::Done, Relation::Equal, false},
    {0x21553, 50, 1, Fact::Done, Relation::Equal, false},
    {0x2154F, 30, 1, Fact::Done, Relation::Equal, false},
    {0x2154F, 40, 1, Fact::Done, Relation::Equal, false},
    {0x1BB9B, 135, 1, Fact::Done, Relation::Equal, false},
    {0x1F253, 30, 1, Fact::Done, Relation::Equal, false},
    {0x1F253, 200, 0, Fact::Done, Relation::Equal, false},
    {0x30B36, 11, 1, Fact::Done, Relation::Equal, true},
    {0x30B36, 70, 1, Fact::Done, Relation::Equal, false},
    {0x21554, 35, 1, Fact::Done, Relation::Equal, false},
    {0x21550, 45, 1, Fact::Done, Relation::Equal, true},
    {0x21550, 50, 1, Fact::Done, Relation::Equal, true},
    {0x21550, 60, 1, Fact::Done, Relation::Equal, false},
    {0x1EA51, 40, 1, Fact::Done, Relation::Equal, true},
    {0x1EA51, 220, 1, Fact::Done, Relation::Equal, false},
    {0x21554, 10, 1, Fact::Done, Relation::Equal, false},
    {0x21552, 20, 1, Fact::Done, Relation::Equal, false},
    {0x40A5E, 75, 1, Fact::Done, Relation::Equal, true},
    {0x40A5E, 80, 1, Fact::Done, Relation::Equal, false},
    {0x21555, 10, 1, Fact::Done, Relation::Equal, false},
    {0x3372B, 1000, 1, Fact::Done, Relation::Equal, false},
    {0x4D8D6, 20, 1, Fact::Done, Relation::Equal, false},
    {0x242BA, 5, 1, Fact::Done, Relation::Equal, false},
    {0x242AF, 155, 1, Fact::Done, Relation::Equal, false},
    {0x2AC68, 45, 1, Fact::Done, Relation::Equal, true},
    {0x2AC68, 50, 1, Fact::Done, Relation::Equal, false},
    {0xC1ACC, 30, 1, Fact::Done, Relation::Equal, false},
    {0x1EA51, 50, 1, Fact::Done, Relation::Equal, true},
    {0x934FB, 35, 1, Fact::Done, Relation::Equal, false},
    {0x3CEDA, 1, 0, Fact::Done, Relation::Equal, true},
    {0x3CEDA, 15, 1, Fact::Done, Relation::Equal, true},
    {0x3CEDA, 200, 1, Fact::Done, Relation::Equal, false},
    {0x1EA59, 1, 1, Fact::Done, Relation::Equal, false},
    {0x1F252, 70, 1, Fact::Done, Relation::Equal, false},
    {0x2002F65, 8, 1, Fact::Done, Relation::Equal, false},
    {0x2002853, 55, 1, Fact::Done, Relation::Equal, false},
    {0x2002853, 120, 1, Fact::Done, Relation::Equal, false},
    {0x200352A, 10, 1, Fact::Done, Relation::Equal, false},
    {0x200284F, 200, 1, Fact::Done, Relation::Equal, false},
    {0x200284F, 10, 1, Fact::Done, Relation::Equal, false},
    {0x20098CB, 20, 1, Fact::Done, Relation::Equal, true},
    {0x2004C3D, 20, 1, Fact::Done, Relation::Equal, false},
    {0x2002853, 110, 1, Fact::Done, Relation::Equal, false},
    {0x2013F1F, 20, 1, Fact::Done, Relation::Equal, false},
    {0x2002853, 50, 1, Fact::Done, Relation::Equal, false},
    {0x2002850, 50, 1, Fact::Done, Relation::Equal, false},
    {0x200CFFF, 27, 1, Fact::Done, Relation::Equal, false},
    {0x2007C25, 40, 1, Fact::Done, Relation::Equal, true},
    {0x2007C25, 20, 1, Fact::Done, Relation::Equal, true},
    {0x2007C25, 200, 1, Fact::Done, Relation::Equal, false},
    {0x2007C25, 40, 1, Fact::Done, Relation::Equal, true},
    {0x2002F65, 180, 1, Fact::Done, Relation::Equal, true},
    {0x2007C25, 200, 1, Fact::Done, Relation::Equal, false},
    {0x401810B, 400, 1, Fact::Done, Relation::Equal, false},
    {0x4019B4A, 10, 1, Fact::Done, Relation::Equal, false},
    {0x4017F8F, 30, 1, Fact::Done, Relation::Equal, false},
    {0x4016E1F, 255, 1, Fact::Done, Relation::Equal, false},
    {0x4024002, 70, 1, Fact::Done, Relation::Equal, false},
    {0x4016E1F, 420, 1, Fact::Done, Relation::Equal, false},
    {0x4016E1F, 330, 1, Fact::Done, Relation::Equal, false},
    {0x40195A1, 300, 1, Fact::Done, Relation::Equal, false},
    {0x4024DFC, 20, 1, Fact::Done, Relation::Equal, false},
    {0x4016E1F, 120, 1, Fact::Done, Relation::Equal, false},
    {0x35D5F, 0, 1, Fact::Running, Relation::Equal, false},
    {0x35D5F, 100, 1, Fact::Done, Relation::Equal, false},
    {0x35D5F, 230, 0, Fact::Done, Relation::Equal, false},
    {0x3372B, 0, 1, Fact::Running, Relation::Equal, false},
    {0x3372B, 10, 1, Fact::Done, Relation::Equal, false},
    {0x3372B, 800, 0, Fact::Done, Relation::Equal, false},
    {0x1F252, 0, 1, Fact::Running, Relation::Equal, false},
    {0x1F252, 40, 1, Fact::Done, Relation::Equal, false},
    {0x1F252, 50, 0, Fact::Done, Relation::Equal, false},
    {0xE4D31, 0, 1, Fact::Running, Relation::Equal, false},
    {0xE4D31, 105, 1, Fact::Done, Relation::Equal, false},
    {0xE4D31, 150, 0, Fact::Done, Relation::Equal, false},
    {0x1DBFC, 0, 1, Fact::Running, Relation::Equal, false},
    {0x1DBFC, 42, 1, Fact::Done, Relation::Equal, false},
    {0x1DBFC, 80, 0, Fact::Done, Relation::Equal, false},
    {0x28AD6, 0, 1, Fact::Running, Relation::Equal, false},
    {0x28AD6, 70, 1, Fact::Done, Relation::Equal, true},
    {0x28AD6, 85, 1, Fact::Done, Relation::Equal, false},
    {0x40A5E, 0, 1, Fact::Running, Relation::Equal, false},
    {0x40A5E, 5, 1, Fact::Done, Relation::Equal, false},
    {0x22F08, 0, 1, Fact::Running, Relation::Equal, false},
    {0x22F08, 15, 1, Fact::Done, Relation::Equal, false},
    {0x22F08, 80, 0, Fact::Done, Relation::Equal, false},
    {0x1EA58, 0, 1, Fact::Running, Relation::Equal, false},
    {0x1EA58, 20, 1, Fact::Done, Relation::Equal, false},
    {0x1EA58, 60, 0, Fact::Done, Relation::Equal, false},
    {0x46EF0, 0, 1, Fact::Running, Relation::Equal, false},
    {0x46EF0, 60, 1, Fact::Done, Relation::Equal, false},
    {0x4E4E1, 0, 1, Fact::Running, Relation::Equal, false},
    {0x4E4E1, 200, 1, Fact::Done, Relation::Equal, false},
    {0x4E4E1, 400, 0, Fact::Done, Relation::Equal, false},
    {0x21555, 0, 1, Fact::Running, Relation::Equal, false},
    {0x21555, 40, 1, Fact::Done, Relation::Equal, false},
    {0x46EF0, 0, 1, Fact::Running, Relation::Equal, true},
    {0x46EF1, 0, 1, Fact::Running, Relation::Equal, false},
    {0x46EF0, 60, 1, Fact::Done, Relation::Equal, false},
    {0x2AC68, 0, 1, Fact::Running, Relation::Equal, false},
    {0x2AC68, 55, 1, Fact::Done, Relation::Equal, false},
    {0x21554, 0, 1, Fact::Running, Relation::Equal, false},
    {0x21554, 35, 1, Fact::Done, Relation::Equal, false},
    {0x21554, 60, 0, Fact::Done, Relation::Equal, false},
    {0x1EA51, 0, 1, Fact::Running, Relation::Equal, false},
    {0x1EA51, 40, 0, Fact::Done, Relation::Equal, false},
    {0x1EA51, 220, 0, Fact::Done, Relation::Equal, false},
    {0x242AF, 0, 1, Fact::Running, Relation::Equal, false},
    {0x242AF, 145, 1, Fact::Done, Relation::Equal, false},
    {0x242AF, 170, 0, Fact::Done, Relation::Equal, false},
    {0x3CEDA, 0, 1, Fact::Running, Relation::Equal, false},
    {0x3CEDA, 7, 1, Fact::Done, Relation::Equal, false},
    {0x3CEDA, 15, 1, Fact::Done, Relation::Equal, false},
    {0x3CEDA, 60, 0, Fact::Done, Relation::Equal, false},
    {0xCD987, 0, 1, Fact::Running, Relation::Equal, false},
    {0xCD987, 30, 1, Fact::Done, Relation::Equal, false},
    {0x2002F65, 0, 1, Fact::Running, Relation::Equal, false},
    {0x2002F65, 8, 1, Fact::Done, Relation::Equal, false},
    {0x2002F65, 200, 0, Fact::Done, Relation::Equal, false},
    {0x2002852, 0, 1, Fact::Running, Relation::Equal, false},
    {0x2002852, 20, 1, Fact::Done, Relation::Equal, false},
    {0x200CFFF, 0, 1, Fact::Running, Relation::Equal, false},
    {0x200CFFF, 48, 1, Fact::Done, Relation::Equal, false},
    {0x200CFFF, 255, 0, Fact::Done, Relation::Equal, false},
    {0x200594C, 0, 1, Fact::Running, Relation::Equal, false},
    {0x200594C, 30, 1, Fact::Done, Relation::Equal, false},
    {0x200594C, 60, 0, Fact::Done, Relation::Equal, false},
    {0x2007C25, 0, 1, Fact::Running, Relation::Equal, false},
    {0x2007C25, 10, 1, Fact::Done, Relation::Equal, false},
    {0x4016E21, 0, 1, Fact::Filled, Relation::Equal, true},
    {0x40179D7, 0, 1, Fact::Running, Relation::Equal, false},
    {0x4024002, 0, 1, Fact::Running, Relation::Equal, false},
    {0x4024002, 80, 1, Fact::Done, Relation::Equal, false},
    {0x4024002, 100, 0, Fact::Done, Relation::Equal, false},
};

// Closed to a visit until the checks hold. Without any the place always stays closed.
inline constexpr Place Closed[] = {
    {0x7153, 0, 1}, // SkyHavenTempleExterior
    {0x7173, 0, 1}, // SkyHavenTempleExterior02
    {0x921B, 1, 1}, // ThalmorEmbassyExterior01
    {0x923C, 1, 1}, // ThalmorEmbassyExterior02
    {0xBCD4, 2, 1}, // GoldenglowEstateExterior04
    {0xBCD5, 2, 1}, // GoldenglowEstateExterior05
    {0xBCF5, 2, 1}, // GoldenglowEstateExterior03
    {0xBCF6, 2, 1}, // GoldenglowEstateExterior02
    {0xBCF7, 2, 1}, // GoldenglowEstateExterior01
    {0x15208, 3, 1}, // SnowVeilSanctum01
    {0x1521B, 4, 1}, // Icerunner01
    {0x15220, 5, 1}, // Saarthal01
    {0x1523F, 6, 1}, // Mzulft01
    {0x15255, 7, 1}, // KilkreathRuins01
    {0x15261, 8, 1}, // HillgrundsTomb01
    {0x1527F, 9, 1}, // Forelhost01
    {0x15281, 0, 0}, // JaphetsFolly01
    {0x1528C, 10, 1}, // DustmansCairn01
    {0x152A1, 11, 2}, // Korvanjund01
    {0x152AA, 13, 1}, // Ustengrav02
    {0x152BD, 0, 0}, // AzurasStarInterior01
    {0x161EB, 0, 1}, // SkyHavenTemple
    {0x161FF, 2, 1}, // GoldenglowEstate01
    {0x16203, 14, 1}, // CidhnaMine01
    {0x16BDA, 15, 1}, // RiftenWarehouse
    {0x18BE9, 16, 2}, // MarkarthAbandonedHouse
    {0x193EE, 18, 1}, // DawnstarSanctuary
    {0x19454, 19, 1}, // SolitudeCastleDourEmperorsTower
    {0x1AEC3, 5, 1}, // Saarthal02
    {0x1CDD9, 20, 1}, // LabyrinthianWorld03
    {0x2031A, 21, 1}, // Volunruud02
    {0x204C7, 22, 1}, // FallowstoneCaveWorldEnd
    {0x21EDB, 20, 1}, // LabyrinthianWorld04
    {0x22F52, 9, 1}, // Forelhost03
    {0x22F53, 9, 1}, // Forelhost02
    {0x240B7, 23, 1}, // DawnstarSilussHouse
    {0x2529E, 0, 0}, // MehrunesDagonShrine
    {0x25E24, 24, 1}, // SnowVeilSanctum02
    {0x261C6, 25, 1}, // PotemasCatacombs02
    {0x263EF, 25, 1}, // PotemasCatacombs03
    {0x270AB, 13, 1}, // Ustengrav01
    {0x275D8, 26, 1}, // TolvaldsCave03
    {0x278DD, 0, 0}, // SkuldafnWorld
    {0x27D1C, 27, 1}, // KilkreathRuins03
    {0x28EDF, 0, 0}, // Skuldafn04
    {0x2954C, 11, 2}, // Korvanjund03
    {0x2954D, 11, 2}, // Korvanjund02
    {0x2A03A, 10, 1}, // DustmansCairn02
    {0x2D3E7, 2, 1}, // GoldenglowEstate03
    {0x2D3E8, 2, 1}, // GoldenglowEstate02
    {0x2E521, 28, 1}, // TwilightSepulcher02
    {0x2EE41, 0, 0}, // Sovngarde
    {0x30442, 29, 1}, // Bthardamz03
    {0x317E7, 0, 0}, // Skuldafn05
    {0x336FB, 30, 1}, // Valthume02
    {0x33D68, 30, 1}, // Valthume01
    {0x34240, 0, 0}, // BluePalaceWingWorld
    {0x35604, 31, 1}, // IronbindBarrow01
    {0x361F9, 29, 1}, // Bthardamz02
    {0x361FA, 29, 1}, // Bthardamz01
    {0x362D8, 1, 1}, // ThalmorEmbassy03
    {0x37CC6, 32, 1}, // RiftenMercerFreyHouse
    {0x3D35A, 33, 2}, // HonningbrewMeadery02
    {0x3D62B, 35, 1}, // DA14Interior
    {0x3FF10, 36, 2}, // FellglowKeep02
    {0x414DD, 0, 0}, // JaphetsFolly02
    {0x42BEC, 38, 2}, // Mistwatch03
    {0x4624F, 7, 1}, // KilkreathRuins02
    {0x466CB, 40, 1}, // Irkngthand04
    {0x50015, 41, 3}, // BrinewaterGrottoWorld
    {0x50F1E, 44, 2}, // AbandonedShackInterior
    {0x527F2, 40, 1}, // Irkngthand03
    {0x52CB5, 46, 1}, // Irkngthand01
    {0x547F0, 47, 1}, // MarkarthWizardsQuarters03
    {0x54B6F, 6, 1}, // Mzulft03
    {0x54B70, 6, 1}, // Mzulft02
    {0x597D4, 48, 2}, // CidhnaMine02
    {0x5B91B, 50, 1}, // TwilightSepulcher01
    {0x5DE24, 51, 1}, // HelgenKeep01
    {0x68B99, 25, 1}, // PotemasCatacombs01
    {0x6DAA0, 1, 1}, // ThalmorEmbassy04
    {0x7614C, 40, 1}, // Irkngthand02
    {0x79F9F, 52, 1}, // KnifepointRidge01
    {0x7C98B, 1, 1}, // ThalmorEmbassy01
    {0x7DCFC, 1, 1}, // ThalmorEmbassy02
    {0x83559, 20, 1}, // Labyrinthian01
    {0x87764, 53, 1}, // HighHrothgar
    {0x8CDEE, 30, 1}, // Valthume00
    {0x91872, 20, 1}, // Labyrinthian03
    {0x94B35, 0, 0}, // JaphetsFollyWorld
    {0x95C44, 0, 0}, // Sovngarde01
    {0x9AA4A, 54, 1}, // NightcallerTemple01
    {0x9B238, 55, 2}, // BluePalaceWing01
    {0xA013B, 2, 1}, // GoldenglowEstate04
    {0xA0877, 0, 0}, // Skuldafn01
    {0xA73F4, 0, 0}, // Skuldafn02
    {0xA9194, 57, 1}, // RebelsCairn01
    {0xAD5A1, 58, 5}, // DarkBrotherhoodSanctuary
    {0xBBB2F, 63, 1}, // Katariah01
    {0xC350D, 63, 1}, // KatariahWorld
    {0xC5AA0, 33, 2}, // HonningbrewMeadery03
    {0xC9DAB, 36, 2}, // FellglowKeep03
    {0xCAB92, 64, 1}, // WinterholdCollegeArchMageQuarters
    {0x2000803, 65, 1}, // DLC1VampireCastleGuildhall
    {0x2000BB5, 66, 1}, // DLC01FalmerValley
    {0x2000CD2, 67, 1}, // DLC01FalmerValley:-2:-3
    {0x2000CDB, 67, 1}, // FalmerTempleExterior01
    {0x2000CE4, 67, 1}, // FalmerTempleExterior02
    {0x2000EB7, 68, 1}, // DLC1DimHollowCrypt02
    {0x2000EB8, 68, 1}, // DLC1DimHollowCrypt01
    {0x2001408, 69, 1}, // DLC01SoulCairn
    {0x2001C09, 66, 1}, // DLC1GlacialCrevice01
    {0x200285A, 70, 1}, // DLC1VampireCastleDungeon02
    {0x200285B, 70, 1}, // DLC1VampireCastleDungeon01
    {0x2002F64, 71, 2}, // DLC1ForebearsHoldout
    {0x200384F, 73, 1}, // DLC1FalmerTemple01
    {0x2003BF0, 74, 1}, // DLC1Ruunvald01
    {0x2004BEA, 75, 1}, // DLC1DarkfallPassageWorld
    {0x200528D, 76, 1}, // DLC01Boneyard
    {0x2005734, 77, 1}, // DLC1Bthalft01
    {0x2006429, 69, 1}, // DLC1SoulCairnReaperCell
    {0x2007066, 74, 1}, // DLC1Ruunvald02
    {0x2007202, 70, 1}, // DLC1VampireCastleCourtyard
    {0x2007203, 70, 1}, // DLC1VampireCastleZCell1
    {0x2008482, 66, 1}, // DLC1zFalmerValley01
    {0x2008995, 66, 1}, // DLC1zFalmerValley02
    {0x2010A8B, 66, 1}, // DLC1zFalmerValley03
    {0x20154D5, 70, 1}, // DLC1VampireCastleZCell2
    {0x2019DFE, 78, 6}, // DLC1VampireCastleBossRoom
    {0x40142EE, 84, 1}, // DLC2KolbjornBarrow01
    {0x40142EF, 85, 1}, // DLC2VahloksTomb01
    {0x40142F0, 86, 1}, // DLC2TempleOfMiraak01
    {0x40142F1, 87, 1}, // DLC2Nchardak01
    {0x40142F3, 0, 0}, // DLC2Book03Dungeon
    {0x40142F4, 0, 0}, // DLC2Book07Dungeon
    {0x40142F5, 0, 0}, // DLC2POIBookLevel02
    {0x40142F6, 88, 1}, // DLC2GyldenhulBarrow01
    {0x40173B2, 89, 1}, // DLC2Nchardak03
    {0x40173B3, 90, 1}, // DLC2Nchardak02
    {0x40184F0, 91, 1}, // DLC2HighpointTower01
    {0x4019CD7, 86, 1}, // DLC2TempleofMiraak02
    {0x401C0B2, 0, 0}, // DLC2ApocryphaWorld
    {0x401DA5D, 0, 0}, // DLC2AbandonedLodge
    {0x401E9A2, 0, 0}, // DLC2POIBookLevel01
    {0x401EDE2, 0, 0}, // DLC2Book02DungeonNEW
    {0x401EDE3, 0, 0}, // DLC2POIBookLevel03
    {0x4024D9D, 92, 1}, // DLC2RRTempleTomb
    {0x403109D, 0, 0}, // DLC2Book01Dungeon
    {0x4034FD2, 93, 1}, // DLC2Nchardak00
    {0x403B065, 0, 0}, // DLC2Book01DungeonA
};

// The player's own quest needs them here while the checks hold.
inline constexpr Place Held[] = {
    {0x921B, 94, 3}, // ThalmorEmbassyExterior01
    {0x923C, 94, 3}, // ThalmorEmbassyExterior02
    {0x97ED, 97, 3}, // HelgenExterior04
    {0x97EE, 97, 3}, // ChargenExit
    {0x980B, 97, 3}, // HelgenExterior
    {0x980C, 97, 3}, // HelgenExterior05
    {0x982A, 97, 3}, // HelgenExterior02
    {0x982B, 97, 3}, // HelgenExterior06
    {0x9849, 97, 3}, // HelgenExterior03
    {0x984A, 97, 3}, // HelgenExterior07
    {0x15220, 100, 3}, // Saarthal01
    {0x15226, 103, 3}, // ReachwaterRock01
    {0x15281, 106, 3}, // JaphetsFolly01
    {0x152BD, 109, 3}, // AzurasStarInterior01
    {0x16203, 112, 2}, // CidhnaMine01
    {0x18BE9, 114, 3}, // MarkarthAbandonedHouse
    {0x19454, 117, 3}, // SolitudeCastleDourEmperorsTower
    {0x278DD, 120, 2}, // SkuldafnWorld
    {0x27D1C, 122, 3}, // KilkreathRuins03
    {0x28EDF, 120, 2}, // Skuldafn04
    {0x2E521, 125, 2}, // TwilightSepulcher02
    {0x2EE41, 127, 3}, // Sovngarde
    {0x317E7, 120, 2}, // Skuldafn05
    {0x34240, 130, 2}, // BluePalaceWingWorld
    {0x362D8, 94, 3}, // ThalmorEmbassy03
    {0x414DD, 106, 3}, // JaphetsFolly02
    {0x466CB, 132, 3}, // Irkngthand04
    {0x50F1E, 135, 3}, // AbandonedShackInterior
    {0x597D4, 112, 2}, // CidhnaMine02
    {0x5DE24, 97, 3}, // HelgenKeep01
    {0x6DAA0, 94, 3}, // ThalmorEmbassy04
    {0x7C98B, 94, 3}, // ThalmorEmbassy01
    {0x7DCFC, 94, 3}, // ThalmorEmbassy02
    {0x94B35, 106, 3}, // JaphetsFollyWorld
    {0x95C44, 127, 3}, // Sovngarde01
    {0x9AA4A, 138, 3}, // NightcallerTemple01
    {0xA0877, 120, 2}, // Skuldafn01
    {0xA73F4, 120, 2}, // Skuldafn02
    {0xAD5A1, 141, 4}, // DarkBrotherhoodSanctuary
    {0xAE783, 145, 2}, // WinterholdCollegeMidden02
    {0x2000803, 147, 3}, // DLC1VampireCastleGuildhall
    {0x20048C7, 150, 2}, // DLC1AncestorsGladeWorld
    {0x2005734, 152, 3}, // DLC1Bthalft01
    {0x2005EAA, 155, 3}, // DLC1RedwaterDen02
    {0x2019DFE, 158, 2}, // DLC1VampireCastleBossRoom
    {0x40142F3, 160, 2}, // DLC2Book03Dungeon
    {0x40142F4, 160, 2}, // DLC2Book07Dungeon
    {0x40142F5, 160, 2}, // DLC2POIBookLevel02
    {0x40142F6, 162, 3}, // DLC2GyldenhulBarrow01
    {0x401C0B2, 160, 2}, // DLC2ApocryphaWorld
    {0x401E9A2, 160, 2}, // DLC2POIBookLevel01
    {0x401EDE2, 160, 2}, // DLC2Book02DungeonNEW
    {0x401EDE3, 160, 2}, // DLC2POIBookLevel03
    {0x403109D, 160, 2}, // DLC2Book01Dungeon
    {0x403B065, 160, 2}, // DLC2Book01DungeonA
};
}
