#include <Services/PartyDropService.h>
#include <Services/PlaytestService.h>
#include <Services/PlayerService.h>
#include <Services/HomeService.h>
#include <Services/StepService.h>
#include <Services/TradeService.h>
#include <World.h>
#include <BSGraphics/BSGraphicsRenderer.h>
#include <Events/UpdateEvent.h>
#include <Events/DisconnectedEvent.h>
#include <ExtraData/ExtraCount.h>
#include <ExtraData/ExtraHealth.h>
#include <Forms/TESObjectCELL.h>
#include <Games/Skyrim/Interface/UI.h>
#include <Games/Skyrim/Interface/Menus/HUDMenuUtils.h>
#include <Gardner/PartyDrop.h>
#include <Messages/RequestGroundDrop.h>
#include <Messages/NotifyGroundDrop.h>
#include <PlayerCharacter.h>
#include <Services/ImguiService.h>
#include <Services/InventoryService.h>
#include <Services/PapyrusService.h>
#include <imgui.h>

using namespace std::chrono_literals;
namespace
{
bool ReadyToTrade(PlayerCharacter* apPlayer) noexcept
{
    auto* ui = UI::Get();
    return apPlayer && apPlayer->parentCell && apPlayer->parentCell->IsAttached() && !apPlayer->IsDead() &&
           !apPlayer->IsStillLoading() && ui && !ui->GetMenuOpen(BSFixedString("Loading Menu")) &&
           !ui->GetMenuOpen(BSFixedString("Main Menu")) && !ui->GetMenuOpen(BSFixedString("ContainerMenu")) &&
           !ui->GetMenuOpen(BSFixedString("InventoryMenu")) && !ui->GetMenuOpen(BSFixedString("Journal Menu")) &&
           !ui->GetMenuOpen(BSFixedString("Console"));
}

// Menus in which a letter can be part of a name, a search or a command, and those that hide what the key is about. A quest asks
// while somebody talks, so a conversation is none of them.
bool Types() noexcept
{
    auto* ui = UI::Get();
    if (!ui)
        return true;
    for (const char* name : {"Console", "Crafting Menu", "RaceSex Menu", "InventoryMenu", "ContainerMenu", "BarterMenu", "GiftMenu", "MagicMenu", "MapMenu", "Journal Menu", "TextEntry Menu", "Main Menu",
                             "Book Menu", "MessageBoxMenu", "TweenMenu", "StatsMenu", "FavoritesMenu", "Training Menu", "Lockpicking Menu", "Sleep/Wait Menu", "Tutorial Menu", "Mod Manager Menu", "CustomMenu", "Loading Menu"})
        if (ui->GetMenuOpen(BSFixedString(name)))
            return true;
    return false;
}

bool PlainForm(TESForm* apItem) noexcept
{
    return apItem && !apItem->IsTemporary() && !apItem->IsDeleted() &&
           (apItem->formType == FormType::Armor || apItem->formType == FormType::Weapon ||
            apItem->formType == FormType::Ammo || apItem->IsConsumable());
}

bool CanPlace() noexcept
{
    auto& vm = World::Get().ctx().at<PapyrusService>();
    return vm.Get("ObjectReference", "PlaceAtMe") && vm.Get("ObjectReference", "DisableNoWait") &&
           vm.Get("ObjectReference", "EnableNoWait") && vm.Get("ObjectReference", "GetActorOwner") &&
           vm.Get("ObjectReference", "GetFactionOwner") && vm.Get("ObjectReference", "Delete");
}

TESObjectREFR* ExactRef(const Gardner::RecentDrop& acTracked) noexcept
{
    auto* object = acTracked.Reference && Gardner::g_boundary.Current(acTracked.Session) ?
        TESObjectREFR::GetByHandle(acTracked.Handle) : nullptr;
    if (!object || object->formID != acTracked.Reference || object->GetHandle().handle.iBits != acTracked.Handle ||
        !object->IsTemporary() || object->IsDeleted() || !PlainForm(object->baseForm) ||
        object->baseForm->formID != acTracked.Base || object->extraData.HasQuestObjectAlias() ||
        object->extraData.Contains(ExtraDataType::AliasInstanceArray))
        return nullptr;
    return object;
}

// The friend gets a new one of the same kind. Whatever makes this one special would be lost, and stolen goods stay with the thief.
// Clothes from a body still carry the mark of the outfit they belonged to. That is worth nothing to anybody.
bool PlainCopy(TESObjectREFR* object, PlayerCharacter* apPlayer, Gardner::OnlyYours& aWhy) noexcept
{
    using enum Gardner::OnlyYours;
    const auto keep = [&aWhy](Gardner::OnlyYours aReason) { aWhy = aReason; return false; };
    auto& extra = object->extraData;
    if (extra.HasQuestObjectAlias() || extra.Contains(ExtraDataType::AliasInstanceArray))
        return keep(Quest);
    if (extra.Contains(ExtraDataType::Enchantment))
        return keep(Enchanted);
    if (extra.Contains(ExtraDataType::Health))
    {
        auto* health = Cast<ExtraHealth>(extra.GetByType(ExtraDataType::Health));
        if (!health || health->fHealth > 1.f)
            return keep(Improved);
    }
    if (extra.Contains(ExtraDataType::Poison))
        return keep(Poisoned);
    if (extra.Contains(ExtraDataType::Charge) || extra.Contains(ExtraDataType::Soul))
        return keep(Used);
    if (extra.Contains(ExtraDataType::TextDisplayData))
        return keep(Named);
    if (extra.Contains(ExtraDataType::Count))
    {
        auto* count = Cast<ExtraCount>(extra.GetByType(ExtraDataType::Count));
        if (!count || count->count != 1)
            return keep(Stack);
    }
    // Only what is written on the thing itself makes it stolen. A hall that belongs to somebody does not.
    if (!extra.Contains(ExtraDataType::Ownership))
        return true;
    using ObjectReference = TESObjectREFR;
    PAPYRUS_FUNCTION(TESForm*, ObjectReference, GetActorOwner);
    PAPYRUS_FUNCTION(TESForm*, ObjectReference, GetFactionOwner);
    auto* owner = s_pGetActorOwner(object);
    return !s_pGetFactionOwner(object) && (!owner || owner == apPlayer->baseForm) ? true : keep(Stolen);
}

// If it can't be on offer right now, the reason is for the log.
TESObjectREFR* Available(const Gardner::RecentDrop& acTracked, PlayerCharacter* apPlayer, const char*& aWhy) noexcept
{
    auto* object = ExactRef(acTracked);
    auto why = Gardner::OnlyYours::No;
    aWhy = !object ? "the game does not know it any more" :
        !CanPlace() ? "a function of the game is missing" :
        object->IsDisabled() || object->IsStillLoading() ? "it is hidden or still loading" :
        object->GetPlace() != apPlayer->GetPlace() || acTracked.Cell != apPlayer->GetPlace() ? "it lies in another place" :
        !Gardner::WithinReach(object->position, apPlayer->position, 1200.f) ? "it lies too far away" :
        Gardner::RecentDrop::Clock::now() - acTracked.Created > 120s ? "two minutes are over" :
        !PlainCopy(object, apPlayer, why) ? Gardner::Why(why) : nullptr;
    return aWhy ? nullptr : object;
}

// Finds an item that is just reaching the ground.
TESObjectREFR* Landed(const Gardner::RecentDrop& acDrop, const PlayerCharacter* apPlayer) noexcept
{
    auto* object = TESObjectREFR::GetByHandle(acDrop.Handle);
    return object && object->IsTemporary() && !object->IsDeleted() && !object->IsStillLoading() && object->baseForm &&
           object->baseForm->formID == acDrop.Base && object->GetPlace() == apPlayer->GetPlace() ? object : nullptr;
}

// Always in the log, but not on the screen again for everything that somebody throws away.
void TellOnlyYours(Gardner::OnlyYours aReason, uint32_t aBase, std::chrono::steady_clock::time_point& aTold) noexcept
{
    spdlog::info("Drop of base {:X} is not offered to the party, reason {}: {}", aBase, static_cast<int>(aReason), Gardner::Why(aReason));
    const auto now = std::chrono::steady_clock::now();
    if (aTold.time_since_epoch().count() && now - aTold < 5min)
        return;
    aTold = now;
    Utils::ShowHudMessage(Gardner::Why(aReason));
}
}

