#include <Gardner/FamilySession.h>
#include <catch2/catch.hpp>

TEST_CASE("Only an explicit three-player private session can host the regular family port", "[gardner.family]")
{
    using namespace Gardner;
    constexpr const char* key = "1234567890abcdef1234567890abcdef";
    constexpr auto local = ParseFamily("", "", "");
    REQUIRE(local.Mode == SessionMode::Local);
    REQUIRE(local.Port() == kLabPort);
    REQUIRE_FALSE(local.CanHost(10578, false, false, 3));
    constexpr auto host = ParseFamily("host", "", key);
    REQUIRE(host.Mode == SessionMode::Host);
    REQUIRE(host.Address == kHome);
    REQUIRE(host.Port() == 10578);
    REQUIRE(host.CanHost(10578, false, false, 3));
    REQUIRE_FALSE(host.CanHost(10578, true, false, 3));
    REQUIRE_FALSE(host.CanHost(10578, false, true, 3));
    REQUIRE_FALSE(host.CanHost(10578, false, false, 8));
    REQUIRE_FALSE(host.CanHost(65536 + 10578, false, false, 3));
    REQUIRE_FALSE(host.CanHost(31584, false, false, 3));
    REQUIRE(ParseFamily("host", "", "").Mode == SessionMode::Invalid);
    REQUIRE(ParseFamily("host", "", "1234567890abcdef1234567890abcdeg").Mode == SessionMode::Invalid);
    REQUIRE(ParseFamily("host", "1.2.3.4", key).Mode == SessionMode::Invalid);
    REQUIRE(ParseFamily("", "", key).Mode == SessionMode::Invalid);
    REQUIRE(ParseFamily("rehearsal", "", key).Mode == SessionMode::Rehearsal);
    constexpr auto guest = ParseFamily("join", "192.0.2.1", key);
    REQUIRE(guest.Address == 0xC0000201);
    REQUIRE(guest.Mode == SessionMode::Guest);
    REQUIRE(guest.Port() == 10578);
    REQUIRE_FALSE(guest.CanHost(10578, false, false, 3));
    REQUIRE_FALSE(guest.CanHost(31584, false, false, 3));
    for (const char* p : {"", "127.1", "127.0.0.2", "224.0.0.1", "0.0.0.0", "169.254.9.1", "example.com",
                          "1.2.3.4:5", "1.2.3.4.", "1.02.3.4", "123.256.0.1", "1.2.3.4 ", "1.2.3.4/5", "::1"})
        REQUIRE(ParseFamily("join", p, key).Mode == SessionMode::Invalid);
}

TEST_CASE("Player hosts have no expiry or end-of-session warnings, even with an old config", "[gardner.family]")
{
    using namespace Gardner;
    constexpr auto host = ParseFamily("host", "", "1234567890abcdef1234567890abcdef");
    for (const uint32_t configured : {0u, 120u, 7200u})
    {
        const auto seconds = host.LifetimeSeconds(configured);
        REQUIRE(seconds == 0);
        for (const auto elapsed : {6300000LL, 7140000LL, 7199999LL, 7200000LL, 7200001LL, 86400000LL})
        {
            REQUIRE_FALSE(LifetimeExpired(seconds, elapsed));
            REQUIRE(ExpiryWarning(seconds, elapsed, 0) == 0);
        }
    }
}

TEST_CASE("Local tests stay bounded and rehearsals can exercise an untimed session", "[gardner.family]")
{
    using namespace Gardner;
    constexpr auto local = ParseFamily("", "", "");
    constexpr auto rehearsal = ParseFamily("rehearsal", "", "1234567890abcdef1234567890abcdef");
    REQUIRE(local.LifetimeSeconds(0) == 1);
    REQUIRE(local.LifetimeSeconds(7201) == 7200);
    REQUIRE_FALSE(LifetimeExpired(local.LifetimeSeconds(120), 119999));
    REQUIRE(LifetimeExpired(local.LifetimeSeconds(120), 120000));
    REQUIRE(rehearsal.LifetimeSeconds(0) == 0);
    REQUIRE(LifetimeExpired(rehearsal.LifetimeSeconds(30), 30000));
}

