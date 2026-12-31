#pragma once

// Numbers from the game's own data. Tools/entry_gates.py in the lab writes this file, checks it and has the reason for each row.
#include <Gardner/Gate.h>

namespace Gardner::Gates
{
using Story::Fact;
using Story::Relation;

inline constexpr Story::Check Checks[] = {
    {0x1CEF6, 0, 1, Fact::Running, Relation::Equal, false},
    {0x1CEF6, 40, 1, Fact::Done, Relation::Equal, false},
    {0x1CEF6, 50, 0, Fact::Done, Relation::Equal, false},
    {0x1EA59, 0, 1, Fact::Running, Relation::Equal, false},
    {0x1EA59, 0, 15, Fact::Stage, Relation::Equal, false},
    {0x1EA59, 20, 0, Fact::Done, Relation::Equal, false},
    {0x1F257, 0, 1, Fact::Running, Relation::Equal, false},
    {0x1F257, 0, 10, Fact::Stage, Relation::Equal, false},
    {0x1F257, 20, 0, Fact::Done, Relation::Equal, false},
    {0x1F258, 0, 1, Fact::Running, Relation::Equal, false},
    {0x1F258, 0, 10, Fact::Stage, Relation::AtLeast, false},
    {0x1F258, 30, 0, Fact::Done, Relation::Equal, false},
    {0x21552, 0, 1, Fact::Running, Relation::Equal, false},
    {0x21552, 0, 20, Fact::Stage, Relation::AtLeast, false},
    {0x21552, 30, 0, Fact::Done, Relation::Equal, false},
    {0x21553, 0, 1, Fact::Running, Relation::Equal, false},
    {0x21553, 0, 20, Fact::Stage, Relation::Equal, false},
    {0x21553, 25, 0, Fact::Done, Relation::Equal, false},
    {0x22F08, 0, 1, Fact::Running, Relation::Equal, false},
    {0x22F08, 70, 1, Fact::Done, Relation::Equal, false},
    {0x22F08, 72, 0, Fact::Done, Relation::Equal, false},
    {0x22F08, 0, 1, Fact::Running, Relation::Equal, false},
    {0x22F08, 72, 1, Fact::Done, Relation::Equal, false},
    {0x22F08, 74, 0, Fact::Done, Relation::Equal, false},
    {0x242AF, 0, 1, Fact::Running, Relation::Equal, false},
    {0x242AF, 0, 5, Fact::Stage, Relation::Below, false},
    {0x242AF, 5, 0, Fact::Done, Relation::Equal, false},
    {0x242AF, 0, 1, Fact::Running, Relation::Equal, false},
    {0x242AF, 0, 180, Fact::Stage, Relation::Equal, false},
    {0x242AF, 190, 0, Fact::Done, Relation::Equal, false},
    {0x242BA, 0, 1, Fact::Running, Relation::Equal, false},
    {0x242BA, 5, 1, Fact::Done, Relation::Equal, false},
    {0x242BA, 20, 0, Fact::Done, Relation::Equal, false},
    {0x242BA, 0, 1, Fact::Running, Relation::Equal, false},
    {0x242BA, 160, 1, Fact::Done, Relation::Equal, false},
    {0x242BA, 180, 0, Fact::Done, Relation::Equal, false},
    {0x2610B, 0, 1, Fact::Running, Relation::Equal, false},
    {0x2610B, 30, 1, Fact::Done, Relation::Equal, false},
    {0x2610B, 61, 0, Fact::Done, Relation::Equal, false},
    {0x2610B, 0, 1, Fact::Running, Relation::Equal, false},
    {0x2610B, 61, 1, Fact::Done, Relation::Equal, false},
    {0x2610B, 0, 102, Fact::Stage, Relation::Below, false},
    {0x2610B, 100, 0, Fact::Done, Relation::Equal, false},
    {0x2610B, 0, 1, Fact::Running, Relation::Equal, false},
    {0x2610B, 61, 1, Fact::Done, Relation::Equal, false},
    {0x2610B, 102, 0, Fact::Done, Relation::Equal, false},
    {0x2610B, 0, 1, Fact::Running, Relation::Equal, false},
    {0x2610B, 102, 1, Fact::Done, Relation::Equal, false},
    {0x2610B, 162, 0, Fact::Done, Relation::Equal, false},
    {0x2610B, 0, 1, Fact::Running, Relation::Equal, false},
    {0x2610B, 162, 1, Fact::Done, Relation::Equal, false},
    {0x2610B, 0, 172, Fact::Stage, Relation::Below, false},
    {0x2610B, 171, 0, Fact::Done, Relation::Equal, false},
    {0x2AC68, 0, 1, Fact::Running, Relation::Equal, false},
    {0x2AC68, 50, 1, Fact::Done, Relation::Equal, false},
    {0x2AC68, 55, 0, Fact::Done, Relation::Equal, false},
    {0x2D75C, 0, 1, Fact::Running, Relation::Equal, false},
    {0x2D75C, 30, 1, Fact::Done, Relation::Equal, false},
    {0x2D75C, 61, 0, Fact::Done, Relation::Equal, false},
    {0x2D75C, 0, 1, Fact::Running, Relation::Equal, false},
    {0x2D75C, 61, 1, Fact::Done, Relation::Equal, false},
    {0x2D75C, 0, 102, Fact::Stage, Relation::Below, false},
    {0x2D75C, 100, 0, Fact::Done, Relation::Equal, false},
    {0x2D75C, 0, 1, Fact::Running, Relation::Equal, false},
    {0x2D75C, 61, 1, Fact::Done, Relation::Equal, false},
    {0x2D75C, 102, 0, Fact::Done, Relation::Equal, false},
    {0x2D75C, 0, 1, Fact::Running, Relation::Equal, false},
    {0x2D75C, 102, 1, Fact::Done, Relation::Equal, false},
    {0x2D75C, 162, 0, Fact::Done, Relation::Equal, false},
    {0x2D75C, 0, 1, Fact::Running, Relation::Equal, false},
    {0x2D75C, 162, 1, Fact::Done, Relation::Equal, false},
    {0x2D75C, 0, 172, Fact::Stage, Relation::Below, false},
    {0x2D75C, 171, 0, Fact::Done, Relation::Equal, false},
    {0x30B36, 0, 1, Fact::Running, Relation::Equal, false},
    {0x30B36, 0, 11, Fact::Stage, Relation::Equal, false},
    {0x30B36, 70, 0, Fact::Done, Relation::Equal, false},
    {0x35354, 0, 1, Fact::Running, Relation::Equal, false},
    {0x35354, 30, 1, Fact::Done, Relation::Equal, false},
    {0x35354, 40, 0, Fact::Done, Relation::Equal, false},
    {0x36191, 0, 1, Fact::Running, Relation::Equal, false},
    {0x36191, 5, 1, Fact::Done, Relation::Equal, false},
    {0x36191, 100, 0, Fact::Done, Relation::Equal, false},
    {0x39B3B, 0, 15, Fact::Stage, Relation::Below, false},
    {0x39B3B, 10, 0, Fact::Done, Relation::Equal, false},
    {0x3D721, 0, 1, Fact::Running, Relation::Equal, false},
    {0x3D721, 0, 55, Fact::Stage, Relation::Below, false},
    {0x3D721, 50, 0, Fact::Done, Relation::Equal, false},
    {0x3E897, 0, 1, Fact::Running, Relation::Equal, false},
    {0x3E897, 40, 0, Fact::Done, Relation::Equal, false},
    {0x3ED82, 0, 1, Fact::Running, Relation::Equal, false},
    {0x3ED82, 3, 1, Fact::Done, Relation::Equal, false},
    {0x3ED82, 5, 0, Fact::Done, Relation::Equal, false},
    {0x3FA89, 0, 1, Fact::Running, Relation::Equal, false},
    {0x3FA89, 8, 1, Fact::Done, Relation::Equal, false},
    {0x3FA89, 9, 0, Fact::Done, Relation::Equal, false},
    {0x3FA89, 0, 1, Fact::Running, Relation::Equal, false},
    {0x3FA89, 18, 1, Fact::Done, Relation::Equal, false},
    {0x3FA89, 20, 0, Fact::Done, Relation::Equal, false},
    {0x53305, 0, 1, Fact::Running, Relation::Equal, false},
    {0x53305, 0, 20, Fact::Stage, Relation::Equal, false},
    {0x53305, 30, 0, Fact::Done, Relation::Equal, false},
    {0x57F99, 0, 1, Fact::Running, Relation::Equal, false},
    {0x57F99, 0, 30, Fact::Stage, Relation::Equal, false},
    {0x57F99, 35, 0, Fact::Done, Relation::Equal, false},
    {0x7EDE5, 0, 10, Fact::Stage, Relation::Below, false},
    {0x7EDE5, 5, 0, Fact::Done, Relation::Equal, false},
    {0x85D40, 0, 1, Fact::Running, Relation::Equal, false},
    {0x85D40, 0, 30, Fact::Stage, Relation::Equal, false},
    {0x85D40, 40, 0, Fact::Done, Relation::Equal, false},
    {0x93807, 0, 1, Fact::Running, Relation::Equal, false},
    {0x93807, 0, 50, Fact::Stage, Relation::Equal, false},
    {0x93807, 60, 0, Fact::Done, Relation::Equal, false},
    {0x93807, 0, 1, Fact::Running, Relation::Equal, false},
    {0x93807, 60, 1, Fact::Done, Relation::Equal, false},
    {0x93807, 0, 85, Fact::Stage, Relation::Below, false},
    {0x93807, 70, 0, Fact::Done, Relation::Equal, false},
    {0x9F179, 0, 1, Fact::Running, Relation::Equal, false},
    {0x9F179, 20, 1, Fact::Done, Relation::Equal, false},
    {0x9F179, 30, 0, Fact::Done, Relation::Equal, false},
    {0x2002850, 0, 1, Fact::Running, Relation::Equal, false},
    {0x2002850, 0, 130, Fact::Stage, Relation::AtLeast, false},
    {0x2002850, 200, 0, Fact::Done, Relation::Equal, false},
    {0x2002853, 0, 1, Fact::Running, Relation::Equal, false},
    {0x2002853, 0, 10, Fact::Stage, Relation::Equal, false},
    {0x2002853, 30, 0, Fact::Done, Relation::Equal, false},
    {0x2002F65, 0, 1, Fact::Running, Relation::Equal, false},
    {0x2002F65, 5, 1, Fact::Done, Relation::Equal, false},
    {0x2002F65, 10, 0, Fact::Done, Relation::Equal, false},
    {0x200352A, 0, 1, Fact::Running, Relation::Equal, false},
    {0x200352A, 10, 1, Fact::Done, Relation::Equal, false},
    {0x200352A, 15, 0, Fact::Done, Relation::Equal, false},
    {0x2004C3D, 0, 1, Fact::Running, Relation::Equal, false},
    {0x2004C3D, 80, 1, Fact::Done, Relation::Equal, false},
    {0x2004C3D, 90, 0, Fact::Done, Relation::Equal, false},
    {0x2005817, 0, 1, Fact::Running, Relation::Equal, false},
    {0x2005817, 130, 1, Fact::Done, Relation::Equal, false},
    {0x2005817, 146, 0, Fact::Done, Relation::Equal, false},
    {0x200594C, 0, 1, Fact::Running, Relation::Equal, false},
    {0x200594C, 0, 20, Fact::Stage, Relation::Equal, false},
    {0x200594C, 30, 0, Fact::Done, Relation::Equal, false},
    {0x2007C25, 0, 1, Fact::Running, Relation::Equal, false},
    {0x2007C25, 50, 0, Fact::Done, Relation::Equal, false},
    {0x20098CB, 0, 1, Fact::Running, Relation::Equal, false},
    {0x20098CB, 80, 1, Fact::Done, Relation::Equal, false},
    {0x20098CB, 90, 0, Fact::Done, Relation::Equal, false},
    {0x200D06C, 0, 1, Fact::Running, Relation::Equal, false},
    {0x200D06C, 110, 0, Fact::Done, Relation::Equal, false},
    {0x4016E1F, 0, 1, Fact::Running, Relation::Equal, false},
    {0x4016E1F, 250, 1, Fact::Done, Relation::Equal, false},
    {0x4016E1F, 260, 0, Fact::Done, Relation::Equal, false},
    {0x4016E1F, 0, 1, Fact::Running, Relation::Equal, false},
    {0x4016E1F, 390, 1, Fact::Done, Relation::Equal, false},
    {0x4016E1F, 400, 0, Fact::Done, Relation::Equal, false},
    {0x4016E1F, 0, 1, Fact::Running, Relation::Equal, false},
    {0x4016E1F, 440, 1, Fact::Done, Relation::Equal, false},
    {0x4016E1F, 460, 0, Fact::Done, Relation::Equal, false},
    {0x4018B14, 0, 1, Fact::Running, Relation::Equal, false},
    {0x4018B14, 0, 30, Fact::Stage, Relation::Equal, false},
    {0x4018B14, 40, 0, Fact::Done, Relation::Equal, false},
    {0x4019B4A, 0, 1, Fact::Running, Relation::Equal, false},
    {0x4019B4A, 10, 1, Fact::Done, Relation::Equal, false},
    {0x4019B4A, 20, 0, Fact::Done, Relation::Equal, false},
    {0x4019B4A, 0, 1, Fact::Running, Relation::Equal, false},
    {0x4019B4A, 40, 1, Fact::Done, Relation::Equal, false},
    {0x4019B4A, 0, 50, Fact::Stage, Relation::Below, false},
    {0x4019B4A, 45, 0, Fact::Done, Relation::Equal, false},
    {0x4019B4A, 0, 1, Fact::Running, Relation::Equal, false},
    {0x4019B4A, 332, 1, Fact::Done, Relation::Equal, false},
    {0x4019B4A, 333, 0, Fact::Done, Relation::Equal, false},
    {0x4019B4A, 0, 1, Fact::Running, Relation::Equal, false},
    {0x4019B4A, 333, 1, Fact::Done, Relation::Equal, false},
    {0x4019B4A, 335, 0, Fact::Done, Relation::Equal, false},
    {0x35D5F, 230, 1, Fact::Done, Relation::Equal, false},
    {0x35D5F, 240, 0, Fact::Done, Relation::Equal, false},
    {0x35D5F, 250, 0, Fact::Done, Relation::Equal, false},
    {0x35D5F, 255, 0, Fact::Done, Relation::Equal, false},
    {0x36192, 30, 1, Fact::Done, Relation::Equal, false},
    {0x36192, 60, 0, Fact::Done, Relation::Equal, false},
};

// The rooms behind the boxes
inline constexpr uint32_t Rooms[] = {0x36A72, 0x96CC, 0x96EB, 0x96CB, 0x96EA, 0x2954D, 0x2954C, 0x2954C, 0x2954D, 0x2954C, 0x2954C, 0x22F52, 0x3B696, 0x336FB, 0x3CBCB, 0x2D525, 0x2D524, 0x227B9, 0x2019DFE, 0x2000EB7, 0x2019DFE, 0x2009BDE, 0x20181C8, 0x2009BDE, 0x20181C8};

// Sorted by quest and stage
inline constexpr Gate Boxes[] = {
    {0x1CEF6, 50, 0x15254, 0, 3, 0, 0, false, {0.0f, 0.0f, 0.0f}, true, {288.0f, -2480.0f, -1670.0f}, {1720.0f, -430.0f, -1230.0f}}, // C06 50, YsgramorsTomb01
    {0x1EA59, 20, 0xBBB2F, 3, 3, 0, 0, true, {-463.4f, -135.0f, 239.4f}, false, {-471.0f, -126.0f, 240.0f}, {-471.0f, -126.0f, 240.0f}}, // DB11 20, Katariah01
    {0x1F257, 20, 0x83559, 6, 3, 0, 0, true, {-8592.3f, -4619.4f, 452.1f}, false, {-8600.0f, -4600.0f, 454.0f}, {-8600.0f, -4600.0f, 454.0f}}, // MG07 20, Labyrinthian01
    {0x1F258, 30, 0x1380E, 9, 3, 0, 0, true, {6.3f, -3937.8f, -0.0f}, false, {-120.0f, -3960.0f, 0.0f}, {120.0f, -3840.0f, 0.0f}}, // MG08 30, WinterholdCollegeHallofTheElements
    {0x21552, 30, 0x30313, 12, 3, 0, 1, true, {3864.0f, -7000.0f, 280.0f}, false, {3880.0f, -7000.0f, 281.0f}, {3880.0f, -7000.0f, 281.0f}}, // TG06 30, MarkarthWizardsQuarters01
    {0x21553, 25, 0x16BD0, 15, 3, 1, 0, true, {-1405.0f, -4307.0f, -0.3f}, false, {-1563.0f, -4320.0f, 3.0f}, {-1160.0f, -3720.0f, 12.0f}}, // TG07 25, RiftenThievesGuildHeadquarters
    {0x22F08, 72, 0x18BE9, 18, 3, 1, 0, false, {0.0f, 0.0f, 0.0f}, false, {-4240.0f, -240.0f, -208.0f}, {-2400.0f, 1964.0f, -11.0f}}, // DA10 72, MarkarthAbandonedHouse
    {0x22F08, 74, 0x18BE9, 21, 3, 1, 0, false, {0.0f, 0.0f, 0.0f}, false, {-4240.0f, -240.0f, -400.0f}, {-2335.0f, 2127.0f, -11.0f}}, // DA10 74, MarkarthAbandonedHouse
    {0x242AF, 5, 0x13A7F, 24, 3, 1, 0, true, {1823.2f, -534.7f, 0.5f}, false, {1840.0f, -520.0f, 0.0f}, {1840.0f, -520.0f, 0.0f}}, // DA16 5, DawnstarWindpeakInn
    {0x242AF, 190, 0x9AA4A, 27, 3, 1, 0, false, {0.0f, 0.0f, 0.0f}, true, {2200.0f, 1440.0f, -1680.0f}, {3720.0f, 2920.0f, -1395.0f}}, // DA16 190, NightcallerTemple01
    {0x242BA, 20, 0x87764, 30, 3, 1, 4, true, {272.8f, -2575.5f, -992.0f}, false, {200.0f, -2600.0f, -992.0f}, {320.0f, -2560.0f, -992.0f}}, // MQ105 20, HighHrothgar
    {0x242BA, 180, 0x152AA, 33, 3, 5, 0, false, {0.0f, 0.0f, 0.0f}, true, {8160.0f, 1680.0f, -1107.0f}, {11840.0f, 4965.0f, -651.0f}}, // MQ105 180, Ustengrav02
    {0x2610B, 61, 0x152A1, 36, 3, 5, 2, true, {-256.0f, -5952.0f, 608.0f}, false, {-240.0f, -5960.0f, 608.0f}, {-240.0f, -5960.0f, 608.0f}}, // CW02B 61, Korvanjund01
    {0x2610B, 100, 0x152A1, 39, 4, 7, 0, false, {0.0f, 0.0f, 0.0f}, false, {-2240.0f, -6017.0f, -800.0f}, {1480.0f, 5400.0f, 884.0f}}, // CW02B 100, Korvanjund01
    {0x2610B, 102, 0x2954D, 43, 3, 7, 1, true, {1405.0f, -2244.1f, -800.0f}, false, {1400.0f, -2240.0f, -793.0f}, {1400.0f, -2240.0f, -793.0f}}, // CW02B 102, Korvanjund02
    {0x2610B, 162, 0x2954C, 46, 3, 8, 0, true, {1385.8f, 2272.3f, -256.0f}, false, {1400.0f, 2280.0f, -259.0f}, {1400.0f, 2280.0f, -259.0f}}, // CW02B 162, Korvanjund03
    {0x2610B, 171, 0x2954C, 49, 4, 8, 0, false, {0.0f, 0.0f, 0.0f}, false, {-201.0f, 1160.0f, -522.0f}, {1509.0f, 2482.0f, -243.0f}}, // CW02B 171, Korvanjund03
    {0x2AC68, 55, 0x9B238, 53, 3, 8, 0, false, {0.0f, 0.0f, 0.0f}, false, {6757.0f, 1378.0f, 4064.0f}, {7560.0f, 3080.0f, 4359.0f}}, // DA15 55, BluePalaceWing01
    {0x2D75C, 61, 0x152A1, 56, 3, 8, 2, true, {-256.0f, -5952.0f, 608.0f}, false, {-240.0f, -5960.0f, 608.0f}, {-240.0f, -5960.0f, 608.0f}}, // CW02A 61, Korvanjund01
    {0x2D75C, 100, 0x152A1, 59, 4, 10, 0, false, {0.0f, 0.0f, 0.0f}, false, {-2240.0f, -6017.0f, -800.0f}, {1480.0f, 5400.0f, 884.0f}}, // CW02A 100, Korvanjund01
    {0x2D75C, 102, 0x2954D, 63, 3, 10, 1, true, {1405.0f, -2244.1f, -800.0f}, false, {1400.0f, -2240.0f, -793.0f}, {1400.0f, -2240.0f, -793.0f}}, // CW02A 102, Korvanjund02
    {0x2D75C, 162, 0x2954C, 66, 3, 11, 0, true, {1385.8f, 2272.3f, -256.0f}, false, {1400.0f, 2280.0f, -259.0f}, {1400.0f, 2280.0f, -259.0f}}, // CW02A 162, Korvanjund03
    {0x2D75C, 171, 0x2954C, 69, 4, 11, 0, false, {0.0f, 0.0f, 0.0f}, false, {-201.0f, 1160.0f, -522.0f}, {1509.0f, 2482.0f, -243.0f}}, // CW02A 171, Korvanjund03
    {0x30B36, 70, 0x42BEC, 73, 3, 11, 0, true, {1696.0f, 416.0f, -384.0f}, true, {-200.0f, -334.0f, -384.0f}, {1200.0f, 1400.0f, -341.0f}}, // dunMistwatchQST 70, Mistwatch03
    {0x35354, 40, 0x22F53, 76, 3, 11, 1, false, {0.0f, 0.0f, 0.0f}, false, {-2280.0f, -1760.0f, -1671.0f}, {2920.0f, 5165.0f, -438.0f}}, // dunForelhostQST 40, Forelhost02
    {0x36191, 100, 0xA1BFD, 79, 3, 12, 1, true, {-4664.3f, -4290.4f, 448.2f}, false, {-4680.0f, -4360.0f, 428.0f}, {-4439.0f, -4217.0f, 461.0f}}, // MQ202 100, RiftenRatway02
    {0x39B3B, 10, 0x152B7, 82, 2, 13, 0, true, {782.8f, -856.4f, -152.0f}, false, {240.0f, -920.0f, -160.0f}, {880.0f, 0.0f, -27.0f}}, // dunBlindCliffQST 10, BlindCliffCave01
    {0x3D721, 50, 0x1F358, 84, 3, 13, 0, false, {0.0f, 0.0f, 0.0f}, true, {4320.0f, -15.0f, 7805.0f}, {7200.0f, 3200.0f, 8214.0f}}, // dunAnsilvundQST 50, Ansilvund02
    {0x3E897, 40, 0x15261, 87, 2, 13, 0, false, {0.0f, 0.0f, 0.0f}, true, {-8040.0f, 320.0f, -1856.0f}, {-4560.0f, 3932.0f, -1077.0f}}, // dunHillgrundsTombQST 40, HillgrundsTomb01
    {0x3ED82, 5, 0x33D68, 89, 3, 13, 1, false, {0.0f, 0.0f, 0.0f}, false, {-611.0f, -80.0f, -404.0f}, {1400.0f, 7360.0f, 317.0f}}, // dunValthumeQST 5, Valthume01
    {0x3FA89, 9, 0x1529F, 92, 3, 14, 1, true, {2048.0f, 128.0f, -1024.0f}, false, {-240.0f, -960.0f, -1024.0f}, {2080.0f, 480.0f, -942.0f}}, // dunDarklightQST 9, DarklightTower01
    {0x3FA89, 20, 0x3CBCB, 95, 3, 15, 0, false, {0.0f, 0.0f, 0.0f}, true, {1000.0f, 1120.0f, 7540.0f}, {2841.0f, 2200.0f, 7626.0f}}, // dunDarklightQST 20, DarklightTower02
    {0x53305, 30, 0x152A5, 98, 3, 15, 0, true, {2829.9f, 62.5f, -3345.7f}, false, {2720.0f, 80.0f, -3327.0f}, {2935.0f, 583.0f, -3206.0f}}, // FreeformRiften01 30, CragslaneCavern01
    {0x57F99, 35, 0x39850, 101, 3, 15, 0, true, {2892.5f, 1915.1f, 50.9f}, false, {2800.0f, 1880.0f, 21.0f}, {3040.0f, 2240.0f, 62.0f}}, // TG08A 35, NightingaleHall01
    {0x7EDE5, 5, 0x152C1, 104, 2, 15, 2, true, {1869.2f, 626.3f, 746.8f}, false, {1720.0f, -1366.0f, -64.0f}, {2011.0f, 1000.0f, 967.0f}}, // dunAngarvundeQST 5, Angarvunde01
    {0x85D40, 40, 0x16BDA, 106, 3, 17, 0, true, {-128.0f, -192.0f, 68.0f}, false, {-120.0f, -200.0f, 70.0f}, {-120.0f, -200.0f, 70.0f}}, // FreeformRiften20 40, RiftenWarehouse
    {0x93807, 60, 0xAC5D2, 109, 3, 17, 0, false, {0.0f, 0.0f, 0.0f}, false, {-2920.0f, -3164.0f, -347.0f}, {120.0f, -960.0f, 1192.0f}}, // MS06Start 60, WolfSkullCave02
    {0x93807, 70, 0xAC5D2, 112, 4, 17, 0, false, {0.0f, 0.0f, 0.0f}, false, {-2920.0f, -3164.0f, -1305.0f}, {3160.0f, 760.0f, 1192.0f}}, // MS06Start 70, WolfSkullCave02
    {0x9F179, 30, 0x151F4, 116, 3, 17, 1, true, {-9175.0f, 5314.7f, 3526.4f}, false, {-9280.0f, 5320.0f, 3531.0f}, {-9000.0f, 5495.0f, 3586.0f}}, // FreeformRiften21 30, Yngvild01
    {0x2002850, 200, 0x200285A, 119, 3, 18, 0, true, {2776.8f, 1500.3f, 7301.1f}, false, {2797.0f, 1514.0f, 7299.0f}, {2797.0f, 1514.0f, 7299.0f}}, // DLC1VQ05 200, DLC1VampireCastleDungeon02
    {0x2002853, 30, 0x2004346, 122, 3, 18, 0, false, {0.0f, 0.0f, 0.0f}, true, {2520.0f, 240.0f, -2813.0f}, {5640.0f, 3440.0f, -2725.0f}}, // DLC1VQ07 30, DLC1DarkfallCave01
    {0x2002F65, 10, 0x2000803, 125, 3, 18, 1, true, {2816.0f, -6049.0f, 6915.5f}, false, {2360.0f, -6040.0f, 6912.0f}, {3280.0f, -5320.0f, 6966.0f}}, // DLC1VQ02 10, DLC1VampireCastleGuildhall
    {0x200352A, 15, 0x2000EB8, 128, 3, 19, 1, true, {-403.8f, 27.8f, 6.6f}, false, {-800.0f, -120.0f, 3.0f}, {280.0f, 160.0f, 86.0f}}, // DLC1VQ01 15, DLC1DimHollowCrypt01
    {0x2004C3D, 90, 0x2000803, 131, 3, 20, 1, true, {2816.0f, -6049.0f, 6915.5f}, false, {2800.0f, -6040.0f, 6912.0f}, {2800.0f, -6040.0f, 6912.0f}}, // DLC1VQ03Vampire 90, DLC1VampireCastleGuildhall
    {0x2005817, 146, 0xAF227, 134, 3, 21, 0, true, {-362.0f, 0.0f, 0.0f}, false, {-360.0f, 0.0f, 7.0f}, {-360.0f, 0.0f, 7.0f}}, // DLC1LD 146, Mzulft04z
    {0x200594C, 30, 0x2005EAA, 137, 3, 21, 0, false, {0.0f, 0.0f, 0.0f}, false, {-1520.0f, 2440.0f, 6749.0f}, {-908.0f, 3680.0f, 6803.0f}}, // DLC1VampireBaseIntro 30, DLC1RedwaterDen02
    {0x2007C25, 50, 0x2019DFE, 140, 2, 21, 0, true, {3000.1f, 1891.6f, 8977.9f}, false, {3000.0f, 1880.0f, 8978.0f}, {3000.0f, 1880.0f, 8978.0f}}, // DLC1VQ08 50, DLC1VampireCastleBossRoom
    {0x20098CB, 90, 0x2001DBA, 142, 3, 21, 2, true, {-1102.0f, -961.6f, -128.0f}, false, {-1120.0f, -960.0f, -128.0f}, {-1120.0f, -960.0f, -128.0f}}, // DLC1VQ03Hunter 90, DLC1DawnguardHQ01
    {0x200D06C, 110, 0x2001DBA, 145, 2, 23, 2, true, {-1102.0f, -961.6f, -128.0f}, false, {-1120.0f, -960.0f, -128.0f}, {-1120.0f, -960.0f, -128.0f}}, // DLC1VQ01MiscObjective 110, DLC1DawnguardHQ01
    {0x4016E1F, 260, 0x40142F1, 147, 3, 25, 0, true, {-1872.3f, -7072.7f, 1648.0f}, false, {-1880.0f, -7080.0f, 1652.0f}, {-1880.0f, -7080.0f, 1652.0f}}, // DLC2MQ04 260, DLC2Nchardak01
    {0x4016E1F, 400, 0x40142F1, 150, 3, 25, 0, true, {-1695.9f, -3331.4f, 619.9f}, false, {-1680.0f, -3320.0f, 620.0f}, {-1680.0f, -3320.0f, 620.0f}}, // DLC2MQ04 400, DLC2Nchardak01
    {0x4016E1F, 460, 0x40142F1, 153, 3, 25, 0, true, {4385.9f, -1744.4f, -255.9f}, false, {4360.0f, -1760.0f, -248.0f}, {4360.0f, -1760.0f, -248.0f}}, // DLC2MQ04 460, DLC2Nchardak01
    {0x4018B14, 40, 0x401F288, 156, 3, 25, 0, true, {-2184.0f, -699.0f, -384.0f}, false, {-2200.0f, -720.0f, -384.0f}, {-2200.0f, -720.0f, -384.0f}}, // DLC2RR02 40, DLC2RRUlenTomb
    {0x4019B4A, 20, 0x40142EF, 159, 3, 25, 0, true, {6208.1f, 2748.6f, 1310.0f}, false, {6200.0f, 2720.0f, 1300.0f}, {6200.0f, 2720.0f, 1300.0f}}, // DLC2SV01 20, DLC2VahloksTomb01
    {0x4019B4A, 45, 0x40142EF, 162, 4, 25, 0, false, {0.0f, 0.0f, 0.0f}, false, {-2440.0f, -9600.0f, -1025.0f}, {16362.0f, 3640.0f, 1312.0f}}, // DLC2SV01 45, DLC2VahloksTomb01
    {0x4019B4A, 333, 0x40142EF, 166, 3, 25, 0, false, {0.0f, 0.0f, 0.0f}, false, {3840.0f, -5720.0f, -467.0f}, {16362.0f, 3640.0f, 1312.0f}}, // DLC2SV01 333, DLC2VahloksTomb01
    {0x4019B4A, 335, 0x40142EF, 169, 3, 25, 0, false, {0.0f, 0.0f, 0.0f}, false, {3840.0f, -5720.0f, -467.0f}, {16362.0f, 3640.0f, 1312.0f}}, // DLC2SV01 335, DLC2VahloksTomb01
};

// Doors that only another quest would open
inline constexpr ShutIn Doors[] = {
    {0x93BCD, 0x133C6, 172, 4, "Delphine waits for you in the hidden room. The way leads through the wardrobe in her bedroom."},
    {0x93BCD, 0x133C6, 176, 2, "The hidden room in the inn is open. The way leads through the wardrobe in Delphine's bedroom."},
};
}
