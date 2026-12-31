#include <Gardner/GeneratedGates.h>
#include <Gardner/GeneratedPlaces.h>
#include <catch2/catch.hpp>
#include <limits>
#include <map>
#include <set>

using namespace Gardner;

namespace
{
// One player's own quests, as the client reads them
struct Save
{
    std::map<uint32_t, std::set<uint16_t>> Done;
    std::set<uint32_t> Running;
    std::set<uint32_t> Filled; // quests with somebody in their first role

    int32_t operator()(const Story::Check& acCheck) const
    {
        const auto it = Done.find(acCheck.About);
        switch (acCheck.Asks)
        {
        case Story::Fact::Done: return it != Done.end() && it->second.contains(acCheck.Stage);
        case Story::Fact::Running: return Running.contains(acCheck.About);
        case Story::Fact::Stage: return it != Done.end() && !it->second.empty() ? *it->second.rbegin() : 0;
        case Story::Fact::Filled: return acCheck.Stage == 0 && Filled.contains(acCheck.About);
        default: break;
        }
        FAIL("No list asks for this");
        return 0;
    }
};

bool Visit(const Save& acSave, uint32_t aCell, uint32_t aWorld = 0)
{
    return Opened(Places::Closed, Places::Checks, aCell, aWorld, acSave);
}

Refusal Depart(const Save& acSave, uint32_t aCell, uint32_t aWorld = 0, Departure aFrom = {})
{
    aFrom.Needed = Needed(Places::Held, Places::Checks, aCell, aWorld, acSave);
    aFrom.Stranded = Stranded(Places::Closed, Places::Checks, aCell, aWorld, acSave);
    return Leave(aFrom);
}

// A place, the quest that opens it to visits, stages that aren't enough and the one that is
struct Room
{
    const char* Name;
    uint32_t Id, Quest;
    std::set<uint16_t> Before;
    uint16_t Opens;
};

void CheckRooms(std::initializer_list<Room> aRooms)
{
    for (const auto& [name, id, quest, before, opens] : aRooms)
    {
        INFO(name);
        Save mine{{{quest, before}}, {quest}};
        REQUIRE_FALSE(Visit(mine, id, id));
        mine.Done[quest].insert(opens);
        REQUIRE(Visit(mine, id, id));
    }
}

constexpr uint32_t kOutdoors = 0x12345, kTamriel = 0x3C, kBlackreach = 0x1EE62, kInn = 0x1605E;
constexpr uint32_t kEmbassy = 0x7C98B, kEmbassyYard = 0x923C, kSkuldafn = 0x278DD, kSovngarde = 0x2EE41, kHallOfValor = 0x95C44, kSanctuary = 0xAD5A1;
constexpr uint32_t kSoulCairn = 0x2001408, kForgottenVale = 0x2000BB5, kBalcony = 0x2000CD2, kApocrypha = 0x401C0B2;
constexpr uint32_t kDiplomaticImmunity = 0x35D5F, kWorldEatersEyrie = 0x46EF0, kSovngardeQuest = 0x46EF1, kWithFriendsLikeThese = 0x1EA51;
constexpr uint32_t kDestroyTheBrotherhood = 0x934FB, kChasingEchoes = 0x200284F, kTouchingTheSky = 0x2002853, kBlackBook = 0x4016E21;
constexpr uint32_t kAncestorGlade = 0x20048C7, kMercersCave = 0x466CB, kUnseenVisions = 0x2002852, kBlindsighted = 0x21554, kAgainstMiraak = 0x40179D7;
constexpr uint32_t kNightcallerTemple = 0x9AA4A, kWakingNightmare = 0x242AF, kAbandonedHouse = 0x18BE9, kHouseOfHorrors = 0x22F08;
constexpr uint32_t kForge = 0x2005734, kForgeQuest = 0x200CFFF;
}

TEST_CASE("Nobody visits a friend where only their own story can take them", "[gardner.travel]")
{
    Save mine;
    REQUIRE(Visit(mine, kInn));
    REQUIRE(Visit(mine, kOutdoors, kTamriel));
    REQUIRE(Visit(mine, kOutdoors, kBlackreach));
    REQUIRE_FALSE(Visit(mine, kEmbassy));
    REQUIRE_FALSE(Visit(mine, kOutdoors, kSoulCairn));

    // The party at the embassy still waits for its guest until the quest has seen them leave.
    mine.Done[kDiplomaticImmunity] = {10, 100};
    REQUIRE_FALSE(Visit(mine, kEmbassy));
    mine.Done[kDiplomaticImmunity].insert(230);
    REQUIRE(Visit(mine, kEmbassy));
    REQUIRE_FALSE(Visit(mine, kOutdoors, kSoulCairn));
    mine.Done[kChasingEchoes] = {200};
    REQUIRE(Visit(mine, kOutdoors, kSoulCairn));

    // Whoever has finished the main quest can't walk back into Sovngarde either.
    mine.Done[kWorldEatersEyrie] = {60, 300};
    mine.Done[kSovngardeQuest] = {10, 300};
    REQUIRE_FALSE(Visit(mine, kOutdoors, kSovngarde));
    REQUIRE_FALSE(Visit(mine, kHallOfValor));
    REQUIRE_FALSE(Visit(mine, kOutdoors, kApocrypha));
}

TEST_CASE("An outdoor place can ask for more than the land around it", "[gardner.travel]")
{
    Save mine;
    REQUIRE_FALSE(Visit(mine, kOutdoors, kForgottenVale));
    mine.Done[kTouchingTheSky] = {50, 55};
    REQUIRE(Visit(mine, kOutdoors, kForgottenVale));
    REQUIRE_FALSE(Visit(mine, kBalcony, kForgottenVale));
    mine.Done[kTouchingTheSky].insert(120);
    REQUIRE(Visit(mine, kBalcony, kForgottenVale));
}