PartyDropService::PartyDropService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport)
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_update = aDispatcher.sink<UpdateEvent>().connect<&PartyDropService::OnUpdate>(this);
    m_draw = m_world.ctx().at<ImguiService>().OnDraw.connect<&PartyDropService::OnDraw>(this);
    m_notify = aDispatcher.sink<NotifyGroundDrop>().connect<&PartyDropService::OnGroundDrop>(this);
    m_disconnect = aDispatcher.sink<DisconnectedEvent>().connect<&PartyDropService::OnDisconnected>(this);
}

bool PartyDropService::Supports(TESForm* apItem) noexcept
{
    return PlainForm(apItem);
}

void PartyDropService::Reset() noexcept
{
    if (m_held.Handle && m_held.Session.Load == Gardner::g_boundary.Load())
    {
        // A link can end between DisableNoWait and confirmation. No Ready
        // packet left this client yet. Undo only in the same loaded save.
        if (!m_readySent)
            Settle(false);
        else
            Unconfirmed();
    }
    m_readySent = false;
    m_claim = {};
    m_offer = {};
    m_held = {};
    m_nearby.clear();
    m_drops.clear();
    m_watching = 0;
    m_stamp = Gardner::g_boundary.Capture();
    std::scoped_lock lock(m_lock);
    m_marker = {};
}

