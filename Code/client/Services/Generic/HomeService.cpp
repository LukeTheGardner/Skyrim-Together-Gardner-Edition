#include <Services/HomeService.h>
#include <Services/CharacterService.h>
#include <Services/OverlayService.h>
#include <Services/PartyService.h>
#include <Services/StoryService.h>
#include <Services/TransportService.h>

#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/EnterInteriorCellRequest.h>
#include <Messages/NotifyPlayerCellChanged.h>
#include <Messages/NotifyPlayerJoined.h>
#include <Messages/NotifyPlayerLeft.h>

#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Games/Skyrim/Interface/UI.h>
#include <PlayerCharacter.h>
#include <Structs/GridCellCoords.h>
#include <World.h>

namespace
{
constexpr float kReach = 220.f; // from the middle of a door

bool IsBeside(const NiPoint3& acFrom, const Gardner::HomeDoor::Point& acDoor) noexcept
{
    const float x = acFrom.x - acDoor.X, y = acFrom.y - acDoor.Y, z = acFrom.z - acDoor.Z;
    return x * x + y * y + z * z < kReach * kReach;
}

bool IsThere(const uint32_t aDoor) noexcept
{
    const auto* pDoor = Cast<TESObjectREFR>(TESForm::GetById(aDoor));
    return pDoor && !pDoor->IsDisabled() && !pDoor->IsDeleted();
}

// Whether the door of a home stays shut for whoever stands inside. It asks for the owner's key on both sides.
bool IsLockedIn(PlayerCharacter* apPlayer, const Gardner::HomeDoor& acDoor) noexcept
{
    auto* pKey = TESForm::GetById(Gardner::HomeKey(acDoor.Room));
    return pKey && !apPlayer->GetItemCountInInventory(pKey);
}

void StepOutside(const Gardner::HomeDoor& acDoor) noexcept
{
    World::Get().GetRunner().Queue([&acDoor, session = Gardner::g_boundary.Capture()]
    {
        auto* pPlayer = PlayerCharacter::Get();
        auto* pLand = Cast<TESWorldSpace>(TESForm::GetById(acDoor.Land));
        // The land around some homes is the whole of Skyrim, and the way out may have been taken twice.
        if (!pPlayer || !pPlayer->parentCell || pPlayer->parentCell->formID != acDoor.Room || !pLand || !Gardner::g_boundary.Current(session))
            return;
        const auto grid = GridCellCoords::CalculateGridCellCoords(acDoor.Arrival.X, acDoor.Arrival.Y);
        NiPoint3 place{};
        place.x = acDoor.Arrival.X;
        place.y = acDoor.Arrival.Y;
        place.z = acDoor.Arrival.Z + 4.f;
        auto* pCell = pLand->LoadCell(grid.X, grid.Y);
        if (!pCell)
        {
            spdlog::warn("The way out of home {:X} leads nowhere", acDoor.Room);
            return;
        }
        spdlog::info("This player has no key to home {:X} and is let out", acDoor.Room);
        pPlayer->MoveTo(pCell, place);
    });
}
}

HomeService::HomeService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_cellConnection = aDispatcher.sink<NotifyPlayerCellChanged>().connect<&HomeService::OnPlayerCellChanged>(this);
    m_joinedConnection = aDispatcher.sink<NotifyPlayerJoined>().connect<&HomeService::OnPlayerJoined>(this);
    m_leftConnection = aDispatcher.sink<NotifyPlayerLeft>().connect<&HomeService::OnPlayerLeft>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&HomeService::OnDisconnected>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&HomeService::OnUpdate>(this);
}

void HomeService::OnPlayerCellChanged(const NotifyPlayerCellChanged& acMessage) noexcept
{
    m_rooms[acMessage.PlayerId] = acMessage.WorldSpaceId ? 0 : m_world.GetModSystem().GetGameId(acMessage.CellId);
}

void HomeService::OnPlayerJoined(const NotifyPlayerJoined& acMessage) noexcept
{
    m_rooms[acMessage.PlayerId] = acMessage.WorldSpaceId || !acMessage.CellId ? 0 : m_world.GetModSystem().GetGameId(acMessage.CellId);
}

void HomeService::OnPlayerLeft(const NotifyPlayerLeft& acMessage) noexcept
{
    m_rooms.erase(acMessage.PlayerId);
}

