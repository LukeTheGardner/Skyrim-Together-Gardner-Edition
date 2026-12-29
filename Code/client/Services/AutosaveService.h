#pragma once

#include <Gardner/Autosave.h>
#include <Gardner/SaveFiles.h>

struct World;
struct UpdateEvent;

/**
 * @brief Saves the game now and then, at a quiet moment.
 *
 * It asks the game for the same autosave as its own quests do. The game names it, says so in the corner and replaces the oldest
 * of three. The settings for autosaves in the menu of the game do not count for it.
 */
struct AutosaveService
{
    AutosaveService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~AutosaveService() noexcept = default;

    TP_NOCOPYMOVE(AutosaveService);

    // Something has happened that nobody wants to do twice. The next autosave comes sooner.
    void Note() noexcept { m_autosave.Worth = true; }

private:
    void OnUpdate(const UpdateEvent& acEvent) noexcept;
    void WatchQuests(double aDelta) noexcept;
    void Stay() noexcept;
    void Confirm(double aDelta) noexcept;
    [[nodiscard]] bool IsQuiet() const noexcept;
    [[nodiscard]] bool IsSettled() const noexcept;

    World& m_world;
    Gardner::Autosave m_autosave{};
    uint64_t m_load{};
    double m_nextLook{};
    double m_silence{}; // seconds of play since this player's last talk, or since they were a beast
    uint32_t m_place{}; // the cell and the spot of the last save or load
    NiPoint3 m_spot{};
    bool m_moved{};
    double m_confirm{}; // seconds until the file of the last save has to be there
    std::optional<std::filesystem::file_time_type> m_before{}; // the newest one when the game was asked
    bool m_warned{};
    bool m_lord{}; // whether the player was a vampire lord at the last look
    bool m_known{};
    Vector<std::pair<uint32_t, uint16_t>> m_quests{}; // the player's own ones, as they were at the last look

    entt::scoped_connection m_updateConnection;
};