void PartyDropService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    Reset();
    if (std::ranges::any_of(m_open, [](const auto& acOpen) { return !acOpen.End && acOpen.Original.Handle && acOpen.Original.Session.Load == Gardner::g_boundary.Load(); }))
        Utils::ShowHudMessage("The connection broke during a handoff. Your item comes back or arrives once you are on the server again. Don't load a save or close the game before that.");
    // The giver's original may be gone already, and only this game knows that something is still to come.
    else if (std::ranges::any_of(m_open, [](const auto& acOpen) { return !acOpen.End && !acOpen.Original.Handle; }))
        Utils::ShowHudMessage("The connection broke while an item was on its way to you. Go back on the server before you close the game, or it may be lost.");
}

bool PartyDropService::Send(const GroundDrop& acDrop, GroundAction aAction) noexcept
{
    RequestGroundDrop request;
    request.Drop = acDrop;
    request.Drop.Action = aAction;
    return m_transport.IsOnline() && Gardner::g_boundary.Current(m_stamp) && m_transport.Send(request);
}

void PartyDropService::Dropped(uint32_t aHandle, uint32_t aBase, int32_t aCount, const bool aByHand) noexcept
{
    if (!Gardner::g_boundary.Current(m_stamp))
        Reset();
    const auto& party = m_world.GetPartyService();
    const auto* player = PlayerCharacter::Get();
    using enum Gardner::OnlyYours;
    if (!aHandle || !m_transport.IsOnline() || !player || !player->parentCell)
        return;
    if (!aByHand)
    {
        spdlog::info("Drop of base {:X} is not offered, it did not come out of the bag by hand", aBase);
        return;
    }
    if (!party.IsInParty() || party.GetPartyMembers().size() < 2)
    {
        // Nobody misses a marker here, but whoever reads the log later may ask why there was none.
        auto& noted = m_told[No];
        if (!noted.time_since_epoch().count() || Clock::now() - noted >= 5min)
            spdlog::info("Drop of base {:X} is not offered, nobody else is in the party", aBase);
        noted = Clock::now();
        return;
    }
    GameId id;
    const auto reason = !PlainForm(TESForm::GetById(aBase)) ? Kind :
        !m_world.GetModSystem().GetServerModId(aBase, id) || id.ModId ? Expansion :
        !Gardner::Transferable(id) ? Unlisted : aCount != 1 ? Stack : No;
    if (reason != No)
        return TellOnlyYours(reason, aBase, m_told[reason]);

    if (m_drops.size() >= 12)
        m_drops.erase(m_drops.begin());
    m_drops.push_back({m_stamp, Clock::now(), aHandle, 0, aBase, player->GetPlace()});
    // The newest one comes first, that is also the one a barter waits for. During a handoff it waits like the others.
    if (m_held.Handle)
        return;
    Withdraw();
    m_watching = aHandle;
}

void PartyDropService::Withdraw() noexcept
{
    if (m_offer.Drop.Token)
        Send(m_offer.Drop, GroundAction::Withdraw);
    m_offer = {};
    m_watching = 0;
    m_nextPulse = {};
}

void PartyDropService::KeepAll() noexcept
{
    if (m_held.Handle)
        return;
    m_drops.clear();
    Withdraw();
}

// The item on offer is gone, or it is this player's own again.
void PartyDropService::Forget() noexcept
{
    std::erase_if(m_drops, [this](const auto& acDrop) { return acDrop.Handle == m_watching; });
    m_watching = 0;
}