TEST_CASE("The inner rooms of a place open when the player's own quest has come that far", "[gardner.travel]")
{
    // The rooms on the way there bring in somebody for the next scene. Whoever skips them can lose the controls to a scene that
    // never ends.
    CheckRooms({{"Irkngthand01", 0x52CB5, kBlindsighted, {}, 10},
                {"Irkngthand02", 0x7614C, kBlindsighted, {10, 20, 30, 33}, 35},
                {"Irkngthand03", 0x527F2, kBlindsighted, {10, 20, 30, 33}, 35},
                {"Irkngthand04", kMercersCave, kBlindsighted, {10, 20, 30, 33}, 35},
                {"SnowVeilSanctum01", 0x15208, 0x21551, {10, 20, 30}, 35},
                {"SnowVeilSanctum02", 0x25E24, 0x21551, {10, 20, 30, 35, 40, 45}, 50},
                {"Saarthal01", 0x15220, 0x1F252, {0, 10, 20, 30, 40}, 50},
                {"Saarthal02", 0x1AEC3, 0x1F252, {0, 10, 20, 30, 40}, 50},
                {"TwilightSepulcher01", 0x5B91B, 0x21555, {}, 10},
                {"TwilightSepulcher02", 0x2E521, 0x21555, {10, 20}, 30},
                {"DLC1VampireCastleGuildhall", 0x2000803, 0x2002F65, {5, 6, 7}, 8},
                {"BrinewaterGrottoWorld behind Gulum-Ei", 0x50015, 0x21550, {10, 30, 40, 42}, 45},
                {"BrinewaterGrottoWorld from the sea", 0x50015, 0x21550, {10, 30, 40}, 50},
                {"BrinewaterGrottoWorld with the deed of the dead Gulum-Ei", 0x50015, 0x21550, {10, 30}, 60}});
}

TEST_CASE("Nobody lands behind rocks that only their own quest clears away", "[gardner.travel]")
{
    // The friend has walked past them. In the visitor's own game they still fill the only way out.
    CheckRooms({{"Ustengrav01", 0x270AB, 0x242BA, {5, 10, 30, 140}, 160},
                {"Ustengrav02", 0x152AA, 0x242BA, {5, 10, 30, 140}, 160},
                {"Korvanjund01 with the legion", 0x152A1, 0x2D75C, {1, 10, 20}, 30},
                {"Korvanjund02 with the legion", 0x2954D, 0x2D75C, {1, 10, 20}, 30},
                {"Korvanjund03 with the legion", 0x2954C, 0x2D75C, {1, 10, 20}, 30},
                {"Korvanjund01 with the rebels", 0x152A1, 0x2610B, {1, 10, 20}, 30},
                {"Korvanjund02 with the rebels", 0x2954D, 0x2610B, {1, 10, 20}, 30},
                {"Korvanjund03 with the rebels", 0x2954C, 0x2610B, {1, 10, 20}, 30},
                {"KnifepointRidge01", 0x79F9F, 0x4D8D6, {1, 5, 10, 15}, 20},
                {"FallowstoneCaveWorldEnd", 0x204C7, 0x3B681, {10, 20, 50, 60, 70}, 80},
                {"DustmansCairn01", 0x1528C, 0x6E803, {1, 10, 20}, 30},
                {"DustmansCairn02", 0x2A03A, 0x6E803, {1, 10, 20}, 30},
                {"TolvaldsCave03", 0x275D8, 0x9DD77, {5, 10, 20, 30}, 40}});
    // The ghost at the door only opens it for somebody who hasn't found the three vessels yet. Having them is no way in.
    CheckRooms({{"Valthume00", 0x8CDEE, 0x3ED82, {0, 1, 10}, 3},
                {"Valthume01", 0x33D68, 0x3ED82, {0, 1, 10}, 3},
                {"Valthume02", 0x336FB, 0x3ED82, {0, 1, 10}, 3}});
}

TEST_CASE("Nobody lands behind a door that needs a key from their own quest", "[gardner.travel]")
{
    // A friend's key doesn't open the visitor's own door, neither to come in nor to get out again.
    CheckRooms({{"PotemasCatacombs01", 0x68B99, 0x26C4D, {5, 10, 50, 60}, 100},
                {"PotemasCatacombs02", 0x261C6, 0x26C4D, {5, 10, 50, 60}, 100},
                {"PotemasCatacombs03", 0x263EF, 0x26C4D, {5, 10, 50, 60}, 100},
                {"Mzulft01", 0x1523F, 0x1F256, {0, 10, 20, 25}, 30},
                {"Mzulft02", 0x54B70, 0x1F256, {0, 10, 20, 25}, 30},
                {"Mzulft03", 0x54B6F, 0x1F256, {0, 10, 20, 25}, 30},
                {"WinterholdCollegeArchMageQuarters", 0xCAB92, 0x1F252, {0, 10, 20, 50, 60}, 70},
                {"DawnstarSanctuary", 0x193EE, 0x1EA56, {10, 15, 20, 25, 30}, 40},
                {"RiftenWarehouse", 0x16BDA, 0x85D40, {10, 20}, 30},
                {"BluePalaceWing01", 0x9B238, 0x2AC68, {0, 10}, 45},
                {"BluePalaceWing01 with a stolen key", 0x9B238, 0x2AC68, {0, 10}, 50},
                {"Mistwatch03", 0x42BEC, 0x30B36, {5, 10}, 11},
                {"Mistwatch03 with the key of the dead Christer", 0x42BEC, 0x30B36, {5}, 70},
                {"DLC2GyldenhulBarrow01", 0x40142F6, 0x4024002, {10, 30, 50, 51, 52, 53}, 70},
                {"DLC2RRTempleTomb", 0x4024D9D, 0x4024DFC, {10}, 20}});
    // The own blood opens the first one. Before that its front door and the courtyard behind it let nobody out. In the other two
    // a victory at a partner's side counts for nothing before the own relics or the first steps in the tomb.
    CheckRooms({{"SkyHavenTemple", 0x161EB, 0x36192, {10, 20, 30, 60, 100, 110, 140, 150}, 200},
                {"SkyHavenTempleExterior", 0x7153, 0x36192, {10, 20, 30, 60, 100, 110, 140, 150}, 200},
                {"SkyHavenTempleExterior02", 0x7173, 0x36192, {10, 20, 30, 60, 100, 110, 140, 150}, 200},
                {"Volunruud02", 0x2031A, 0x8ADFA, {0, 10, 13, 14, 20}, 30},
                {"IronbindBarrow01", 0x35604, 0x6CD54, {0, 10}, 30}});
    // During the dinner the doors open one after the other, and the player's own story keeps them there until it is over.
    CheckRooms({{"SolitudeCastleDourEmperorsTower", 0x19454, 0x1EA58, {5, 10, 20, 25, 30, 40, 50, 60, 70, 75}, 200}});
    // No step says that somebody has the keys of these two.
    REQUIRE_FALSE(Visit({{{0x401CAF1, {10, 20, 30, 200}}}}, 0x401DA5D));
    REQUIRE_FALSE(Visit({{{0x240B8, {10, 90, 100}}}}, 0x2529E));
    // Friends may see each other's homes.
    REQUIRE(Visit({}, 0x165A8));
}

