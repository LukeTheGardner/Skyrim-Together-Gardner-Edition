#pragma once

#include <Gardner/GeneratedHomeDoors.h>
#include <Gardner/Homes.h>
#include <chrono>
#include <string>

struct World;
struct TransportService;
struct TESObjectREFR;
struct PlayerCharacter;
struct EnterInteriorCellRequest;
struct NotifyPlayerCellChanged;
struct NotifyPlayerJoined;
struct NotifyPlayerLeft;
struct DisconnectedEvent;
struct UpdateEvent;

/**
 * @brief Knows whose home this player is in.
 *
 * Two players can both own Breezehome, and each of them lives in their own. The door leads home as always. Whoever wants to visit a
 * friend says so in front of it. Nothing of a visit is ever written into this player's save.
 */
struct HomeService
{
    HomeService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~HomeService() noexcept = default;

    TP_NOCOPYMOVE(HomeService);

    // Tells the server whose home the room is that this player has come into.
    void Describe(uint32_t aRoom, EnterInteriorCellRequest& arRequest) noexcept;
    // This player has gone into the open.
    void Leave() noexcept;
    // This player is on the way to a friend who is in this room. The way there begins now.
    void Visit(uint32_t aRoom, uint32_t aFriend) noexcept;
    // The journey has come to nothing. Whoever is there already stays a guest.
    void GiveUp() noexcept;
    // Whether a friend is in the same house, in this player's home or in another one. There is no way to pay for.
    [[nodiscard]] bool IsUnderThisRoof(uint32_t aFriend) const noexcept;
    // Whether a friend is in the same room, but in another home
    [[nodiscard]] bool IsApart(uint32_t aRoom, uint32_t aFriend) const noexcept;

    // What the screen says in front of a home where a friend is, or inside one whose door this player can't open
    struct Prompt
    {
        std::string Text;
        bool TakesKey{};
    };
    [[nodiscard]] Prompt Offer() noexcept;
    // The player has pressed the key that the text names.
    void Answer() noexcept;
    // Whoever visits a friend has no key to the door. It lets them out all the same, also without a server.
    static bool LetOut(const TESObjectREFR* apDoor) noexcept;

private:
    void OnPlayerCellChanged(const NotifyPlayerCellChanged& acMessage) noexcept;
    void OnPlayerJoined(const NotifyPlayerJoined& acMessage) noexcept;
    void OnPlayerLeft(const NotifyPlayerLeft& acMessage) noexcept;
    void OnDisconnected(const DisconnectedEvent& acEvent) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    [[nodiscard]] uint32_t FindHost() noexcept;
    [[nodiscard]] bool Owns(uint32_t aRoom) const noexcept;
    void End() noexcept;

    World& m_world;
    TransportService& m_transport;

    // In which room everybody is
    Map<uint32_t, uint32_t> m_rooms;
    // Where this player visits whom, and whether they are there already
    uint32_t m_room{}, m_host{};
    String m_hostName{}; // Every load brings a new number.
    bool m_inside{};
    // What the server knows of this visit: the friend, and the membership in the party in which they are friends
    std::pair<uint32_t, uint64_t> m_told{};
    std::chrono::steady_clock::time_point m_nextLook{};
    // What the last text has offered: a friend, or the way out
    uint32_t m_offered{};
    const Gardner::HomeDoor* m_pWayOut{};

    entt::scoped_connection m_cellConnection;
    entt::scoped_connection m_joinedConnection;
    entt::scoped_connection m_leftConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_updateConnection;
};