void PartyDropService::MaintainOffer() noexcept
{
    const auto now = Clock::now();
    if (m_drops.empty())
        m_noted.clear();
    if (m_drops.empty() || now < m_nextPulse)
        return;
    // Once for each thing and reason, so an evening's log says why no marker came.
    const auto note = [this](const Gardner::RecentDrop& acDrop, const char* apWhy)
    {
        if (m_noted.emplace(acDrop.Handle, apWhy).second)
            spdlog::info("Drop of base {:X} is not on offer now: {}", acDrop.Base, apWhy);
    };
    if (m_held.Handle || m_world.ctx().at<PlayerService>().IsRescuing())
    {
        if (m_drops.back().Handle != m_held.Handle)
            note(m_drops.back(), m_held.Handle ? "a friend is getting another one" : "a rescue is running");
        return;
    }
    m_nextPulse = now + 500ms;
    auto& service = m_world.ctx().at<InventoryService>();
    auto& party = m_world.GetPartyService();
    auto* player = PlayerCharacter::Get();
    const auto membership = party.GetMembershipId();
    // Between two places the player is nowhere for a moment. That takes nothing back that lies on the ground.
    if (!player || !player->parentCell)
        return;
    if (!membership || !party.IsInParty() || (m_offer.Drop.Token && membership != m_offer.Membership))
    {
        note(m_drops.back(), "the party has changed");
        return KeepAll();
    }

    const auto* ui = UI::Get();
    std::erase_if(m_drops, [&](auto& aDrop)
    {
        if (!aDrop.Reference)
        {
            // Nothing reaches the ground as long as a menu keeps the game still.
            if (ui && ui->numPausesGame)
                aDrop.Created = now;
            auto* object = Landed(aDrop, player);
            if (!object)
            {
                const bool gone = !aDrop.Awaiting(m_stamp, now, player->GetPlace());
                if (gone)
                    note(aDrop, "it has not reached the ground here");
                return gone;
            }
            aDrop.Reference = object->formID;
            auto why = Gardner::OnlyYours::No;
            if (!CanPlace() || PlainCopy(object, player, why))
                return false;
            TellOnlyYours(why, aDrop.Base, m_told[why]);
            return true;
        }
        if (now - aDrop.Created > 120s)
            return true;
        const bool gone = !ExactRef(aDrop);
        if (gone)
            note(aDrop, "the game does not know it any more");
        return gone;
    });
    if (m_watching && std::ranges::none_of(m_drops, [this](const auto& acDrop) { return acDrop.Handle == m_watching; }))
        Withdraw();
    // A barter ends as soon as something is on offer. What lies around from before waits until it is over.
    const bool ready = ReadyToTrade(player);
    if (!ready || (!m_watching && m_world.ctx().at<TradeService>().IsTrading()))
    {
        if (!m_drops.empty())
            note(m_drops.back(), ready ? "a barter is running" : "a menu is open or the game is loading");
        return;
    }
    // Whoever walks away and comes back finds the marker again.
    TESObjectREFR* object = nullptr;
    const auto chosen = std::find_if(m_drops.rbegin(), m_drops.rend(), [&](const auto& acDrop)
    {
        const char* why = nullptr;
        object = Available(acDrop, player, why);
        if (!object)
            note(acDrop, why);
        return object != nullptr;
    });
    if (chosen == m_drops.rend())
        return Withdraw();
    if (chosen->Handle != m_watching)
        Withdraw();
    m_watching = chosen->Handle;
    m_nextPulse = now + 500ms;
    const auto tracked = *chosen;
    auto& drop = m_offer.Drop;
    if (!drop.Token)
    {
        if (!m_world.GetModSystem().GetServerModId(tracked.Base, drop.Base) || !Gardner::Transferable(drop.Base) ||
            !m_world.GetModSystem().GetServerModId(tracked.Cell, drop.Cell))
        {
            note(tracked, "the server does not know it or its place");
            m_offer = {};
            return Forget();
        }
        drop.Token = service.NextSequence();
        drop.Owner = m_transport.GetLocalPlayerId();
        m_offer.Membership = membership;
        Utils::ShowHudMessage("Party drop. Nearby party members can press G at the marker to receive it.");
        spdlog::info("Offering plain party drop {:X}", tracked.Base);
    }
    if (now - m_offer.SeenAt < 1500ms && Gardner::WithinReach(drop.Position, object->position, 12.f))
        return;
    m_offer.SeenAt = now;
    drop.Position = glm::vec3(object->position);
    if (Send(drop, GroundAction::Offer))
        m_world.ctx().at<TradeService>().Offered(tracked.Base, tracked.Created);
}

// The friend may have the item. The original stays hidden until the server says how it ended. Meanwhile other things can be offered.
void PartyDropService::Unconfirmed(const bool aEnded) noexcept
{
    if (!aEnded)
        spdlog::warn("Handoff of party drop {:X} is still open", m_held.Reference);
    m_open.push_back({m_offer.Drop, m_held});
    m_held = {};
    m_offer = {};
    m_readySent = false;
    Forget();
}