TEST_CASE("Nobody lands where walls outside keep everybody away until their own quest", "[gardner.travel]")
{
    // Rubble, ash, vines or invisible walls bar the way. Somebody who has to live for the quest already stands behind them.
    CheckRooms({{"Bthardamz01", 0x361FA, 0x8998D, {1, 5, 10, 15, 20, 21, 30, 31}, 40},
                {"Bthardamz02", 0x361F9, 0x8998D, {1, 5, 10, 15, 20, 21, 30, 31}, 40},
                {"Bthardamz03", 0x30442, 0x8998D, {1, 5, 10, 15, 20, 21, 30, 31}, 40},
                {"GoldenglowEstate01", 0x161FF, 0x2154E, {0, 10, 15, 20}, 30},
                {"GoldenglowEstate02", 0x2D3E8, 0x2154E, {0, 10, 15, 20}, 30},
                {"GoldenglowEstate03", 0x2D3E7, 0x2154E, {0, 10, 15, 20}, 30},
                {"GoldenglowEstate04", 0xA013B, 0x2154E, {0, 10, 15, 20}, 30},
                {"DLC2HighpointTower01", 0x40184F0, 0x40195A1, {0, 5, 10, 100, 200, 250}, 300},
                {"DLC2VahloksTomb01", 0x40142EF, 0x4019B4A, {0, 5}, 10}});
    // The house on Goldenglow has an open back door, so its island counts as well. The shore beside it doesn't.
    for (const uint32_t cell : {0xBCF7, 0xBCF6, 0xBCF5, 0xBCD4, 0xBCD5})
        CheckRooms({{"The island of Goldenglow", cell, 0x2154E, {0, 10, 15, 20}, 30}});
    REQUIRE(Visit({}, 0xBD16, 0x3C));
}

TEST_CASE("Nobody finds the first black book before their own quest leads them to it", "[gardner.travel]")
{
    // It takes the controls for a scene that only starts after this step, and nothing else gives them back.
    CheckRooms({{"DLC2TempleOfMiraak01", 0x40142F0, 0x4017F8F, {0, 5, 10, 20, 22, 25}, 30},
                {"DLC2TempleofMiraak02", 0x4019CD7, 0x4017F8F, {0, 5, 10, 20, 22, 25}, 30}});
}

TEST_CASE("Nobody lands behind Castle Volkihar before their own quest leads there", "[gardner.travel]")
{
    // A script keeps the back doors shut for everybody else. The quest only notices an early find of the journal while it runs.
    CheckRooms({{"DLC1VampireCastleCourtyard", 0x2007202, 0x200284F, {0, 1}, 10},
                {"DLC1VampireCastleDungeon01", 0x200285B, 0x200284F, {0, 1}, 10},
                {"DLC1VampireCastleDungeon02", 0x200285A, 0x200284F, {0, 1}, 10},
                {"DLC1VampireCastleZCell1", 0x2007203, 0x200284F, {0, 1}, 10},
                {"DLC1VampireCastleZCell2", 0x20154D5, 0x200284F, {0, 1}, 10}});
}

TEST_CASE("Nobody finds Mercer's plans before their own quest sends them for these", "[gardner.travel]")
{
    // They only count for somebody who picks them up after this step. In a bag they block the quest for good.
    CheckRooms({{"RiftenMercerFreyHouse", 0x37CC6, 0x21553, {0, 10, 20, 25, 30, 40, 42, 45, 48}, 50}});
}

TEST_CASE("Nobody lands beside Red Eagle before their own sword is in the stone", "[gardner.travel]")
{
    // His better sword only appears if the player's own one is there when he dies, and he never comes back.
    CheckRooms({{"RebelsCairn01", 0xA9194, 0xC1ACC, {0, 10, 20, 21, 22}, 30}});
}

TEST_CASE("A place that a failed quest locks again is closed again", "[gardner.travel]")
{
    // The abandoned house in Markarth has no way out without The House of Horrors.
    Save mine{{{kHouseOfHorrors, {0, 3, 10, 15, 60}}}};
    REQUIRE_FALSE(Visit(mine, kAbandonedHouse)); // The cellar is shut from above.
    mine.Done[kHouseOfHorrors].insert(70);
    REQUIRE(Visit(mine, kAbandonedHouse));
    mine.Done[kHouseOfHorrors].insert(500);
    REQUIRE_FALSE(Visit(mine, kAbandonedHouse));
}