void HomeService::OnDisconnected(const DisconnectedEvent& acEvent) noexcept
{
    m_rooms.clear();
    m_offered = 0;
    m_told = {};
    // A line that breaks for a moment does not end a visit.
    if (acEvent.ChangedSave)
        End();
}

// Whether this room is part of a home that this player has earned. Before that some of them are places where a quest leads the whole
// party, and everybody there is in the same one.
bool HomeService::Owns(const uint32_t aRoom) const noexcept
{
    using namespace Gardner::Story;
    const auto& stories = m_world.GetStoryService();
    if (Gardner::HomesteadRoom(aRoom))
        return true;
    if (aRoom == Gardner::kSeverinManor && !stories.Answer({Gardner::kSeverinQuest, Gardner::kSeverinGiven, 0, Fact::Done, Relation::Equal, false}))
        return false;
    if (aRoom == Gardner::kHjerim)
        for (const uint32_t quest : Gardner::kHjerimQuests)
            if (stories.Answer({quest, 0, 0, Fact::Running, Relation::Equal, false}))
                return false;
    auto* pPlayer = PlayerCharacter::Get();
    auto* pKey = TESForm::GetById(Gardner::HomeKey(aRoom));
    return pPlayer && pKey && pPlayer->GetItemCountInInventory(pKey) > 0;
}

void HomeService::Describe(const uint32_t aRoom, EnterInteriorCellRequest& arRequest) noexcept
{
    if (m_room && !Gardner::SameHome(m_room, aRoom))
        End();
    if (!Gardner::PersonalHome(aRoom) || m_world.GetServerSettings().SyncPlayerHomes)
        return;
    arRequest.Own = Owns(aRoom);
    arRequest.Host = FindHost();
    arRequest.Stays = m_inside;
    m_inside = m_host != 0;
    const auto& party = m_world.GetPartyService();
    const auto& members = party.GetPartyMembers();
    m_told = party.IsInParty() && std::find(members.begin(), members.end(), m_host) != members.end() ? std::pair(m_host, party.GetMembershipId()) : std::pair(0u, uint64_t{});
    spdlog::info("In home {:X}, own {}, visiting {:X}", aRoom, arRequest.Own, m_host);
}

// The friend's number of today, or the last one if they are not there
uint32_t HomeService::FindHost() noexcept
{
    if (m_host && !m_hostName.empty())
        for (const auto& [id, name] : m_world.GetPartyService().GetPlayers())
            if (name == m_hostName)
                m_host = id;
    return m_host;
}

// The server only lets members of the same party visit each other. After a broken line it hears of the room before the party is back, and
// the friend can have come back with a new number. So it is told again as soon as both are together.
void HomeService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto now = std::chrono::steady_clock::now();
    if (!m_inside || now < m_nextLook)
        return;
    m_nextLook = now + std::chrono::milliseconds(500);
    const auto& party = m_world.GetPartyService();
    const auto* pPlayer = PlayerCharacter::Get();
    if (!m_transport.IsOnline() || !party.IsInParty() || !pPlayer || !pPlayer->parentCell || pPlayer->IsStillLoading())
        return;
    const uint32_t room = pPlayer->parentCell->formID, host = FindHost();
    const auto& members = party.GetPartyMembers();
    if (!Gardner::SameHome(m_room, room) || std::find(members.begin(), members.end(), host) == members.end() || m_told == std::pair(host, party.GetMembershipId()))
        return;
    EnterInteriorCellRequest request;
    if (!m_world.GetModSystem().GetServerModId(room, request.CellId))
        return;
    Describe(room, request);
    request.Stays = false;
    if (!m_transport.Send(request))
        m_told = {};
}

void HomeService::Leave() noexcept
{
    if (m_inside)
        End();
}

void HomeService::End() noexcept
{
    m_room = m_host = 0;
    m_hostName.clear();
    m_told = {};
    m_inside = false;
}

void HomeService::GiveUp() noexcept
{
    if (!m_inside)
        End();
}

bool HomeService::IsUnderThisRoof(const uint32_t aFriend) const noexcept
{
    const auto* pPlayer = PlayerCharacter::Get();
    const auto it = m_rooms.find(aFriend);
    return pPlayer && pPlayer->parentCell && it != m_rooms.end() && Gardner::SameHome(pPlayer->parentCell->formID, it->second);
}

