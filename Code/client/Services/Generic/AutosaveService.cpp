#include <TiltedOnlinePCH.h>

#include <Services/AutosaveService.h>
#include <Services/InventoryService.h>
#include <Services/PapyrusService.h>
#include <Services/PartyDropService.h>
#include <Services/PlayerService.h>
#include <Services/PlaytestService.h>
#include <Services/QuestService.h>
#include <Services/StepService.h>
#include <Services/TradeService.h>

#include <Events/UpdateEvent.h>

#include <AI/Movement/PlayerControls.h>
#include <Gardner/Homes.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESQuest.h>
#include <Forms/TESRace.h>
#include <Games/Misc/MenuTopicManager.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <World.h>

AutosaveService::AutosaveService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&AutosaveService::OnUpdate>(this);
}

void AutosaveService::OnUpdate(const UpdateEvent& acEvent) noexcept
{
    if (const uint64_t load = QuestService::LoadGeneration(); std::exchange(m_load, load) != load)
    {
        m_autosave.Loaded();
        m_known = false;
        m_place = 0;
        m_confirm = 0.;
    }
    const auto* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || pPlayer->IsStillLoading())
    {
        m_autosave.Peace = 0.;
        return;
    }
    Confirm(acEvent.Delta);
    WatchQuests(acEvent.Delta);
    // The menu closes before the last words are over, and many steps and gifts come with their end. See kLastWords in StepService.cpp.
    // Nobody says them while a menu stops the game. Skyrim itself forbids to save while a werewolf or a vampire lord turns back, and
    // for five seconds after that. A werewolf does so by themselves after a while, but somebody can stay a vampire lord all evening.
    const auto* pTopics = MenuTopicManager::Get();
    const auto* pUI = UI::Get();
    const bool lord = pPlayer->IsVampireLord(), beast = pPlayer->race && pPlayer->race->formID == 0xCDD84;
    if (std::exchange(m_lord, lord) != lord || beast || (pTopics && pTopics->menuOpen))
        m_silence = 0.;
    else if (pUI && !pUI->numPausesGame)
        m_silence += std::clamp(acEvent.Delta, 0., 0.25);
    // Whoever leaves the game running over dinner must not find the same minute in all three of them.
    const float x = pPlayer->position.x - m_spot.x, y = pPlayer->position.y - m_spot.y, z = pPlayer->position.z - m_spot.z;
    if (!m_place)
        Stay();
    else if (pPlayer->parentCell->formID != m_place || x * x + y * y + z * z > 64.f * 64.f)
        m_moved = true;
    // Both of these end by themselves, and a save in the middle of them would lack something for ever. So they have no share in kPatience.
    const bool owes = m_world.ctx().at<StepService>().Owes() || m_world.ctx().at<TradeService>().Owes();
    const bool ripe = !owes && m_silence >= 40. && (m_moved || m_autosave.Worth) && m_autosave.Ripe(); // Nobody has to look around before that.
    if (!m_autosave.Due(acEvent.Delta, ripe && IsQuiet(), ripe && IsSettled()))
        return;
    Stay();
    const void* pSave = m_world.ctx().at<PapyrusService>().Get("Game", "RequestAutoSave");
    spdlog::info("Autosave {}", pSave ? "requested" : "not possible in this version of the game");
    m_before = Gardner::LastAutosave(Gardner::SaveFolder());
    m_confirm = pSave && m_before ? 20. : 0.;
    if (!m_before)
        spdlog::info("The save folder can't be read, so nothing tells whether that works");
    GlobalPapyrusFunction<void> save(pSave);
    save();
}

// The game doesn't say whether it has saved. Only the file does.
void AutosaveService::Confirm(const double aDelta) noexcept
{
    if (m_confirm <= 0. || (m_confirm -= std::clamp(aDelta, 0., 0.25)) > 0.)
        return;
    const auto newest = Gardner::LastAutosave(Gardner::SaveFolder());
    if (!newest)
        return;
    if (*newest > *m_before)
    {
        spdlog::info("Autosave written");
        return;
    }
    spdlog::warn("Autosave requested, but no new file has appeared");
    Note(); // The next try comes sooner.
    if (!std::exchange(m_warned, true))
        Utils::ShowHudMessage("The game could not save by itself. Please save by hand now and then.");
}

// The place where the player was at the last save or load. Until they leave it, there is nothing new to keep.
void AutosaveService::Stay() noexcept
{
    const auto* pPlayer = PlayerCharacter::Get();
    m_place = pPlayer->parentCell->formID;
    m_spot = pPlayer->position;
    m_moved = false;
}

// Only what counts for the story, not every stage of everything that runs in the background
void AutosaveService::WatchQuests(const double aDelta) noexcept
{
    if ((m_nextLook -= aDelta) > 0.)
        return;
    m_nextLook = 5.;
    auto quests = m_world.ctx().at<StepService>().Current();
    if (std::exchange(m_known, true) && quests != m_quests)
        Note();
    m_quests = std::move(quests);
}

// Nothing is going on that a player would have to begin with after loading.
bool AutosaveService::IsQuiet() const noexcept
{
    auto* pPlayer = PlayerCharacter::Get();
    auto* pUI = UI::Get();
    if (!pUI || pUI->numPausesGame || m_world.GetOverlayService().GetActive() || PlaytestService::Writing())
        return false;
    const auto* pScene = pPlayer->GetCurrentScene();
    if (!pPlayer->parentCell->IsAttached() || !pPlayer->GetNiNode() || pPlayer->IsDead() || pPlayer->actorState.IsBleedingOut() ||
        !(pPlayer->GetActorValue(ActorValueInfo::kHealth) > 0.f) || pPlayer->IsInCombat() || (pScene && pScene->isPlaying) ||
        !BSInputEnableManager::IsMovementControlsEnabled())
        return false;
    // Whoever visits a friend in their home can't open its door. Alone with such a save, they would never get out.
    if (auto* pKey = TESForm::GetById(Gardner::TownHomeKey(pPlayer->parentCell->formID)); pKey && !pPlayer->GetItemCountInInventory(pKey))
        return false;
    // With partners around, most of these don't stop the game.
    for (const char* pName : {"Dialogue Menu", "BarterMenu", "ContainerMenu", "InventoryMenu", "MagicMenu", "FavoritesMenu", "GiftMenu", "Training Menu", "MapMenu",
                              "Journal Menu", "TweenMenu", "StatsMenu", "MessageBoxMenu", "Book Menu", "Crafting Menu", "Lockpicking Menu", "Sleep/Wait Menu", "Console",
                              "RaceSex Menu", "LevelUp Menu", "Tutorial Menu", "TextEntry Menu", "CustomMenu", "Loading Menu", "Main Menu"})
        if (pUI->GetMenuOpen(BSFixedString(pName)))
            return false;
    return true;
}

// Neither somebody whom this game has switched off for a moment nor half of an exchange belongs into a save.
bool AutosaveService::IsSettled() const noexcept
{
    const auto& drops = m_world.ctx().at<PartyDropService>();
    return !m_world.GetCharacterService().SwitchedOffNow() && !m_world.ctx().at<InventoryService>().AwaitsLoot() && !m_world.GetOverlayService().IsTraveling() &&
           !m_world.ctx().at<TradeService>().IsTrading() && !drops.IsExchanging() && !drops.Waits() && !m_world.ctx().at<PlayerService>().IsRescuing();
}