TEST_CASE("A place that a finished quest takes away again is closed again", "[gardner.travel]")
{
    // The rocks in Fellglow Keep come back when the books are in the library, and the doors behind them are gone.
    for (const uint32_t room : {0x3FF10u, 0xC9DABu})
    {
        INFO(std::hex << room);
        Save mine{{{0x1F253, {0, 10, 20}}}};
        REQUIRE_FALSE(Visit(mine, room));
        mine.Done[0x1F253].insert(30);
        REQUIRE(Visit(mine, room));
        mine.Done[0x1F253].insert(200);
        REQUIRE_FALSE(Visit(mine, room));
    }
}

TEST_CASE("Any of several ways into a place is enough", "[gardner.travel]")
{
    REQUIRE_FALSE(Visit({{{kWithFriendsLikeThese, {10, 40}}}}, kSanctuary));
    REQUIRE(Visit({{{kWithFriendsLikeThese, {10, 40, 50}}}}, kSanctuary));
    REQUIRE(Visit({{{kDestroyTheBrotherhood, {35}}}}, kSanctuary));
}

TEST_CASE("Nobody lands behind the fire in the Sanctuary", "[gardner.travel]")
{
    constexpr uint32_t kDeathIncarnate = 0x3CEDA;
    for (const auto& member : {std::pair<uint32_t, std::set<uint16_t>>{kWithFriendsLikeThese, {10, 40, 50}}, {kDestroyTheBrotherhood, {35}}})
    {
        const auto visit = [&](std::set<uint16_t> done) { return Visit({{member, {kDeathIncarnate, std::move(done)}}}, kSanctuary); };
        REQUIRE(visit({}));
        REQUIRE_FALSE(visit({1}));
        REQUIRE_FALSE(visit({1, 5, 7, 10}));
        REQUIRE(visit({1, 15}));
        REQUIRE(visit({1, 15, 30, 60, 200}));
        REQUIRE(visit({1, 200}));
    }
    // Whoever has never been let in stays outside.
    REQUIRE_FALSE(Visit({}, kSanctuary));
}

TEST_CASE("The hall between the doors of Kilkreath is only for those who have opened it", "[gardner.travel]")
{
    constexpr uint32_t kBreakOfDawn = 0x4E4E1;
    for (const auto& [room, opens] : {std::pair<uint32_t, uint16_t>{0x15255, 200}, {0x4624F, 200}, {0x27D1C, 400}})
    {
        REQUIRE_FALSE(Visit({{{kBreakOfDawn, {10, 100}}}}, room));
        REQUIRE(Visit({{{kBreakOfDawn, {10, 100, 200, 300}}}}, room) == (opens == 200));
        REQUIRE(Visit({{{kBreakOfDawn, {10, 100, 200, 300, 400}}}}, room));
    }
}

TEST_CASE("A player's own story keeps them where it needs them", "[gardner.travel]")
{
    Save mine{{{kDiplomaticImmunity, {10}}}, {kDiplomaticImmunity}};
    REQUIRE(Depart(mine, kInn) == Refusal::None);
    REQUIRE(Depart(mine, kEmbassyYard) == Refusal::None);
    mine.Done[kDiplomaticImmunity].insert(100);
    REQUIRE(Depart(mine, kEmbassyYard) == Refusal::Story);
    REQUIRE(Depart(mine, kInn) == Refusal::None);
    mine.Done[kDiplomaticImmunity].insert(230);
    REQUIRE(Depart(mine, kEmbassyYard) == Refusal::None);

    // Between the first step into Skuldafn and the return from Sovngarde there is always one of the two quests.
    mine = {{{kWorldEatersEyrie, {50}}}, {kWorldEatersEyrie}};
    REQUIRE(Depart(mine, kOutdoors, kSkuldafn) == Refusal::None);
    mine.Done[kWorldEatersEyrie].insert(60);
    REQUIRE(Depart(mine, kOutdoors, kSkuldafn) == Refusal::Story);
    REQUIRE(Depart(mine, kOutdoors, kSovngarde) == Refusal::Story);
    mine.Running = {kSovngardeQuest};
    REQUIRE(Depart(mine, kOutdoors, kSovngarde) == Refusal::Story);
    REQUIRE(Depart(mine, kHallOfValor) == Refusal::Story);
    mine.Running.clear();
    REQUIRE(Depart(mine, kHallOfValor) == Refusal::None);

    REQUIRE(Depart({}, kOutdoors, kApocrypha) == Refusal::None);
    REQUIRE(Depart({{}, {}, {kBlackBook}}, kOutdoors, kApocrypha) == Refusal::Story);
}

