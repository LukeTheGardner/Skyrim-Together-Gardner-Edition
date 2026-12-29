#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>
#include <TiltedCore/Platform.hpp>
#include <map>
#include <optional>
#include <set>
#include <catch2/catch.hpp>
#include <Gardner/Gear.h>
#include <Gardner/InventoryPolicy.h>
#include <Gardner/Realm.h>

TEST_CASE("Nocking an arrow or charging a spell strikes nobody", "[gear]")
{
    for (const auto* event : {"bowAttackStart", "BowAttackStart", "crossbowAttackStart", "crossbowDwarvenAttackStart", "MRh_SpellAimedStart",
                              "MRh_WardStart", "RitualSpellStart", "Magic_Equip", "WeapEquip", "weapEquip", "combatStanceStart"})
        REQUIRE_FALSE(Gardner::Swing(0x13005, event));
    for (const auto* event : {"MLh_SpellSelfConcentrationStart", "DualMagic_WardStart", "Dual_Magic_SpellFireForgetR_Start", "blockStart"})
        REQUIRE_FALSE(Gardner::Swing(0x13004, event));
    // A bow can still strike, and what this game can't tell apart counts as a blow.
    for (const auto* event : {"attackStart", "attackStartSprint", "AttackStartH2HRight", "bashStart", "BashFail", "bow", ""})
        REQUIRE(Gardner::Swing(0x13005, event));
    for (const uint32_t action : {0x13004u, 0x13383u, 0x2E2F6u, 0x2E2F7u, 0x50C96u})
        REQUIRE(Gardner::Swing(action, "attackPowerStartInPlace"));
    REQUIRE_FALSE(Gardner::Swing(0x13454, "attackRelease"));
    REQUIRE_FALSE(Gardner::Swing(0x132AF, "WeapEquip"));
}

namespace
{
Inventory::Entry Worn(const GameId& acId, bool aRight = true, bool aLeft = false, int32_t aCount = 1)
{
    Inventory::Entry entry;
    entry.BaseId = acId;
    entry.Count = aCount;
    entry.ExtraWorn = aRight;
    entry.ExtraWornLeft = aLeft;
    return entry;
}

// The server and the partner's game choose again from what was chosen already.
Inventory Display(const Inventory& acSource)
{
    const auto display = Gardner::DisplayEquipment(acSource);
    REQUIRE(Gardner::DisplayEquipment(display) == display);
    REQUIRE(Gardner::ForInventoryPeer(display, true) == display);
    REQUIRE(Gardner::ShareableInventory(display));
    return display;
}
}

TEST_CASE("Gear without a common name hides nothing else", "[gear]")
{
    const GameId cuirass(0, 0x13952), made(0xFFFFFFFF, 0xFF001234), flames(0, 0x12FCD), shout(0, 0x13E07);
    Inventory player;
    player.Entries = {Worn(made), Worn(cuirass), Worn(GameId{})};
    player.CurrentMagicEquipment.LeftHandSpell = made;
    player.CurrentMagicEquipment.RightHandSpell = flames;
    player.CurrentMagicEquipment.Shout = shout;
    auto display = Display(player);
    REQUIRE_FALSE(display.LocalOnly);
    REQUIRE((display.Entries.size() == 1 && display.Entries[0].BaseId == cuirass));
    REQUIRE((!display.CurrentMagicEquipment.LeftHandSpell && display.CurrentMagicEquipment.RightHandSpell == flames && display.CurrentMagicEquipment.Shout == shout));
    player.CurrentMagicEquipment = {flames, made, made};
    display = Display(player);
    REQUIRE((display.CurrentMagicEquipment == MagicEquipment{flames} && display.Entries.size() == 1));

    // A mod can put more things on somebody than a message holds.
    for (uint32_t i = 0; i != 100; ++i)
        player.Entries.push_back(Worn(GameId(0, 0x20000 + i)));
    display = Display(player);
    REQUIRE((!display.LocalOnly && display.Entries.size() == 64 && display.Entries[0].BaseId == cuirass));
}

