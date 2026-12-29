#include <catch2/catch.hpp>

#include <Gardner/CrashPlace.h>

#include <map>

TEST_CASE("A crash is told by the number of the function it happened in", "[gardner.crash]")
{
    const std::map<unsigned long long, unsigned long long> starts{{0x1000, 11}, {0x1200, 12}, {0x9000, 90}};
    const auto find = [&starts](uint64_t aOffset) { return Gardner::CrashPlace::Find(starts, aOffset); };

    REQUIRE(find(0x1000));
    CHECK(find(0x1000)->Id == 11);
    CHECK(find(0x1000)->Behind == 0);
    CHECK(find(0x11FF)->Id == 11);
    CHECK(find(0x11FF)->Behind == 0x1FF);
    CHECK(find(0x1234)->Id == 12);
    CHECK(find(0x1234)->Behind == 0x34);

    // Before the first one, and in the program that comes after the game
    CHECK_FALSE(find(0xFFF));
    CHECK_FALSE(find(0x9000));
    CHECK_FALSE(find(0x20000));
    CHECK_FALSE(Gardner::CrashPlace::Find(std::map<unsigned long long, unsigned long long>{}, 0x1000));
}

TEST_CASE("Only crash files of this program make room for the next one", "[gardner.crash]")
{
    CHECK(Gardner::IsCrashFile("crash_UTC_2026-12-26_20-58-01.dmp"));
    CHECK_FALSE(Gardner::IsCrashFile("crash_UTC_2026-12-26_20-58-01.dmp.txt"));
    CHECK_FALSE(Gardner::IsCrashFile("crash-2026-12-26.log"));
    CHECK_FALSE(Gardner::IsCrashFile("tp_client.log"));
    CHECK_FALSE(Gardner::IsCrashFile("nocrash_UTC_.dmp"));
}
