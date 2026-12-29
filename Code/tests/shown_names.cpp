#include <Gardner/ShownNames.h>
#include <catch2/catch.hpp>
#include <vector>

namespace
{
struct Guest
{
    std::string Character, Shown;
    const std::string& GetCharacterName() const { return Character; }
    const std::string& GetUsername() const { return Shown; }
};

// The players on a server. Everybody gets a name when they come.
struct Server
{
    Gardner::ShownNames Names;
    std::vector<Guest> Guests;
    std::string Join(const std::string& aCharacter)
    {
        std::vector<const Guest*> others;
        for (const auto& guest : Guests)
            others.push_back(&guest);
        Guests.push_back({aCharacter, Names.For(aCharacter, others)});
        return Guests.back().Shown;
    }
    void Leave(size_t aIndex) { Guests.erase(Guests.begin() + static_cast<ptrdiff_t>(aIndex)); }
};
}

TEST_CASE("The host can show a character under another name", "[gardner.names]")
{
    Server server;
    REQUIRE(server.Join("-----") == "-----"); // without a file
    REQUIRE(server.Names.Read("\xEF\xBB\xBF# who is who\r\n\r\n ----- = Anna \r\nDragonslayer of the North=Otto\nA = B = Mia-Sophie") == 0);
    REQUIRE(server.Names.Count() == 3);
    server.Guests.clear();
    REQUIRE(server.Join("-----") == "Anna");
    REQUIRE(server.Join("----") == "----");
    REQUIRE(server.Join("dragonslayer of the north ") == "Otto");
    REQUIRE(server.Join("A = B") == "Mia-Sophie");
    REQUIRE(server.Join("Dragonslayer") == "Dragonslayer");
    REQUIRE(server.Join("") == "");
}

TEST_CASE("Two players never get the same shown name", "[gardner.names]")
{
    Server server;
    // The second line would give the name away twice, and the third gives a character a second one.
    REQUIRE(server.Names.Read("One = Anna\nTwo = ANNA\nOne = Otto\nThree = Otto") == 2);
    REQUIRE((server.Join("One") == "Anna" && server.Join("Two") == "Two" && server.Join("Three") == "Otto"));
    // Somebody whose character is really called that comes later, or is there first.
    REQUIRE(server.Join("anna") == "anna 2");
    server.Leave(0);
    server.Leave(2);
    REQUIRE((server.Join("Anna") == "Anna" && server.Join("One") == "One"));
    // Two characters with the same name of their own are as before.
    server.Guests.clear();
    REQUIRE((server.Join("Prisoner") == "Prisoner" && server.Join("Prisoner") == "Prisoner"));
}

TEST_CASE("Whoever comes back before their old connection has ended keeps their shown name", "[gardner.names]")
{
    Server server;
    REQUIRE(server.Names.Read("----- = Anna") == 0);
    REQUIRE((server.Join("-----") == "Anna" && server.Join("-----") == "Anna"));
    server.Leave(0);
    REQUIRE(server.Join("-----") == "Anna");
}

TEST_CASE("Only what everybody can read is a shown name", "[gardner.names]")
{
    Gardner::ShownNames names;
    for (const char* line : {"One", "One =", "= Anna", "=", "One = _____", "One = ---", "One = <b>Anna</b>", "One = Anna\tOtto", "One = \"Anna\"", "One = Anna & Otto",
                             "One = abcdefghijklmnopqrstuvwxy", "One = Ann\xC3", "One = \xFF", "One = Anna\x01", "One = \xE2\x80\xAE" "annA", "One = An\xC0\xAFna",
                             "One = \xE0\x80\xAF", "One = \xEF\xBB\xBF" "Anna", "One = \xF0\x9F\x98\x80", "One = \xED\xA0\x80"})
    {
        INFO(line);
        REQUIRE((names.Read(line) == 1 && !names.Count()));
    }
    for (const char* line : {"One = Anna", "One = abcdefghijklmnopqrstuvwx", "One = O'Neil 2", "One = J. R.", "One = J\xC3\xBCrgen", "One = \xD0\x90\xD0\xBD\xD0\xBD\xD0\xB0",
                             "One = \xE3\x82\xA2\xE3\x83\xB3\xE3\x83\x8A"})
    {
        INFO(line);
        REQUIRE((names.Read(line) == 0 && names.Count() == 1));
    }
    // A file for something else, or one that never ends
    std::string many;
    for (int i = 0; i < 100; ++i)
        many += "Hero " + std::to_string(i) + " = Name " + std::to_string(i) + "\n";
    REQUIRE((names.Read(many) == 36 && names.Count() == Gardner::ShownNames::kMost));
    REQUIRE((names.Read(std::string(5000, '\0')) == 1 && !names.Count()));
    REQUIRE((names.Read("") == 0 && !names.Count()));
}