TEST_CASE("The clothes that a quest gives a player to wear are seen", "[gear]")
{
    // Party clothes for the embassy, and an amulet that starts a scene in the game of whoever puts it on
    const GameId outfit(0, 0xE40DF), boots(0, 0xE40DE), amulet(0, 0x233D0), foreign(2, 0xE40DF);
    Inventory player;
    player.Entries = {Worn(outfit, true, false), Worn(amulet, true, false), Worn(boots, true, false), Worn(foreign, true, false)};
    for (auto& entry : player.Entries)
        entry.IsQuestItem = true;
    const auto display = Display(player);
    REQUIRE((!display.LocalOnly && display.Entries.size() == 2 && display.Entries[0] == Worn(outfit, true, false) && display.Entries[1] == Worn(boots, true, false)));
    // In the bag they are the quest's own business.
    for (auto& entry : player.Entries)
        entry.ExtraWorn = false;
    REQUIRE(Display(player).Entries.empty());
    REQUIRE(Gardner::ForInventoryPeer(player, false).LocalOnly);
}

TEST_CASE("An old amulet starts no scene in the game of somebody else", "[gear]")
{
    // The quest is over for its owner, so it is a necklace like any other. The number belongs to the base game alone.
    const GameId amulet(0, 0x233D0), foreign(3, 0x233D0), boots(0, 0x13951);
    Inventory player;
    player.Entries = {Worn(amulet, true, false), Worn(boots, true, false), Worn(foreign, true, false)};
    const auto display = Display(player);
    REQUIRE((!display.LocalOnly && display.Entries.size() == 2 && display.Entries[0].BaseId == boots && display.Entries[1].BaseId == foreign));
}

TEST_CASE("Two equal weapons are two, a two-handed one is one", "[gear]")
{
    const GameId sword(0, 0x12EB7), bow(0, 0x38340);
    Inventory player;
    player.Entries = {Worn(sword, true, false), Worn(sword, false, true)};
    auto display = Display(player);
    REQUIRE((display.Entries.size() == 1 && display.Entries[0].Count == 2 && display.Entries[0].ExtraWorn && display.Entries[0].ExtraWornLeft));
    std::reverse(player.Entries.begin(), player.Entries.end());
    REQUIRE(Display(player) == display);
    // Neither the size of a stack nor the same hand twice makes a second weapon.
    player.Entries = {Worn(sword, false, true, 9), Worn(sword, false, true, 9)};
    display = Display(player);
    REQUIRE((display.Entries.size() == 1 && display.Entries[0].Count == 1 && !display.Entries[0].ExtraWorn));
    player.Entries = {Worn(bow, true, true)};
    display = Display(player);
    REQUIRE((display.Entries.size() == 1 && display.Entries[0].Count == 1 && display.Entries[0].ExtraWorn && display.Entries[0].ExtraWornLeft));
}

namespace
{
using Gardner::GearPiece;
using Place = Gardner::GearPlace;
using namespace std::chrono_literals;

// An avatar in a game that refuses to put some pieces on and to take others off.
struct Avatar
{
    std::vector<GearPiece> Worn;
    std::set<uint32_t> Refused, Stuck;
    std::map<uint32_t, std::vector<int64_t>> PutOn, TakenOff;
    Gardner::GearWatch Watch;
    Gardner::GearWatch::Clock::time_point Start{1h}, Now{Start};

    void Run(std::chrono::milliseconds aTime)
    {
        for (const auto end = Now + aTime; Now < end; Now += 500ms)
        {
            if (Now < Watch.Next)
                continue;
            for (const auto& step : Watch.Look(Worn, Now))
            {
                const auto form = step.Piece.Form;
                (step.PutOn ? PutOn : TakenOff)[form].push_back((Now - Start) / 1ms);
                if (step.PutOn && !Refused.contains(form))
                    Worn.push_back(step.Piece);
                if (!step.PutOn && !Stuck.contains(form))
                    std::erase(Worn, step.Piece);
            }
        }
    }
    bool Wears(uint32_t aForm, Place aPlace) const { return std::find(Worn.begin(), Worn.end(), GearPiece{aForm, aPlace}) != Worn.end(); }
};
constexpr uint32_t kCuirass = 1, kBoots = 2, kSword = 3, kBow = 4, kArrows = 5, kSpell = 6, kIron = 7;
}

