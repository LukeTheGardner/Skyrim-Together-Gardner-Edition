#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>
#include <TiltedCore/Platform.hpp>
#include <catch2/catch.hpp>
#include <Gardner/PluginTable.h>

TEST_CASE("A missing, conflicting or ambiguous load order is not a master mapping", "[profile]")
{
    Mods mods;
    REQUIRE_FALSE(Gardner::ValidManifest(mods));
    mods.ModList.push_back({"Skyrim.esm", 0, false});
    REQUIRE(Gardner::ValidManifest(mods));
    mods.ModList.push_back({"Community.esp", 2, false});
    mods.ModList.push_back({"Addon.esl", 2, true});
    REQUIRE(Gardner::ValidManifest(mods));
    for (const Mods::Entry& invalid : {Mods::Entry{"community.ESP", 1, false}, {"Reuse.esp", 2, false},
                                      {"Stale.esl", 2, true}, {"Invalid.esp", 254, false}, {"Invalid.esl", 4096, true},
                                      {"", 3, false}, {"folder/item.esp", 3, false}})
    {
        mods.ModList.push_back(invalid);
        REQUIRE_FALSE(Gardner::ValidManifest(mods));
        mods.ModList.pop_back();
    }
    mods.ModList.front().Filename = "Other.esm";
    REQUIRE_FALSE(Gardner::ValidManifest(mods));
    mods.ModList.front().Filename = "SKYRIM.ESM";
    REQUIRE(Gardner::ValidManifest(mods));
    mods.ModList.front().IsLite = true;
    REQUIRE_FALSE(Gardner::ValidManifest(mods));
}

TEST_CASE("Plugin reference mapping is bijective across independent load orders", "[profile]")
{
    Gardner::PluginTable a;
    Gardner::PluginTable b;
    GameId item(99, 777);
    auto encode = [&item](const auto& table, uint32_t id) { return table.Encode(id, item.ModId, item.BaseId); };
    REQUIRE_FALSE(encode(a, 0x14));
    REQUIRE(item == GameId{});
    REQUIRE_FALSE(a.Add(1, false, 0));
    REQUIRE_FALSE(a.Add(0, false, 4));
    for (auto* table : {&a, &b})
    {
        REQUIRE(table->Add(0, false, 0));
        REQUIRE(table->Ready());
        REQUIRE(encode(*table, 0x14));
        REQUIRE(item == GameId(0, 0x14));
        REQUIRE(encode(*table, 0xff123456));
        REQUIRE(item == GameId(Gardner::kTempMod, 0x123456));
        REQUIRE(table->Decode(item.ModId, item.BaseId) == 0);
        REQUIRE_FALSE(encode(*table, 0x07123456));
        REQUIRE(item == GameId{});
        REQUIRE_FALSE(encode(*table, 0xfe061abc));
        REQUIRE(item == GameId{});
        REQUIRE(table->Decode(0, 0x01000014) == 0);
    }
    REQUIRE(a.Add(3, false, 1));
    REQUIRE(a.Add(3, true, 2));
    REQUIRE(b.Add(2, false, 1));
    REQUIRE(b.Add(64, true, 2));
    REQUIRE(b.Add(1, false, 3));
    REQUIRE_FALSE(b.Add(4, false, 3));
    REQUIRE_FALSE(b.Add(2, false, 5));
    REQUIRE_FALSE(b.Add(254, false, 5));
    REQUIRE_FALSE(b.Add(4096, true, 5));
    REQUIRE_FALSE(b.Add(7, true, 65536));
    REQUIRE(encode(a, 0x0300babe));
    REQUIRE(item == GameId(1, 0xbabe));
    REQUIRE(b.Decode(item.ModId, item.BaseId) == 0x0200babe);
    REQUIRE(encode(b, 0xfe040abc));
    REQUIRE(item == GameId(2, 0xabc));
    REQUIRE(a.Decode(item.ModId, item.BaseId) == 0xfe003abc);
    REQUIRE(a.Decode(3, 0x14) == 0);
    REQUIRE(a.Decode(2, 0x1abc) == 0);
    REQUIRE(encode(a, 0));
    REQUIRE(item == GameId{});
    REQUIRE(b.Add(4095, true, 65535));
    REQUIRE(encode(b, 0xfeffffff));
    REQUIRE(item == GameId(65535, 4095));
    REQUIRE(b.Decode(item.ModId, item.BaseId) == 0xfeffffff);
}
