#pragma once

#include <Events/PacketEvent.h>
#include <map>
#include <tuple>

struct World;
struct RequestShelves;

/**
 * @brief Carries the question for a friend's books and its answer between two members of a party. Nothing of it stays here.
 */
struct ShelfService
{
    ShelfService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~ShelfService() noexcept = default;

    TP_NOCOPYMOVE(ShelfService);

private:
    void OnShelves(const PacketEvent<RequestShelves>& acMessage) noexcept;

    World& m_world;
    // From whom, to whom, whether it was a question, and when the latest one went through
    std::map<std::tuple<uint32_t, uint32_t, bool>, uint64_t> m_latest;

    entt::scoped_connection m_shelvesConnection;
};
