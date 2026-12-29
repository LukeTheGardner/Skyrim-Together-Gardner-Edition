#include <TiltedOnlinePCH.h>
#include <Systems/ModSystem.h>
#include <Gardner/PluginTable.h>
#include <Games/TES.h>

ModSystem::ModSystem(entt::dispatcher& aDispatcher) noexcept
{
    m_modsConnection = aDispatcher.sink<Mods>().connect<&ModSystem::HandleMods>(this);
}

bool ModSystem::GetServerModId(uint32_t aGameId, uint32_t& aModId, uint32_t& aBaseId) const noexcept
{
    const auto table = m_table.load();
    if (table)
        return table->Encode(aGameId, aModId, aBaseId);
    aModId = aBaseId = 0;
    return false;
}

bool ModSystem::GetServerModId(uint32_t aGameId, GameId& aServerId) const noexcept
{
    return GetServerModId(aGameId, aServerId.ModId, aServerId.BaseId);
}

uint32_t ModSystem::GetGameId(uint32_t aServerId, uint32_t aFormId) const noexcept
{
    const auto table = m_table.load();
    return table ? table->Decode(aServerId, aFormId) : 0;
}

uint32_t ModSystem::GetGameId(const GameId& acGameId) const noexcept
{
    return GetGameId(acGameId.ModId, acGameId.BaseId);
}

void ModSystem::HandleMods(const Mods& acMods) noexcept
{
    Reset();
    const auto* pManager = ModManager::Get();
    if (!pManager || acMods.ModList.empty() || acMods.ModList.size() > 4096)
        return;

    auto table = std::make_shared<Gardner::PluginTable>();
    for (const auto& mod : acMods.ModList)
    {
        auto* pMod = pManager->GetByName(mod.Filename.c_str());
        if (!pMod || !pMod->IsLoaded() || mod.IsLite != pMod->IsLite() ||
            (mod.Id == 0) != (Gardner::PluginName(mod.Filename.c_str()) == "Skyrim.esm") ||
            !table->Add(pMod->GetId(), mod.IsLite, mod.Id))
        {
            spdlog::warn("Missing, ambiguous or incompatible plugin mapping for server slot {}", mod.Id);
            return;
        }
    }
    if (table->Ready())
        m_table.store(std::move(table));
}