TEST_CASE("Whoever their own quest has shut in waits until it opens the way again", "[gardner.travel]")
{
    // The gate of the glade falls with the draw knife and opens at the end of the quest.
    Save mine{{{kUnseenVisions, {10}}}, {kUnseenVisions}};
    REQUIRE(Depart(mine, kOutdoors, kAncestorGlade) == Refusal::None);
    mine.Done[kUnseenVisions].insert(20);
    REQUIRE(Depart(mine, kOutdoors, kAncestorGlade) == Refusal::Story);
    mine.Running.clear();
    REQUIRE(Depart(mine, kOutdoors, kAncestorGlade) == Refusal::None);

    // Mercer's cave floods until the player has escaped into the next one.
    mine = {{{kBlindsighted, {10, 30}}}, {kBlindsighted}};
    REQUIRE(Depart(mine, kMercersCave) == Refusal::None);
    for (const uint16_t stage : std::initializer_list<uint16_t>{35, 45, 50})
    {
        mine.Done[kBlindsighted].insert(stage);
        REQUIRE(Depart(mine, kMercersCave) == Refusal::Story);
    }
    mine.Done[kBlindsighted].insert(60);
    REQUIRE(Depart(mine, kMercersCave) == Refusal::None);

    // The stairs to the Aetherium Forge sink behind the player and only rise again when something has been forged.
    mine = {{{kForgeQuest, {27, 30, 44, 45, 46}}}, {kForgeQuest}};
    REQUIRE(Visit(mine, kForge));
    REQUIRE(Depart(mine, kForge) == Refusal::None);
    for (const uint16_t stage : std::initializer_list<uint16_t>{48, 60, 75, 80})
    {
        mine.Done[kForgeQuest].insert(stage);
        REQUIRE(Depart(mine, kForge) == Refusal::Story);
    }
    // The quest sets its last stage and stops. Either is enough to leave.
    Save forged = mine;
    forged.Done[kForgeQuest].insert(255);
    REQUIRE(Depart(forged, kForge) == Refusal::None);
    mine.Running.clear();
    REQUIRE(Depart(mine, kForge) == Refusal::None);

    // The game forgets its reader for the fight against Miraak. The quest would end without him.
    REQUIRE(Depart({{}, {kAgainstMiraak}}, kOutdoors, kApocrypha) == Refusal::Story);
    REQUIRE(Depart({{}, {kAgainstMiraak}}, kInn) == Refusal::None);
}

TEST_CASE("Nobody stays locked in by a story that isn't theirs", "[gardner.travel]")
{
    // Alduin's mist never runs out of enemies, and the game may have switched travel off for the friend's quest.
    const Departure trouble{.Fight = true, .Forbidden = true};
    for (const Place& place : Places::Closed)
    {
        INFO(std::hex << place.Id);
        REQUIRE(Depart({}, place.Id, 0, trouble) == Refusal::None);
        REQUIRE(Depart({}, kOutdoors, place.Id, trouble) == Refusal::None);
        REQUIRE(Depart({}, place.Id, 0, {.Scene = true}) == Refusal::Scene);
    }
    for (const Place& place : Places::Held)
    {
        INFO(std::hex << place.Id);
        REQUIRE(Depart({}, place.Id) == Refusal::None);
    }
}

TEST_CASE("A fight in the player's own story counts like any other", "[gardner.travel]")
{
    // The temple only opens to visitors after the dream, but its own quest fights there long before.
    Save mine{{{kWakingNightmare, {10, 50}}}, {kWakingNightmare}};
    REQUIRE_FALSE(Visit(mine, kNightcallerTemple));
    REQUIRE(Depart(mine, kNightcallerTemple) == Refusal::None);
    REQUIRE(Depart(mine, kNightcallerTemple, 0, {.Fight = true}) == Refusal::Fight);
    REQUIRE(Depart(mine, kNightcallerTemple, 0, {.Forbidden = true}) == Refusal::Forbidden);
    // Without the quest it is a place of somebody else's story again.
    mine.Running.clear();
    REQUIRE(Depart(mine, kNightcallerTemple, 0, {.Fight = true, .Forbidden = true}) == Refusal::None);
}

TEST_CASE("The game's own limits count everywhere else", "[gardner.travel]")
{
    REQUIRE(Leave({}) == Refusal::None);
    REQUIRE(Leave({.Fight = true}) == Refusal::Fight);
    REQUIRE(Leave({.Forbidden = true}) == Refusal::Forbidden);
    REQUIRE(Leave({.Scene = true}) == Refusal::Scene);
    REQUIRE(Leave({.Needed = true}) == Refusal::Story);
    // The reason that lasts longest comes first. The story counts even where nothing is closed.
    REQUIRE(Leave({.Needed = true, .Scene = true, .Fight = true, .Forbidden = true, .Stranded = true}) == Refusal::Story);
    REQUIRE(Leave({.Scene = true, .Fight = true, .Forbidden = true}) == Refusal::Scene);
    REQUIRE(Leave({.Fight = true, .Forbidden = true}) == Refusal::Fight);
}

TEST_CASE("The generated places are sorted and stay inside their checks", "[gardner.travel]")
{
    const auto check = [](std::span<const Place> acPlaces, bool aNeedsChecks)
    {
        uint32_t last = 0;
        for (const Place& place : acPlaces)
        {
            INFO(std::hex << place.Id);
            REQUIRE(place.Id > last);
            REQUIRE(place.First + place.Count <= std::size(Places::Checks));
            REQUIRE((place.Count || !aNeedsChecks));
            if (place.Count)
                REQUIRE_FALSE(Places::Checks[place.First + place.Count - 1].Or);
            last = place.Id;
        }
    };
    check(Places::Closed, false);
    check(Places::Held, true);
}

namespace
{
using Gardner::Travel;
using namespace std::chrono_literals;
const Travel::Time kStart{1h};
const Gardner::SessionBoundary::Stamp kSession{1, 1};

// A player who has clicked, got the answer and was put on the way
Travel OnTheWay(const Gardner::Spot& acFrom, const Gardner::Spot& acTo)
{
    Travel travel;
    const auto ticket = travel.Begin(kStart, 7, kSession);
    REQUIRE(travel.Consume(kStart + 100ms, ticket, 7, kSession));
    travel.Moving(kStart + 100ms, 8, acFrom, acTo, Travel::kFare);
    return travel;
}
}