void PartyDropService::AdvanceHold() noexcept
{
    std::erase_if(m_open, [this](auto& aOpen)
    {
        const auto now = Clock::now();
        const auto current = Gardner::g_boundary.Capture();
        auto& original = aOpen.Original;
        // What the giver's own save knows of it is all there is. Whoever receives has nothing yet in any save, so a load changes nothing.
        if (original.Handle && original.Session.Load != current.Load)
            return true;
        if (now < aOpen.Next)
            return false;
        if (!aOpen.End)
        {
            // Everybody who is still connected is told. Whoever comes back has to ask.
            if (Send(aOpen.Drop, original.Handle ? GroundAction::Ready : GroundAction::Received))
                aOpen.Next = now + 5s;
            return false;
        }
        if (original.Handle)
        {
            // Another connection does not make it another item. If its place is not loaded, this waits for the player to go back there.
            // The game has made a new object of it then, with the number of the old one.
            original.Session = current;
            if (auto* hidden = Cast<TESObjectREFR>(TESForm::GetById(original.Reference)); hidden && hidden->IsDisabled())
                original.Handle = hidden->GetHandle().handle.iBits;
            if (*aOpen.End == GroundAction::None)
                return false;
            const bool delivered = *aOpen.End == GroundAction::Finish;
            auto* item = CanPlace() ? ExactRef(original) : nullptr;
            if (!item)
            {
                // Whoever has gone on and never comes back would leave it hidden in the save for good.
                if (!aOpen.Told && ReadyToTrade(PlayerCharacter::Get()))
                {
                    aOpen.Told = true;
                    spdlog::warn("Party drop {:X} is not there to be {}, waiting for its place", original.Reference, delivered ? "deleted" : "restored");
                    Utils::ShowHudMessage(delivered ? "Your party member received the drop." :
                                                      "Handoff canceled. Your item lies where you dropped it. Go back there once before you stop playing.");
                }
                return false;
            }
            if (delivered)
            {
                item->Delete();
                if (!aOpen.Told)
                    Utils::ShowHudMessage("Your party member received the drop.");
            }
            else
            {
                using ObjectReference = TESObjectREFR;
                PAPYRUS_FUNCTION(void, ObjectReference, EnableNoWait, bool);
                s_pEnableNoWait(item, false);
                Utils::ShowHudMessage("Handoff canceled. Check your original drop.");
            }
            spdlog::info("Party drop {:X} {}", original.Reference, delivered ? "delivered" : "restored");
            return true;
        }

        m_arrived = now;
        if (*aOpen.End != GroundAction::Finish)
        {
            m_world.ctx().at<TradeService>().Refused(aOpen.Drop.Token);
            Utils::ShowHudMessage("Party handoff canceled. If no new marker appears, ask for the item to be dropped again.");
            return true;
        }
        // From here on it is this player's. Whoever has a menu open gets it afterwards.
        auto* player = PlayerCharacter::Get();
        auto* base = TESForm::GetById(m_world.GetModSystem().GetGameId(aOpen.Drop.Base));
        if (!ReadyToTrade(player) || !CanPlace() || !PlainForm(base))
            return false;
        using ObjectReference = TESObjectREFR;
        PAPYRUS_FUNCTION(TESObjectREFR*, ObjectReference, PlaceAtMe, TESForm*, int32_t, bool, bool);
        auto* item = s_pPlaceAtMe(player, base, 1, false, false);
        if (!item)
        {
            aOpen.Next = now + 1s;
            return false;
        }
        // A returned reference is already a committed placement. Never create a
        // second item just because physics or streaming delayed its 3D.
        m_world.ctx().at<TradeService>().Placed(aOpen.Drop.Owner, aOpen.Drop.Token);
        const bool offering = !m_drops.empty() || m_held.Handle;
        if (item->IsTemporary() && !item->IsDeleted() && item->baseForm == base)
        {
            m_world.ctx().at<InventoryService>().RememberDrop(item->GetHandle().handle.iBits, base->formID);
            spdlog::info("Received party drop {:X} at feet", base->formID);
        }
        Utils::ShowHudMessage(offering ? "Party drop at your feet. Your own offer is still open. Lost it? Use /recoverdrop." :
                                         "Party drop at your feet. Pick it up normally. Lost it? Use /recoverdrop.");
        return true;
    });
    if (!m_held.Handle)
        return;
    const auto elapsed = Clock::now() - m_holdStarted;
    if (m_readySent)
    {
        // The server ends every handoff within half a minute. Ask if nothing came.
        if (elapsed >= 35s)
            Unconfirmed();
        return;
    }
    const auto& party = m_world.GetPartyService();
    auto* player = PlayerCharacter::Get();
    if (elapsed < 2s && ReadyToTrade(player) && m_held.Cell == player->GetPlace() &&
        m_offer.Membership == party.GetMembershipId() && party.IsInParty() &&
        Gardner::WithinReach(m_offer.Drop.Position, player->position, 1280.f))
    {
        // DisableNoWait may only be observable on a later update.
        if (auto* hidden = ExactRef(m_held))
        {
            if (!hidden->IsDisabled())
                return;
            if (Send(m_offer.Drop, GroundAction::Ready))
            {
                m_readySent = true;
                return;
            }
        }
    }
    Send(m_offer.Drop, GroundAction::Cancel);
    Settle(false);
}

// Keep the original, hidden and addressable by its exact handle, until the
// server ends the handoff. No party packet can debit a player's bag.
void PartyDropService::Settle(bool aDelivered) noexcept
{
    if (aDelivered && !m_readySent)
        return;
    // Nothing was hidden, so the item is still on the ground and still offered. The server
    // accepts each token once, so MaintainOffer continues with a new one.
    const bool keep = !aDelivered && !m_held.Handle &&
                      m_offer.Membership == m_world.GetPartyService().GetMembershipId();
    if (m_held.Handle)
    {
        Unconfirmed(true);
        m_open.back().End = aDelivered ? GroundAction::Finish : GroundAction::Cancel;
        return AdvanceHold();
    }
    m_offer = {};
    m_held = {};
    m_readySent = false;
    if (!keep)
        Forget();
}