bool HomeService::IsApart(const uint32_t aRoom, const uint32_t aFriend) const noexcept
{
    const auto* pPlayer = PlayerCharacter::Get();
    return Gardner::PersonalHome(aRoom) && !m_world.GetServerSettings().SyncPlayerHomes && pPlayer && pPlayer->parentCell &&
           pPlayer->parentCell->formID == aRoom && !m_world.GetCharacterService().ResolveRemotePlayer(aFriend);
}

void HomeService::Visit(const uint32_t aRoom, const uint32_t aFriend) noexcept
{
    const auto* pPlayer = PlayerCharacter::Get();
    const bool apart = IsApart(aRoom, aFriend);
    // From one end of the room to the other it is still the same visit, or none.
    if (!apart && pPlayer && pPlayer->parentCell && pPlayer->parentCell->formID == aRoom)
        return;
    End();
    if (!Gardner::PersonalHome(aRoom) || !aFriend || m_world.GetServerSettings().SyncPlayerHomes)
        return;
    m_room = aRoom;
    m_host = aFriend;
    const auto& names = m_world.GetPartyService().GetPlayers();
    if (const auto it = names.find(aFriend); it != names.end())
        m_hostName = it->second;
    // From the own home into the friend's no door is on the way, so nothing else tells the server.
    EnterInteriorCellRequest request;
    if (apart && m_world.GetModSystem().GetServerModId(aRoom, request.CellId))
    {
        Describe(aRoom, request);
        m_transport.Send(request);
    }
}

HomeService::Prompt HomeService::Offer() noexcept
{
    m_offered = 0;
    m_pWayOut = nullptr;
    auto* pPlayer = PlayerCharacter::Get();
    const auto* pUI = UI::Get();
    if (!pPlayer || !pPlayer->parentCell || !pUI || pUI->numPausesGame || pPlayer->IsDead() || pPlayer->IsStillLoading() ||
        m_world.GetOverlayService().IsTraveling() || pUI->GetMenuOpen(BSFixedString("Loading Menu")) || pUI->GetMenuOpen(BSFixedString("Dialogue Menu")))
        return {};
    const auto* pLand = pPlayer->GetWorldSpace();
    for (const auto& door : Gardner::HomeDoors)
    {
        // A homestead has no lock, and its front door is always there.
        if (!pLand && pPlayer->parentCell->formID == door.Room && IsBeside(pPlayer->position, door.In) && IsLockedIn(pPlayer, door))
        {
            m_pWayOut = &door;
            return {"[G] Step outside", true};
        }
        if (!pLand || pLand->formID != door.Land || !IsBeside(pPlayer->position, door.Out) || !IsThere(door.Outside) || !m_transport.IsOnline())
            continue;

        const auto& party = m_world.GetPartyService();
        Vector<uint32_t> home;
        if (party.IsInParty() && !m_world.GetServerSettings().SyncPlayerHomes)
            for (const uint32_t member : party.GetPartyMembers())
                if (const auto it = m_rooms.find(member); it != m_rooms.end() && Gardner::SameHome(it->second, door.Room))
                    home.push_back(member);
        if (home.empty())
            continue;
        // Two friends can both be at home, each in their own. They take turns on the screen.
        const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        m_offered = home[static_cast<size_t>(seconds / 3) % home.size()];
        const auto& names = party.GetPlayers();
        const auto name = names.find(m_offered);
        return {std::string("[G] Visit ") + (name != names.end() && !name->second.empty() ? name->second.c_str() : "your friend"), true};
    }
    return {};
}

void HomeService::Answer() noexcept
{
    if (const auto* pDoor = std::exchange(m_pWayOut, nullptr))
        StepOutside(*pDoor);
    else if (const uint32_t whom = std::exchange(m_offered, 0))
        m_world.GetOverlayService().RequestTeleport(whom, true);
}

bool HomeService::LetOut(const TESObjectREFR* apDoor) noexcept
{
    auto* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell)
        return false;
    for (const auto& door : Gardner::HomeDoors)
        if (door.Inside == apDoor->formID && pPlayer->parentCell->formID == door.Room && IsLockedIn(pPlayer, door))
        {
            StepOutside(door);
            return true;
        }
    return false;
}
