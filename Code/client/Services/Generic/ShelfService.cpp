#include <TiltedOnlinePCH.h>

#include <OverlayApp.hpp>

#include <Services/OverlayService.h>
#include <Services/PartyService.h>
#include <Services/ShelfService.h>
#include <Services/TransportService.h>

#include <Events/UpdateEvent.h>
#include <Gardner/GeneratedShelves.h>
#include <Gardner/SessionBoundary.h>
#include <Messages/NotifyShelves.h>
#include <Messages/RequestShelves.h>

#include <Games/References.h>
#include <Forms/TESObjectCELL.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <World.h>

namespace
{
// The game puts a book exactly at its marker, but somebody can bump into it. The markers stand 6 units apart.
constexpr float kReach = 40.f;
constexpr uint64_t kLookEvery = 2000;
// The server passes on one message a second to the same player.
constexpr uint64_t kAskEvery = 1500;

// The room that this player stands in while its things can be read
const TESObjectCELL* ReadableRoom() noexcept
{
    const auto* pPlayer = PlayerCharacter::Get();
    auto* pUI = UI::Get();
    const bool ready = pPlayer && pPlayer->parentCell && pPlayer->parentCell->IsAttached() && !pPlayer->IsStillLoading() && pUI && !pUI->numPausesGame &&
                       !pUI->GetMenuOpen(BSFixedString("Loading Menu")) && !pUI->GetMenuOpen(BSFixedString("Main Menu"));
    return ready ? pPlayer->parentCell : nullptr;
}

const Gardner::ShelfHome* FindHome(const uint32_t aCell) noexcept
{
    const auto it = std::ranges::find(Gardner::kShelfHomes, aCell, &Gardner::ShelfHome::Cell);
    return it == std::end(Gardner::kShelfHomes) ? nullptr : it;
}
}

ShelfService::ShelfService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&ShelfService::OnUpdate>(this);
    m_shelvesConnection = aDispatcher.sink<NotifyShelves>().connect<&ShelfService::OnShelves>(this);
}

void ShelfService::Ask(const uint32_t aPlayer) noexcept
{
    ForgetOtherSaves();
    if (!m_transport.IsOnline() || !m_world.GetPartyService().IsMember(aPlayer))
        return;
    m_question = aPlayer;
    SendQuestion();
}

void ShelfService::OnUpdate(const UpdateEvent&) noexcept
{
    ForgetOtherSaves();
    if (!m_transport.IsOnline())
    {
        // Another server can have an earlier clock.
        m_nextLook = m_nextQuestion = 0;
        m_question = 0;
        return;
    }
    SendQuestion();
    const auto now = m_world.GetTick();
    if (now < m_nextLook)
        return;
    m_nextLook = now + kLookEvery;
    Look();
}

void ShelfService::OnShelves(const NotifyShelves& acMessage) noexcept
{
    ForgetOtherSaves();
    const auto& news = acMessage.News;
    if (!news.Valid() || !m_world.GetPartyService().IsMember(news.Player))
        return;
    if (!news.Asks)
    {
        Show(acMessage);
        return;
    }
    Look();
    Answer(news.Player);
}

// Another character has other homes.
void ShelfService::ForgetOtherSaves() noexcept
{
    const auto load = Gardner::g_boundary.Load();
    if (std::exchange(m_load, load) == load)
        return;
    m_rooms.clear();
    m_question = 0;
}

void ShelfService::SendQuestion() noexcept
{
    const auto now = m_world.GetTick();
    if (!m_question || now < m_nextQuestion)
        return;
    m_nextQuestion = now + kAskEvery;
    RequestShelves request;
    request.News.Player = std::exchange(m_question, 0);
    request.News.Asks = true;
    m_transport.Send(request);
}

void ShelfService::Answer(const uint32_t aPlayer) const noexcept
{
    const auto& mods = m_world.GetModSystem();
    RequestShelves request;
    request.News.Player = aPlayer;
    for (const auto& [cell, room] : m_rooms)
    {
        Gardner::ShelfNews::Home home;
        if (!mods.GetServerModId(cell, home.Cell))
            continue;
        for (const auto& [form, books] : room)
        {
            auto& shelf = home.Shelves.emplace_back();
            for (const auto& [book, count] : books)
                if (GameId id; mods.GetServerModId(book, id))
                    shelf.push_back({id, count});
        }
        request.News.Homes.push_back(std::move(home));
    }
    if (request.News.Valid())
        m_transport.Send(request);
}

