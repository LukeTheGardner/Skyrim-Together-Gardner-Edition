#pragma once

#include <Gardner/OpenedWays.h>
#include <Gardner/Realm.h>
#include <Gardner/RetiredEncounters.h>
#include <Gardner/RetiredTreasure.h>
#include <map>
#include <string>
#include <vector>

struct World;
struct Player;
struct PlayerJoinEvent;

/**
 * @brief Gives every party a world of its own, and every player who is in no party.
 *
 * Quests live in each player's save. A stranger who kills, robs or moves an NPC must not do it in that save.
 */
class RealmService
{
public:
    RealmService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    TP_NOCOPYMOVE(RealmService);

    // Takes a player over into the world of the party they are in now. Call it after every change of party.
    void Settle(Player* apPlayer) noexcept;

    // What a world remembers about places nobody of it is in at the moment.
    struct Memory
    {
        Gardner::RetiredEncounters Kills;
        Gardner::LateFalls Falls;
        Gardner::RetiredTreasure Chests;
        Gardner::OpenedWays Ways;
    };
    Memory& Remember(Gardner::Realm aRealm) noexcept { return m_memories[aRealm]; }

    // The names of everybody who belongs to a world, also of those who are only loading a save right now.
    [[nodiscard]] std::vector<std::string> MembersOf(Gardner::Realm aRealm) const noexcept;

private:
    void OnPlayerJoin(const PlayerJoinEvent& acEvent) noexcept;
    // A world ends with the last player in it, and what it remembers goes with it.
    void Forget() noexcept;
    bool Inhabited(Gardner::Realm aRealm, const Player* apExcept) const noexcept;

    World& m_world;
    std::map<Gardner::Realm, Memory> m_memories;

    entt::scoped_connection m_joinConnection;
};