TEST_CASE("Bounded rehearsals warn once per deadline and skip missed intervals", "[gardner.family]")
{
    using Gardner::ExpiryWarning;
    REQUIRE(ExpiryWarning(600, 585000, 0) == 0);
    REQUIRE(ExpiryWarning(7200, 6299999, 0) == 0);
    REQUIRE(ExpiryWarning(7200, 6300000, 0) == 1);
    REQUIRE(ExpiryWarning(7200, 6300001, 1) == 0);
    REQUIRE(ExpiryWarning(7200, 6900000, 1) == 2);
    REQUIRE(ExpiryWarning(7200, 7140000, 2) == 3);
    REQUIRE(ExpiryWarning(7200, 7185193, 1) == 4);
    REQUIRE(ExpiryWarning(7200, 7199999, 4) == 0);
    REQUIRE(ExpiryWarning(7200, 7200193, 0) == 0);
}

#include <Gardner/Playtest.h>

TEST_CASE("Only the host's report stem can select a local note file", "[gardner.family]")
{
    using namespace Gardner;
    using Playtest::Allowed;
    constexpr auto stem = "play-20261224-183000-01aef9";
    REQUIRE(Allowed(SessionMode::Host, false, stem));
    REQUIRE_FALSE(Allowed(SessionMode::Host, true, stem));
    for (auto role : {SessionMode::Guest, SessionMode::Local, SessionMode::Invalid, SessionMode::Rehearsal})
        REQUIRE_FALSE(Allowed(role, false, stem));
    for (const char* p : {"", "../play-20261224-183000-01aef9", "play-20261224-183000-01aef/",
                          "play-20261224-183000-01aef9.json", "play-20261224-183000-01aezz",
                          "play-20261224-183000-01aef:", "play-20261224-183000-01ae.."})
        REQUIRE_FALSE(Allowed(SessionMode::Host, false, p));
}

TEST_CASE("A private note starts empty and cannot carry a second record or an invitation", "[gardner.family]")
{
    using namespace Gardner::Playtest;
    Editor draft;
    REQUIRE_FALSE(draft.Insert(L'1', true));
    REQUIRE_FALSE(draft.Insert(L'\n', false));
    REQUIRE_FALSE(draft.Insert(L'\t', false));
    REQUIRE(draft.Text.empty());
    draft.InitialOne = false;
    REQUIRE(draft.Insert(L'1', true));
    REQUIRE(draft.Insert(L'x', false));
    draft.Cursor = 0;
    draft.Backspace();
    draft.Delete();
    REQUIRE(draft.Text == L"x");
    draft.Cursor = 1;
    draft.Backspace();
    REQUIRE(draft.Text.empty());
    for (size_t i = 0; i < Editor::Limit; ++i)
        draft.Insert(L'a', false);
    REQUIRE_FALSE(draft.Insert(L'z', false));
    REQUIRE(draft.Text.size() == Editor::Limit);
    REQUIRE(Quote("Caius \"down\"\n\\again") == "\"Caius \\\"down\\\"\\\\again\"");
    REQUIRE(PrivateCode("Gardner/test"));
    REQUIRE(PrivateCode("CD2-Gardner/test"));
    REQUIRE(PrivateCode("Do not send gArDner/12"));
    REQUIRE(PrivateCode("192.0.2.10"));
    REQUIRE(PrivateCode("0123456789abcdef0123456789abcdef"));
    REQUIRE_FALSE(PrivateCode("Troll at 1.0 HP. Down again!"));
}

TEST_CASE("Recent observations are bounded and cannot follow the host into a new save or connection", "[gardner.family]")
{
    using namespace Gardner;
    Playtest::Recent events;
    for (uint32_t id = 1; id <= 70; ++id)
        events.Push({5, 9}, {1000 + id, "hit", id});
    uint32_t first = 0, last = 0, count = 0;
    const auto read = [&](const auto& e) { if (!count++) first = e.Server; last = e.Server; };
    events.Visit({6, 9}, 2000, read);
    events.Visit({5, 10}, 2000, read);
    events.Visit({5, 9}, 1000, read);
    REQUIRE(count == 0);
    events.Visit({5, 9}, 2000, read);
    REQUIRE(count == 64);
    REQUIRE(first == 7);
    REQUIRE(last == 70);
    count = 0;
    events.Visit({5, 9}, 16070, read);
    REQUIRE(count == 1);
    events.Push({5, 10}, {4000, "down", 1});
    count = 0;
    events.Visit({5, 10}, 4200, read);
    REQUIRE(count == 1);
    REQUIRE(first == 1);
}