TEST_CASE("A traveller has arrived near the friend and not only in the same cell", "[gardner.travel]")
{
    const Gardner::Spot inn{0x500, 0.f, 0.f, 0.f}, road{0x3C, 4000.f, 0.f, 0.f}, wood{0x3C, 90000.f, 0.f, 0.f};
    // Right behind the edge of the cell is there as well. The other end of the land and the way there are not.
    auto travel = OnTheWay(inn, road);
    REQUIRE((travel.Reached(road) && travel.Reached({0x3C, 4200.f, 50.f, 0.f})));
    REQUIRE((!travel.Reached(inn) && !travel.Reached(wood) && !travel.Reached({0x3D, 4000.f, 0.f, 0.f}) && !travel.Reached({})));
    // The friend stands in the same room, and the game has not moved the traveller at all.
    travel = OnTheWay({0x500, 1000.f, 0.f, 0.f}, inn);
    REQUIRE((!travel.Reached({0x500, 1000.f, 0.f, 0.f}) && !travel.Reached({0x500, 600.f, 0.f, 0.f}) && travel.Reached({0x500, 10.f, 0.f, 0.f})));
    // A place that is no number is nowhere.
    REQUIRE_FALSE(travel.Reached({0x500, std::numeric_limits<float>::quiet_NaN(), 0.f, 0.f}));
}

TEST_CASE("Nobody pays for a journey that did not happen, and nobody pays twice", "[gardner.travel]")
{
    using Stand = Travel::Stand;
    using Result = Travel::Result;
    const Gardner::Spot from{0x500, 0.f, 0.f, 0.f}, to{0x3C, 100.f, 0.f, 0.f};
    // The game never moved them. After a while they may click again.
    auto travel = OnTheWay(from, to);
    auto now = kStart + 100ms;
    while (now < kStart + 30s)
        REQUIRE((travel.Poll(now += 500ms, Stand::Elsewhere, kSession) == Result::Waiting || now >= kStart + 30s));
    REQUIRE((!travel.Destination && travel.TakeFare() == 0));
    REQUIRE(travel.Begin(now + 3s, 7, kSession));
    // Another save, or the connection is gone
    travel = OnTheWay(from, to);
    REQUIRE((travel.Poll(kStart + 1s, Stand::There, {2, 1}) == Result::Cancelled && travel.TakeFare() == 0));
    travel = OnTheWay(from, to);
    travel.Reset();
    REQUIRE(travel.TakeFare() == 0);
    // It is due after a second beside the friend, once.
    travel = OnTheWay(from, to);
    REQUIRE(travel.Poll(kStart + 500ms, Stand::There, kSession) == Result::Waiting);
    REQUIRE(travel.TakeFare() == 0);
    REQUIRE(travel.Poll(kStart + 1500ms, Stand::There, kSession) == Result::Arrived);
    REQUIRE((travel.TakeFare() == 200 && travel.TakeFare() == 0));
    REQUIRE((travel.Poll(kStart + 3s, Stand::There, kSession) == Result::Waiting && travel.TakeFare() == 0));
}

TEST_CASE("A slow loading screen is no failed journey", "[gardner.travel]")
{
    using Stand = Travel::Stand;
    using Result = Travel::Result;
    // Nobody asks while the game loads. The first question comes after all of the thirty seconds.
    auto travel = OnTheWay({0x500, 0.f, 0.f, 0.f}, {0x3C, 100.f, 0.f, 0.f});
    REQUIRE(travel.Poll(kStart + 50s, Stand::Busy, kSession) == Result::Waiting);
    REQUIRE(travel.Poll(kStart + 50500ms, Stand::There, kSession) == Result::Waiting);
    REQUIRE(travel.Poll(kStart + 51500ms, Stand::There, kSession) == Result::Arrived);
    REQUIRE(travel.TakeFare() == Travel::kFare);
    // Two loads in a row. The second between them does not count as standing there.
    travel = OnTheWay({0x500, 0.f, 0.f, 0.f}, {0x3C, 100.f, 0.f, 0.f});
    REQUIRE(travel.Poll(kStart + 40s, Stand::There, kSession) == Result::Waiting);
    REQUIRE(travel.Poll(kStart + 80s, Stand::There, kSession) == Result::Waiting);
    REQUIRE(travel.Poll(kStart + 81s, Stand::There, kSession) == Result::Arrived);
    // Whoever lies on the ground or reads a book has time. Once they stand somewhere else, it is over after ten seconds.
    travel = OnTheWay({0x500, 0.f, 0.f, 0.f}, {0x3C, 100.f, 0.f, 0.f});
    auto now = kStart + 100ms;
    while (now < kStart + 120s)
        REQUIRE(travel.Poll(now += 500ms, Stand::Busy, kSession) == Result::Waiting);
    const auto up = now;
    while (travel.Poll(now += 500ms, Stand::Elsewhere, kSession) == Result::Waiting)
        REQUIRE(now < up + 11s);
    REQUIRE((now >= up + 10s && travel.TakeFare() == 0));
}

namespace
{
// A save that has one box right in front of it: as if every check of that row held, with everything before that done as well
struct Before
{
    const Gate& Row;
    int32_t operator()(const Story::Check& acCheck) const
    {
        if (acCheck.About != Row.Quest)
            return 0;
        const auto checks = std::span(Gates::Checks).subspan(Row.First, Row.Count);
        for (const auto& check : checks)
            if (check.Asks == acCheck.Asks && check.Stage == acCheck.Stage)
                return check.Is == Story::Relation::Below ? check.Value - 1 : check.Value;
        return acCheck.Asks == Story::Fact::Done && std::any_of(checks.begin(), checks.end(), [&](const auto& acOther)
        { return acOther.Value && acCheck.Stage <= (acOther.Asks == Story::Fact::Stage ? acOther.Value : acOther.Stage); });
    }
};

const Gate* Find(uint32_t aCell, const Gate::Point& acAt, const auto& acSave)
{
    return GateBefore(Gates::Boxes, Gates::Checks, Gates::Rooms, aCell, acAt, acSave, [](const Gate&) { return true; });
}
}