void ShelfService::Show(const NotifyShelves& acMessage) const noexcept
{
    const auto& mods = m_world.GetModSystem();
    auto pHomes = CefListValue::Create();
    uint32_t unknown = 0;
    for (const auto& home : acMessage.News.Homes)
    {
        const auto* pKnown = FindHome(mods.GetGameId(home.Cell));
        if (!pKnown)
            continue;
        auto pShelves = CefListValue::Create();
        for (const auto& shelf : home.Shelves)
        {
            auto pBooks = CefListValue::Create();
            for (const auto& books : shelf)
            {
                const auto* pForm = TESForm::GetById(mods.GetGameId(books.Id));
                const char* pTitle = pForm && pForm->formType == FormType::Book ? pForm->GetName() : nullptr;
                if (!pTitle || !*pTitle)
                {
                    unknown += books.Count;
                    continue;
                }
                auto pEntry = CefListValue::Create();
                pEntry->SetString(0, pTitle);
                pEntry->SetInt(1, static_cast<int>(books.Count));
                pBooks->SetList(pBooks->GetSize(), pEntry);
            }
            if (pBooks->GetSize())
                pShelves->SetList(pShelves->GetSize(), pBooks);
        }
        auto pHome = CefListValue::Create();
        pHome->SetString(0, pKnown->Name);
        pHome->SetList(1, pShelves);
        pHomes->SetList(pHomes->GetSize(), pHome);
    }

    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, static_cast<int>(acMessage.News.Player));
    pArguments->SetList(1, pHomes);
    pArguments->SetInt(2, static_cast<int>(unknown));
    m_world.GetOverlayService().GetOverlayApp()->ExecuteAsync("showShelves", pArguments);
}

void ShelfService::Look() noexcept
{
    const auto* pCell = m_transport.IsOnline() ? ReadableRoom() : nullptr;
    if (pCell && FindHome(pCell->formID))
        m_rooms[pCell->formID] = Read(pCell, m_rooms[pCell->formID]);
}

ShelfService::Room ShelfService::Read(const TESObjectCELL* apCell, const Room& acBefore) const noexcept
{
    const auto shelves = std::ranges::equal_range(Gardner::kShelves, apCell->formID, {}, &Gardner::Shelf::Home);

    // Shelf and book, and the first place where one of them stands
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> places;
    for (const auto* pBook : apCell->GetRefsByFormTypes({FormType::Book}))
    {
        if (pBook->IsDisabled() || pBook->IsDeleted())
            continue;
        const auto& at = pBook->position;
        float nearest = kReach * kReach;
        std::pair<uint32_t, uint32_t> key{};
        uint32_t place{};
        for (const auto& shelf : shelves)
        {
            for (uint32_t i = 0; i < shelf.Slots; ++i)
            {
                const auto& slot = Gardner::kShelfSlots[shelf.First + i];
                const float x = at.x - slot.X, y = at.y - slot.Y, z = at.z - slot.Z;
                const float distance = x * x + y * y + z * z;
                if (distance >= nearest)
                    continue;
                nearest = distance;
                key = {shelf.Form, pBook->baseForm->formID};
                place = i;
            }
        }
        if (!key.first)
            continue;
        const auto [it, fresh] = places.try_emplace(key, place);
        if (!fresh)
            it->second = std::min(it->second, place);
    }

    const auto& mods = m_world.GetModSystem();
    Room room;
    for (const auto& shelf : shelves)
    {
        // Shelves that nobody has bought or built yet are switched off.
        const auto* pShelf = Cast<TESObjectREFR>(TESForm::GetById(shelf.Form));
        if (!pShelf || pShelf->IsDisabled() || pShelf->IsDeleted() || pShelf->GetParentCellEx() != apCell)
            continue;
        auto& books = room[shelf.Form];
        if (const auto before = acBefore.find(shelf.Form); before != acBefore.end())
            books = before->second;
        // Whoever asks the game for the list of a container that has none gets a new one. Nobody has used this shelf yet.
        if (pShelf->IsStillLoading() || !pShelf->extraData.Contains(ExtraDataType::ContainerChanges))
            continue;
        const auto inventory = pShelf->GetInventory([](TESForm& aForm) { return aForm.formType == FormType::Book; });
        // An empty list that can't be shared is one that couldn't be read just now.
        if (inventory.LocalOnly && inventory.Entries.empty())
            continue;

        std::map<uint32_t, uint32_t> counts;
        for (const auto& entry : inventory.Entries)
        {
            const auto form = mods.GetGameId(entry.BaseId);
            if (form && entry.Count > 0)
                counts[form] = std::min(counts[form] + std::min<uint32_t>(entry.Count, Gardner::ShelfNews::kMostCopies), Gardner::ShelfNews::kMostCopies);
        }
        books.clear();
        for (const auto& [form, count] : counts)
            books.push_back({form, count});
        std::ranges::stable_sort(books, {}, [&](const Books& acBooks)
        {
            const auto place = places.find({shelf.Form, acBooks.Form});
            return place == places.end() ? UINT32_MAX : place->second;
        });
        if (books.size() > Gardner::ShelfNews::kMostBooks)
            books.resize(Gardner::ShelfNews::kMostBooks);
    }
    return room;
}
