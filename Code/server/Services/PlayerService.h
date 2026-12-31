#pragma once

#include <Events/PacketEvent.h>

struct World;
struct Player;
struct ShiftGridCellRequest;
struct EnterInteriorCellRequest;
struct EnterExteriorCellRequest;
struct PlayerRespawnRequest;
struct PlayerLevelRequest;
struct RequestRescue;
struct UpdateEvent;

/**
 * @brief Handles player specific actions that might change the information needed by other clients about that player.
 */
struct PlayerService
{
    PlayerService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~PlayerService() noexcept = default;

    TP_NOCOPYMOVE(PlayerService);

protected:
    void HandleGridCellShift(const PacketEvent<ShiftGridCellRequest>& acMessage) const noexcept;
    void HandleExteriorCellEnter(const PacketEvent<EnterExteriorCellRequest>& acMessage) const noexcept;
    void HandleInteriorCellEnter(const PacketEvent<EnterInteriorCellRequest>& acMessage) const noexcept;
    void OnPlayerRespawnRequest(const PacketEvent<PlayerRespawnRequest>& acMessage) const noexcept;
    void OnPlayerLevelRequest(const PacketEvent<PlayerLevelRequest>& acMessage) const noexcept;

private:
    void OnRescue(const PacketEvent<RequestRescue>& acMessage) noexcept;
    void ExpireRescues(const UpdateEvent&) noexcept;
    void SendReminders(const UpdateEvent&) const noexcept;
    [[nodiscard]] uint32_t HouseOf(const Player* apPlayer, const EnterInteriorCellRequest& acMessage) const noexcept;
    World& m_world;
    // Everybody's home has a number. It goes with the name, because they get a new number of their own with every connection.
    mutable std::unordered_map<std::string, uint32_t> m_houses;
    entt::scoped_connection m_rescueConnection, m_rescueExpiry, m_reminderConnection;

    entt::scoped_connection m_gridCellShiftConnection;
    entt::scoped_connection m_exteriorCellEnterConnection;
    entt::scoped_connection m_interiorCellEnterConnection;
    entt::scoped_connection m_playerRespawnConnection;
    entt::scoped_connection m_playerLevelConnection;
};