TEST_CASE("One piece that this game refuses costs no other piece", "[gear]")
{
    Avatar avatar;
    avatar.Worn = {{kIron, Place::Body}, {kBoots, Place::Body}};
    avatar.Refused = {kCuirass};
    avatar.Watch.Want({{kCuirass, Place::Body}, {kBoots, Place::Body}, {kSword, Place::RightHand}, {kSpell, Place::LeftHand}, {kArrows, Place::Quiver}});
    avatar.Run(500ms);
    REQUIRE(avatar.Worn.size() == 4);
    REQUIRE((avatar.Wears(kSword, Place::RightHand) && avatar.Wears(kSpell, Place::LeftHand) && avatar.Wears(kArrows, Place::Quiver)));
    REQUIRE_FALSE(avatar.Watch.Settled());
    // The tries grow rarer and end. Nothing else is touched meanwhile, and what was right from the start never.
    avatar.Run(10min);
    REQUIRE(avatar.Watch.Settled());
    REQUIRE(avatar.PutOn[kCuirass] == std::vector<int64_t>{0, 500, 1500, 3500, 7500, 15500});
    REQUIRE((avatar.PutOn[kSword].size() == 1 && avatar.PutOn[kSpell].size() == 1 && avatar.PutOn[kArrows].size() == 1));
    REQUIRE((avatar.PutOn[kBoots].empty() && avatar.TakenOff[kBoots].empty() && avatar.TakenOff[kIron].size() == 1));
}

TEST_CASE("A two-handed weapon is held in both hands", "[gear]")
{
    Avatar avatar;
    avatar.Worn = {{kBow, Place::BothHands}};
    for (const auto place : {Place::BothHands, Place::RightHand, Place::LeftHand})
    {
        avatar.Watch.Want({{kBow, place}});
        avatar.Run(1min);
        REQUIRE((avatar.PutOn.empty() && avatar.TakenOff.empty() && avatar.Watch.Settled()));
    }
    // One hand alone is enough to show it.
    avatar.Worn = {{kBow, Place::RightHand}};
    avatar.Watch.Want({{kBow, Place::BothHands}});
    avatar.Run(1min);
    REQUIRE((avatar.PutOn.empty() && avatar.TakenOff.empty()));
    // The quiver and the body are no hands.
    REQUIRE_FALSE(GearPiece{kBow, Place::BothHands}.Shows({kBow, Place::Quiver}));
    REQUIRE_FALSE(GearPiece{kBow, Place::Body}.Shows({kBow, Place::BothHands}));
    REQUIRE_FALSE(GearPiece{kBow, Place::BothHands}.Shows({kSword, Place::BothHands}));
}

TEST_CASE("Each hand of an avatar has a weapon of its own", "[gear]")
{
    Avatar avatar;
    avatar.Worn = {{kSword, Place::RightHand}};
    avatar.Watch.Want({{kSword, Place::RightHand}, {kSword, Place::LeftHand}});
    avatar.Run(1min);
    REQUIRE((avatar.Wears(kSword, Place::RightHand) && avatar.Wears(kSword, Place::LeftHand)));
    REQUIRE((avatar.PutOn[kSword].size() == 1 && avatar.TakenOff.empty()));
    // The right hand puts its weapon away.
    avatar.Watch.Want({{kSword, Place::LeftHand}});
    avatar.Run(1min);
    REQUIRE(avatar.Worn == std::vector<GearPiece>{{kSword, Place::LeftHand}});
    REQUIRE((avatar.PutOn[kSword].size() == 1 && avatar.TakenOff[kSword].size() == 1));
}