void PartyDropService::Receive(const GroundDrop& acDrop) noexcept
{
    if (!Gardner::SameDrop(m_claim.Drop, acDrop))
        return;
    const auto claim = std::exchange(m_claim, Seen{});
    m_arrived = Clock::now();
    // The giver's client has hidden the item and shows it again now. It takes a new drop to offer it once more.
    const auto refuse = [&]
    {
        Send(acDrop, GroundAction::Cancel);
        m_world.ctx().at<TradeService>().Refused(acDrop.Token);
        Utils::ShowHudMessage("Nothing was placed. Close menus, stay close and ask for the item to be dropped again.");
    };
    auto* player = PlayerCharacter::Get();
    auto& mods = m_world.GetModSystem();
    auto* base = TESForm::GetById(mods.GetGameId(acDrop.Base));
    if (Clock::now() - claim.SeenAt > 8s || !ReadyToTrade(player) || !CanPlace() || !PlainForm(base) ||
        mods.GetGameId(acDrop.Cell) != player->GetPlace() ||
        m_world.GetPartyService().GetMembershipId() != claim.Membership ||
        !Gardner::WithinReach(acDrop.Position, player->position, 224.f))
        return refuse();

    // Nothing is placed before the server has taken note of this. If the connection breaks now, only the server knows whether it
    // has, and then both sides hear the same.
    if (!Send(acDrop, GroundAction::Received))
        return refuse();
    m_open.push_back({acDrop, {Gardner::g_boundary.Capture()}, {}, Clock::now() + 5s});
}

void PartyDropService::OnGroundDrop(const NotifyGroundDrop& acMessage) noexcept
{
    const auto& drop = acMessage.Drop;
    if (!m_transport.IsOnline() || !drop.Token || !Gardner::Transferable(drop.Base) || !drop.Cell ||
        !Gardner::g_boundary.Current(m_stamp))
        return;
    const auto local = m_transport.GetLocalPlayerId();
    const auto& party = m_world.GetPartyService();
    const auto open = std::ranges::find_if(m_open, [&](const auto& acOpen) { return !acOpen.End && Gardner::SameDrop(acOpen.Drop, drop); });
    if (open != m_open.end() && (drop.Action == GroundAction::Finish || drop.Action == GroundAction::Cancel || drop.Action == GroundAction::None))
    {
        open->End = drop.Action;
        open->Next = {};
        if (drop.Action == GroundAction::None && open->Original.Handle)
            Utils::ShowHudMessage("The server has forgotten your last handoff. Only if your friend has nothing, type /recoverdrop.");
        return;
    }
    if (drop.Owner == local)
    {
        if (!Gardner::SameDrop(m_offer.Drop, drop))
            return;
        if (drop.Action == GroundAction::Finish || drop.Action == GroundAction::Cancel)
            Settle(drop.Action == GroundAction::Finish);
        else if (drop.Action == GroundAction::Hold && !m_held.Handle)
        {
            const auto current = std::ranges::find_if(m_drops, [this](const auto& acDrop) { return acDrop.Handle == m_watching; });
            const auto tracked = m_watching && current != m_drops.end() ? *current : Gardner::RecentDrop{};
            auto* player = PlayerCharacter::Get();
            const char* why = tracked.Handle ? "a menu is open or the party has changed" : "it is not on offer any more";
            auto* item = tracked.Handle && ReadyToTrade(player) &&
                         m_offer.Membership == party.GetMembershipId() ? Available(tracked, player, why) : nullptr;
            if (item && tracked.Base == m_world.GetModSystem().GetGameId(drop.Base) &&
                tracked.Cell == m_world.GetModSystem().GetGameId(drop.Cell) && Gardner::WithinReach(drop.Position, item->position, 48.f))
            {
                using ObjectReference = TESObjectREFR;
                PAPYRUS_FUNCTION(void, ObjectReference, DisableNoWait, bool);
                m_held = tracked;
                m_holdStarted = Clock::now();
                m_readySent = false;
                s_pDisableNoWait(item, false);
                return;
            }
            spdlog::info("A friend asked for the drop of base {:X} and can't have it: {}", drop.Base.BaseId, why ? why : "it has moved");
            Send(drop, GroundAction::Cancel);
            Settle(false);
        }
        return;
    }

    if (drop.Action == GroundAction::Offer)
    {
        const auto& members = party.GetPartyMembers();
        if (!party.IsInParty() || !party.GetMembershipId() ||
            std::find(members.begin(), members.end(), drop.Owner) == members.end())
            return;
        const auto now = Clock::now();
        auto& seen = m_nearby[drop.Owner];
        const bool fresh = !Gardner::SameDrop(seen.Drop, drop) || seen.Membership != party.GetMembershipId();
        if (fresh)
            Utils::ShowHudMessage("A party member dropped an item. Go to its marker and press G.");
        seen = {drop, now, party.GetMembershipId(), fresh ? now : seen.FirstSeen};
    }
    else
    {
        auto it = m_nearby.find(drop.Owner);
        if (it != m_nearby.end() && Gardner::SameDrop(it->second.Drop, drop))
            m_nearby.erase(it);
        if (drop.Action == GroundAction::Release)
            Receive(drop);
        else if (Gardner::SameDrop(m_claim.Drop, drop))
        {
            m_claim = {};
            m_arrived = Clock::now();
            m_world.ctx().at<TradeService>().Refused(drop.Token);
            Utils::ShowHudMessage("Party handoff canceled. If no new marker appears, ask for the item to be dropped again.");
        }
    }
}

