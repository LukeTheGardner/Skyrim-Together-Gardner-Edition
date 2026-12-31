#pragma once

#include <map>
#include <vector>

struct World;
struct TransportService;
struct TESObjectCELL;
struct UpdateEvent;
struct NotifyShelves;

/**
 * @brief Shows a party member the books on the shelves in this player's homes, and the other way round.
 *
 * It only ever reads. The game can't be trusted to know a shelf in a room that isn't loaded, so what stood there when the player
 * was at home counts until they come back.
 */
struct ShelfService
{
    ShelfService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~ShelfService() noexcept = default;

    TP_NOCOPYMOVE(ShelfService);

    // The player wants to see the books of this party member.
    void Ask(uint32_t aPlayer) noexcept;

private:
    // Numbers of this game. Those of the server change with the next connection.
    struct Books
    {
        uint32_t Form{}, Count{};
    };
    using Room = std::map<uint32_t, std::vector<Books>>; // by the number of the shelf

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnShelves(const NotifyShelves& acMessage) noexcept;
    void ForgetOtherSaves() noexcept;
    void SendQuestion() noexcept;
    void Answer(uint32_t aPlayer) const noexcept;
    void Show(const NotifyShelves& acMessage) const noexcept;
    void Look() noexcept;
    [[nodiscard]] Room Read(const TESObjectCELL* apCell, const Room& acBefore) const noexcept;

    World& m_world;
    TransportService& m_transport;

    std::map<uint32_t, Room> m_rooms;
    uint64_t m_load{};
    uint64_t m_nextLook{}, m_nextQuestion{};
    uint32_t m_question{}; // whom to ask as soon as the server listens again

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_shelvesConnection;
};