TEST_CASE("An avatar clears its hands before it takes something else", "[gear]")
{
    Gardner::GearWatch watch;
    const Gardner::GearWatch::Clock::time_point now{1h};
    watch.Want({{kArrows, Place::Quiver}, {kSpell, Place::LeftHand}, {kSword, Place::RightHand}, {kCuirass, Place::Body}});
    const auto steps = watch.Look({{kBow, Place::BothHands}, {kIron, Place::Body}}, now);
    std::vector<uint32_t> order;
    for (const auto& step : steps)
        order.push_back(step.Piece.Form);
    REQUIRE(order == std::vector<uint32_t>{kIron, kBow, kCuirass, kSword, kSpell, kArrows});
    REQUIRE((!steps[1].PutOn && steps[2].PutOn));
}

TEST_CASE("New gear of a partner only concerns what changed", "[gear]")
{
    Avatar avatar;
    avatar.Refused = {kCuirass};
    avatar.Watch.Want({{kCuirass, Place::Body}, {kBoots, Place::Body}, {kBow, Place::BothHands}});
    avatar.Run(1min);
    REQUIRE((avatar.PutOn[kCuirass].size() == 6 && avatar.PutOn[kBow].size() == 1));
    // The same gear once more, as after a shout was chosen
    avatar.Watch.Want({{kCuirass, Place::Body}, {kBoots, Place::Body}, {kBow, Place::BothHands}});
    avatar.Run(1min);
    REQUIRE((avatar.PutOn[kCuirass].size() == 6 && avatar.PutOn[kBow].size() == 1));
    // A sword instead of the bow. The boots stay, and the cuirass gets one more try, at once.
    avatar.Watch.Want({{kCuirass, Place::Body}, {kBoots, Place::Body}, {kSword, Place::RightHand}});
    avatar.Start = avatar.Now;
    avatar.Run(1min);
    REQUIRE((avatar.PutOn[kCuirass].size() == 7 && avatar.PutOn[kCuirass].back() == 0));
    REQUIRE((avatar.PutOn[kBoots].size() == 1 && avatar.PutOn[kBow].size() == 1 && avatar.PutOn[kSword].size() == 1 && avatar.TakenOff[kBow].size() == 1));
    // Without the sword the hands are empty, and that try finds the room it needed.
    avatar.Refused.clear();
    avatar.Watch.Want({{kCuirass, Place::Body}, {kBoots, Place::Body}});
    avatar.Run(1min);
    REQUIRE((avatar.Wears(kCuirass, Place::Body) && avatar.Worn.size() == 2 && avatar.PutOn[kCuirass].size() == 8));
}

TEST_CASE("An avatar gets back what it loses, but not for ever", "[gear]")
{
    Avatar avatar;
    avatar.Watch.Want({{kCuirass, Place::Body}, {kSword, Place::RightHand}});
    avatar.Run(1min);
    REQUIRE(avatar.Watch.Settled());
    for (int lost = 0; lost != 20; ++lost)
    {
        std::erase(avatar.Worn, GearPiece{kSword, Place::RightHand});
        avatar.Run(1min);
        REQUIRE(avatar.Wears(kSword, Place::RightHand) == (lost < 5));
    }
    REQUIRE((avatar.PutOn[kSword].size() == 6 && avatar.PutOn[kCuirass].size() == 1));
    // A piece that nobody asked for and that never comes off ends the same way.
    avatar.Stuck = {kIron};
    avatar.Worn.push_back({kIron, Place::Body});
    avatar.Run(10min);
    REQUIRE((avatar.TakenOff[kIron].size() == 6 && avatar.Watch.Settled() && avatar.PutOn[kCuirass].size() == 1));
    // The same gear is no reason to begin again, other gear is worth a single try.
    avatar.Watch.Want({{kCuirass, Place::Body}, {kSword, Place::RightHand}});
    avatar.Run(10min);
    REQUIRE((avatar.TakenOff[kIron].size() == 6 && avatar.PutOn[kSword].size() == 6));
    avatar.Watch.Want({{kCuirass, Place::Body}});
    avatar.Run(10min);
    REQUIRE((avatar.TakenOff[kIron].size() == 7 && avatar.PutOn[kSword].size() == 6));
    avatar.Watch.Want({{kCuirass, Place::Body}, {kIron, Place::Body}});
    avatar.Run(10min);
    REQUIRE((avatar.TakenOff[kIron].size() == 7 && avatar.PutOn[kIron].empty()));
}
