#pragma once

struct ConnectedEvent;

/**
 * @brief Keeps what the figure of a partner does to a thing away from this save's scripts.
 *
 * Trigger boxes, targets and puzzles rarely ask who has set them off, and most of them move a quest, give something to "the
 * player" or shut a way. To them a partner's figure is somebody like this player. Everybody sets off their own.
 */
struct BystanderService
{
    BystanderService(entt::dispatcher& aDispatcher) noexcept;
    ~BystanderService() noexcept = default;

    TP_NOCOPYMOVE(BystanderService);

    void OnConnected(const ConnectedEvent&) noexcept;

    // Takes the game's own function that tells a script how many stand in a box, and returns the one to use instead.
    [[nodiscard]] static void* CountHeard(void* apCount) noexcept;

private:
    entt::scoped_connection m_connectedConnection;
};