// A barter receipt never calls this. The player must explicitly request the
// agreed partner's newly offered item. Do not fall back to a different marker.
uint64_t PartyDropService::RequestTradeItem(uint32_t aOwner, uint32_t aBase, Clock::time_point aSince) noexcept
{
    auto* player = PlayerCharacter::Get();
    auto& mods = m_world.GetModSystem();
    const auto it = m_nearby.find(aOwner);
    if (it == m_nearby.end() || m_claim.Drop.Token || !m_transport.IsOnline() || !Gardner::g_boundary.Current(m_stamp) ||
        !m_world.GetPartyService().IsInParty() || !ReadyToTrade(player) || !CanPlace())
        return 0;
    const auto& seen = it->second;
    const auto& drop = seen.Drop;
    if (seen.FirstSeen < aSince || Clock::now() - seen.SeenAt > 4s ||
        seen.Membership != m_world.GetPartyService().GetMembershipId() || mods.GetGameId(drop.Base) != aBase ||
        mods.GetGameId(drop.Cell) != player->GetPlace() || !PlainForm(TESForm::GetById(aBase)) ||
        !Gardner::WithinReach(drop.Position, player->position, 192.f) || !Send(drop, GroundAction::Claim))
        return 0;

    m_claim = seen;
    m_claim.SeenAt = Clock::now();
    return drop.Token;
}

// Whatever lies near this player comes first, then the quest that a companion has just taken on. A key that was meant for an
// item must not put a quest into the journal. What is typed after a look at the screen is meant as it stands there.
void PartyDropService::Take(const bool aTyped) noexcept
{
    const auto nearest = RequestNearest();
    if (nearest == Nearest::Asked || (!aTyped && Clock::now() - m_arrived < 2s))
        return;
    auto& steps = m_world.ctx().at<StepService>();
    if (nearest == Nearest::InSight && !aTyped)
    {
        if (ReadyToTrade(PlayerCharacter::Get()))
            Utils::ShowHudMessage(steps.Asks() ? "Move closer to the party drop. Type /take for the quest." : "Move closer to an active party drop.");
    }
    else if (!steps.Accept() && (aTyped || !m_nearby.empty()))
        Utils::ShowHudMessage("Move closer to an active party drop.");
}

PartyDropService::Nearest PartyDropService::RequestNearest() noexcept
{
    auto* player = PlayerCharacter::Get();
    if (m_claim.Drop.Token)
        return Nearest::Asked;
    if (!m_transport.IsOnline() || !Gardner::g_boundary.Current(m_stamp) || !m_world.GetPartyService().IsInParty() || !player ||
        !player->parentCell)
        return Nearest::None;
    auto& mods = m_world.GetModSystem();
    const Seen* selected = nullptr;
    float distance = kMarkerRange;
    for (const auto& [id, seen] : m_nearby)
    {
        if (Clock::now() - seen.SeenAt > 4s || seen.Membership != m_world.GetPartyService().GetMembershipId() ||
            mods.GetGameId(seen.Drop.Cell) != player->GetPlace() ||
            !Gardner::WithinReach(seen.Drop.Position, player->position, distance) ||
            !PlainForm(TESForm::GetById(mods.GetGameId(seen.Drop.Base))))
            continue;
        distance = glm::distance(glm::vec3(player->position), glm::vec3(seen.Drop.Position));
        selected = &seen;
    }
    if (!selected)
        return Nearest::None;
    if (distance > 192.f || !ReadyToTrade(player) || !CanPlace() || !Send(selected->Drop, GroundAction::Claim))
        return Nearest::InSight;
    m_claim = *selected;
    m_claim.SeenAt = Clock::now();
    return Nearest::Asked;
}