TEST_CASE("Every box behind an entrance waits for its own quest only", "[gardner.travel]")
{
    const Gate* pLast = nullptr;
    for (const Gate& gate : Gates::Boxes)
    {
        INFO(std::hex << gate.Quest << " at " << std::dec << gate.Stage);
        REQUIRE((gate.Count && size_t(gate.First) + gate.Count <= std::size(Gates::Checks) && size_t(gate.Behind) + gate.Behinds <= std::size(Gates::Rooms)));
        REQUIRE((gate.Low.X <= gate.High.X && gate.Low.Y <= gate.High.Y && gate.Low.Z <= gate.High.Z));
        REQUIRE((!pLast || pLast->Quest < gate.Quest || (pLast->Quest == gate.Quest && pLast->Stage < gate.Stage)));
        pLast = &gate;
        const auto checks = std::span(Gates::Checks).subspan(gate.First, gate.Count);
        REQUIRE(std::any_of(checks.begin(), checks.end(), [&](const auto& acCheck) { return acCheck.Asks == Story::Fact::Done && acCheck.Stage == gate.Stage && !acCheck.Value; }));
        // The quest runs, or it is one that begins with this very box.
        const bool begins = checks[0].Asks != Story::Fact::Running;
        REQUIRE((checks[0].About == gate.Quest && (begins ? gate.HasDoor : checks[0].Value == 1)));
        // Whoever comes in through the door stands in front of it. Behind it, the way in is what this player has left out.
        REQUIRE((!gate.HasDoor || !gate.Leads(Gates::Rooms, gate.Room, gate.Door)));
        const Gate::Point inside{gate.High.X + (gate.Far ? 0.f : 5000.f), gate.High.Y, gate.High.Z}, outside{gate.High.X + (gate.Far ? 5000.f : 0.f), gate.High.Y, gate.High.Z};
        REQUIRE(!gate.Leads(Gates::Rooms, gate.Room, outside));
        REQUIRE((gate.IsAtDoor(gate.Room, gate.Door) == gate.HasDoor && !gate.IsAtDoor(0x1605E, gate.Door)));
        REQUIRE(Find(gate.Room, inside, Before{gate}) == &gate);
        REQUIRE((Find(gate.Room, inside, [](const auto&) { return 0; }) == &gate) == begins); // a player without the quest
        for (const uint32_t room : std::span(Gates::Rooms).subspan(gate.Behind, gate.Behinds))
        {
            REQUIRE(room != gate.Room);
            const auto* pFound = Find(room, {}, Before{gate});
            REQUIRE((pFound == &gate || (pFound && pFound->Room == room))); // The next hall can have a box of its own.
        }
        REQUIRE(!Find(0x1605E, inside, Before{gate}));
        // A place that stays closed for as long as the box waits has no use for a door to arrive at.
        const auto opened = [&](const Story::Check& acCheck) { return acCheck.Asks == Story::Fact::Done && (acCheck.About != gate.Quest || acCheck.Stage < gate.Stage); };
        REQUIRE((!gate.HasDoor || Opened(Places::Closed, Places::Checks, gate.Room, 0, opened)));
    }
}

TEST_CASE("The hall of the Greybeards", "[gardner.travel]")
{
    constexpr uint32_t kWay = 0x242BA;
    const auto* pHall = std::find_if(std::begin(Gates::Boxes), std::end(Gates::Boxes), [](const Gate& acGate) { return acGate.Quest == kWay && acGate.Stage == 20; });
    REQUIRE((pHall != std::end(Gates::Boxes) && pHall->HasDoor));
    Save late{{{kWay, {5, 8}}}, {kWay}, {}};
    REQUIRE(Find(pHall->Room, {1000.f, 0.f, -900.f}, late) == pHall);
    REQUIRE(Find(0x96CC, {5000.f, 5000.f, 5000.f}, late) == pHall); // the courtyard behind it
    REQUIRE(!Find(pHall->Room, pHall->Door, late));
    late.Done[kWay].insert(20);
    REQUIRE(!Find(pHall->Room, {1000.f, 0.f, -900.f}, late));
    // Whoever has not been told to come has nothing to begin there.
    REQUIRE(!Find(pHall->Room, {1000.f, 0.f, -900.f}, Save{{{kWay, {}}}, {kWay}, {}}));
}

