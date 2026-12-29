#pragma once

#include <atomic>
#include <memory>

struct Mods;
struct GameId;
namespace Gardner { class PluginTable; }

// Resolve each local load order only through the authenticated server's plugin table.
struct ModSystem
{
    ModSystem(entt::dispatcher& aDispatcher) noexcept;
    ~ModSystem() = default;

    TP_NOCOPYMOVE(ModSystem);

    bool GetServerModId(uint32_t aGameId, uint32_t& aModId, uint32_t& aBaseId) const noexcept;
    bool GetServerModId(uint32_t aGameId, GameId& aServerId) const noexcept;
    uint32_t GetGameId(uint32_t aServerId, uint32_t aFormId) const noexcept;
    uint32_t GetGameId(const GameId& acGameId) const noexcept;
    bool Ready() const noexcept { return m_table.load() != nullptr; }
    void Reset() noexcept { m_table.store(nullptr); }

private:
    void HandleMods(const Mods& acMods) noexcept;
    entt::scoped_connection m_modsConnection;
    std::atomic<std::shared_ptr<const Gardner::PluginTable>> m_table{};
};