void PartyDropService::OnUpdate(const UpdateEvent&) noexcept
{
    if (!Gardner::g_boundary.Current(m_stamp) || (m_held.Handle && !m_transport.IsOnline()))
        Reset();
    AdvanceHold();
    const bool online = m_transport.IsOnline();
    const auto now = Clock::now();
    if (online)
        MaintainOffer();
    if (online && m_claim.Drop.Token && now - m_claim.SeenAt > 9s)
    {
        Send(m_claim.Drop, GroundAction::Cancel);
        m_world.ctx().at<TradeService>().Refused(m_claim.Drop.Token);
        m_claim = {};
        m_arrived = now;
        Utils::ShowHudMessage("Party handoff timed out. Check the original drop.");
    }
    // The update callback can run off the window's message queue. Use
    // Skyrim's own window and ignore a key held through focus or chat.
    auto* window = BSGraphics::GetMainWindow();
    const bool active = window && window->IsForeground() && !m_world.GetOverlayService().GetActive() && !PlaytestService::Writing();
    const bool key = active && (GetAsyncKeyState(Key) & 0x8000) != 0;
    const bool meant = key && !Types();
    auto rescue = m_world.ctx().at<PlayerService>().OfferRescue(meant);
    // Something at this player's feet and a quest that waits for an answer come before a friend's door.
    const auto* pSelf = PlayerCharacter::Get();
    const bool atHand = pSelf && pSelf->parentCell && std::ranges::any_of(m_nearby, [&](const auto& aPair)
    {
        const auto& drop = aPair.second.Drop;
        return now - aPair.second.SeenAt <= 4s && m_world.GetModSystem().GetGameId(drop.Cell) == pSelf->GetPlace() && Gardner::WithinReach(drop.Position, pSelf->position, 192.f);
    });
    const auto home = !rescue.TakesKey && !atHand && !m_world.ctx().at<StepService>().Asks() && !m_world.GetOverlayService().GetActive() ?
                          m_world.ctx().at<HomeService>().Offer() : HomeService::Prompt{};
    if (meant && !m_keyDown && home.TakesKey)
        m_world.ctx().at<HomeService>().Answer();
    else if (online && meant && !m_keyDown && !rescue.TakesKey)
        Take(false);
    m_keyDown = !active || key;
    Marker marker;
    if (!m_nearby.empty())
    {
        auto* player = PlayerCharacter::Get();
        const auto& party = m_world.GetPartyService();
        auto& mods = m_world.GetModSystem();
        std::erase_if(m_nearby, [&](const auto& aPair) {
            return now - aPair.second.SeenAt > 4s || aPair.second.Membership != party.GetMembershipId();
        });
        if (ReadyToTrade(player) && !m_world.GetOverlayService().GetActive())
        {
            float nearest = kMarkerRange;
            for (const auto& [id, seen] : m_nearby)
            {
                const auto& drop = seen.Drop;
                if (mods.GetGameId(drop.Cell) != player->GetPlace() ||
                    !Gardner::WithinReach(drop.Position, player->position, nearest))
                    continue;
                auto* item = TESForm::GetById(mods.GetGameId(drop.Base));
                if (!PlainForm(item))
                    continue;
                nearest = glm::distance(glm::vec3(player->position), glm::vec3(drop.Position));
                NiPoint3 point{}, screen{};
                point.x = drop.Position.x;
                point.y = drop.Position.y;
                point.z = drop.Position.z + 20.f;
                const bool projected = HUDMenuUtils::WorldPtToScreenPt3(point, screen) &&
                                       screen.x >= 0.f && screen.x <= 1.f && screen.y >= 0.f && screen.y <= 1.f;
                const auto* name = item->GetName();
                marker.X = projected ? screen.x : .5f;
                marker.Y = projected ? 1.f - screen.y : .79f;
                marker.Text = name && *name ? name : "Party drop";
                marker.Text += m_claim.Drop.Token ? "   Receiving..." : nearest <= 192.f ? "   [G] Receive" : "   Party drop";
            }
        }
    }
    if (!rescue.Text.empty() && (rescue.TakesKey || marker.Text.empty()) && !m_world.GetOverlayService().GetActive())
        marker = {.5f, .72f, std::move(rescue.Text)};
    else if (!home.Text.empty())
        marker = {.5f, .72f, home.Text};
    std::scoped_lock lock(m_lock);
    m_marker = std::move(marker);
}

void PartyDropService::OnDraw() noexcept
{
    Marker marker;
    {
        std::scoped_lock lock(m_lock);
        if (m_marker.Text.empty())
            return;
        marker = m_marker;
    }
    auto* draw = ImGui::GetForegroundDrawList();
    const auto size = ImGui::CalcTextSize(marker.Text.c_str());
    const auto viewport = ImGui::GetIO().DisplaySize;
    if (viewport.x < size.x + 40.f || viewport.y < size.y + 70.f)
        return;
    float x = std::clamp(marker.X * viewport.x, size.x * .5f + 18.f, viewport.x - size.x * .5f - 18.f);
    float y = std::clamp(marker.Y * viewport.y, size.y + 43.f, viewport.y - 16.f);
    const float left = x - size.x * .5f;
    draw->AddRectFilled({left - 12.f, y - size.y - 30.f}, {left + size.x + 12.f, y - 14.f}, IM_COL32(10, 19, 27, 220), 4.f);
    draw->AddText({left, y - 22.f - size.y}, IM_COL32(209, 244, 235, 255), marker.Text.c_str());
    draw->AddTriangleFilled({x - 6.f, y - 9.f}, {x + 6.f, y - 9.f}, {x, y - 2.f}, IM_COL32(149, 228, 208, 255));
}