TEST_CASE("Spots where a friend really stands", "[gardner.travel]")
{
    struct Spot { uint32_t Quest, Room; Gate::Point At; std::set<uint16_t> Done; uint16_t Missed; };
    constexpr uint32_t kWay = 0x242BA, kCrown = 0x2D75C, kSky = 0x2002853, kGlory = 0x1CEF6, kTomb = 0x4019B4A;
    const Spot cSpots[] = {
        {kWay, 0x152AA, {10729.f, 3113.f, -980.f}, {160}, 180},      // the place of the horn
        {kWay, 0x152AA, {9356.f, 4794.f, -704.f}, {160}, 180},       // the back door beside it
        {kWay, 0x152AA, {-1829.f, 167.f, 1024.f}, {160}, 0},         // the way in
        {kCrown, 0x2954C, {-2.f, -167.f, -447.f}, {61, 102, 162}, 171}, // the throne
        {kCrown, 0x2954C, {365.f, 892.f, -500.f}, {61, 102, 162}, 171}, // the book
        {kCrown, 0x2954C, {1386.f, 2272.f, -256.f}, {61, 102, 162}, 0},
        {kCrown, 0x2954C, {-2.f, -167.f, -447.f}, {61}, 102},        // The hall before comes first, although this one has a box as well.
        {kCrown, 0x2954C, {-2.f, -167.f, -447.f}, {}, 61},
        {kCrown, 0x2954C, {-2.f, -167.f, -447.f}, {61, 102, 162, 172}, 0}, // The crown is taken.
        {kCrown, 0x2954D, {0.f, 0.f, -500.f}, {61, 102}, 0},         // Nobody waits at the end of the first hall any more.
        {kCrown, 0x152A1, {-3000.f, 7000.f, -900.f}, {61}, 100},
        {0x3E897, 0x15261, {-4760.f, 1613.f, -1089.f}, {20}, 40},    // Vals Veran
        {0x1F258, 0x1380E, {-153.f, -2330.f, -48.f}, {10}, 30},      // Ancano
        {0x30B36, 0x42BEC, {1061.f, 608.f, -368.f}, {11}, 70},       // Fjola
        {0x7EDE5, 0x152C1, {2400.f, -6700.f, -860.f}, {}, 5},
        {0x7EDE5, 0x152C1, {2400.f, -6700.f, -860.f}, {254, 255}, 0}, // The dungeon is over.
        {kSky, 0x2004346, {4893.f, 1466.f, -2759.f}, {10}, 30},      // Gelebor
        {kSky, 0x2004346, {950.f, 2183.f, 237.f}, {10}, 0},
        {kGlory, 0x15254, {883.f, -1622.f, -1664.f}, {40}, 50},      // the flame
        {kGlory, 0x15254, {-2100.f, 2.f, 0.f}, {40}, 0},
        {kTomb, 0x40142EF, {9277.f, -7000.f, 0.f}, {332}, 333},
        {kTomb, 0x40142EF, {9277.f, -7000.f, 0.f}, {332, 333}, 335},
    };
    for (const auto& spot : cSpots)
    {
        INFO(std::hex << spot.Quest << " in " << spot.Room << std::dec << " wants " << spot.Missed);
        auto done = spot.Done;
        if (spot.Quest == kCrown)
            done.insert(30);
        const auto* pGate = Find(spot.Room, spot.At, Save{{{spot.Quest, done}}, {spot.Quest}, {}});
        REQUIRE((pGate ? pGate->Stage : 0) == spot.Missed);
    }
}

TEST_CASE("The last fight of the vampires begins after everybody has come together", "[gardner.travel]")
{
    constexpr uint32_t kLast = 0x2007C25, kHome = 0x2002F65, kChamber = 0x2019DFE;
    const auto opened = [&](std::set<uint16_t> aDone, bool aVampire)
    { return Opened(Places::Closed, Places::Checks, kChamber, 0, Save{{{kLast, std::move(aDone)}, {kHome, aVampire ? std::set<uint16_t>{180} : std::set<uint16_t>{}}}, {kLast}, {}}); };
    REQUIRE((!opened({}, false) && !opened({}, true) && !opened({10}, false) && !opened({10}, true)));
    REQUIRE((!opened({10, 20}, false) && !opened({10, 20, 30}, false) && opened({10, 20, 30, 40}, false)));
    REQUIRE((opened({10, 20}, true) && opened({10, 50, 60, 200}, false)));
}

TEST_CASE("The box of the friend's own room comes first", "[gardner.travel]")
{
    constexpr Gate cBoxes[] = {{1, 10, 0x10, 0, 1, 0, 1, true, {}, false, {}, {}}, {2, 20, 0x11, 0, 1, 1, 0, true, {}, false, {}, {}}, {3, 30, 0x11, 0, 1, 1, 0, true, {}, false, {}, {}}};
    constexpr Story::Check cChecks[] = {{9, 1, 1, Story::Fact::Done, Story::Relation::Equal, false}};
    constexpr uint32_t cRooms[] = {0x11};
    const auto find = [&](uint32_t aNot) { return GateBefore(cBoxes, cChecks, cRooms, 0x11, {900.f, 0.f, 0.f}, [](const auto&) { return 1; }, [&](const Gate& acGate) { return acGate.Quest != aNot; }); };
    REQUIRE(find(0) == &cBoxes[1]);
    REQUIRE(find(2) == &cBoxes[2]);
    REQUIRE(GateBefore(cBoxes, cChecks, cRooms, 0x11, {900.f, 0.f, 0.f}, [](const auto&) { return 1; }, [](const Gate& acGate) { return acGate.Quest == 1; }) == &cBoxes[0]);
}

TEST_CASE("Nobody is sent to the same door over and over", "[gardner.travel]")
{
    const Gate& first = Gates::Boxes[0];
    const auto now = kStart;
    RecentGates recent;
    REQUIRE(!recent.Has(first, now));
    recent.Note(first, now);
    REQUIRE((recent.Has(first, now) && recent.Has(first, now + 599s) && !recent.Has(first, now + 600s) && !recent.Has(Gates::Boxes[1], now)));
    for (size_t i = 1; i != 7; ++i)
        recent.Note(Gates::Boxes[i], now);
    REQUIRE((!recent.Has(first, now) && recent.Has(Gates::Boxes[1], now) && recent.Has(Gates::Boxes[6], now))); // It keeps the last six.
    Entries entries;
    REQUIRE((!entries.GoesOn("", 0) && !entries.GoesOn("PlayerA", first.Room)));
    entries.Arrive(first, "PlayerA", now);
    REQUIRE((entries.GoesOn("PlayerA", first.Room) && !entries.GoesOn("PlayerB", first.Room) && !entries.GoesOn("", first.Room) && !entries.GoesOn("PlayerA", 0x1605E)));
    entries.Walk(first.Room);
    REQUIRE(entries.GoesOn("PlayerA", first.Room));
    entries.Walk(0x1605E);
    REQUIRE((!entries.GoesOn("PlayerA", first.Room) && entries.Doors.Has(first, now)));
    entries.Arrive(first, "PlayerA", now);
    entries.End();
    REQUIRE((!entries.GoesOn("PlayerA", first.Room) && entries.Doors.Has(first, now)));
}
