#include <Services/MapService.h>
#include <World.h>
#include <BSGraphics/BSGraphicsRenderer.h>
#include <Events/DisconnectedEvent.h>
#include <Events/SetWaypointEvent.h>
#include <Events/RemoveWaypointEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyPartyInfo.h>
#include <Messages/NotifySetWaypoint.h>
#include <Messages/RequestSetWaypoint.h>
#include <Messages/RequestRemoveWaypoint.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Games/Skyrim/Interface/UI.h>
#include <Games/Skyrim/Interface/Menus/HUDCompass.h>
#include <Games/Skyrim/Interface/Menus/MapMenu.h>
#include <Gardner/Compass.h>
#include <PlayerCharacter.h>
#include <Services/ImguiService.h>
#include <Services/PlaytestService.h>
#include <imgui.h>

namespace PM = Gardner::PartyMap;

MapService::MapService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld), m_transport(aTransport)
{
    m_set = aDispatcher.sink<SetWaypointEvent>().connect<&MapService::OnSetWaypoint>(this);
    m_remove = aDispatcher.sink<RemoveWaypointEvent>().connect<&MapService::OnRemoveWaypoint>(this);
    m_notify = aDispatcher.sink<NotifySetWaypoint>().connect<&MapService::OnNotifySetWaypoint>(this);
    m_roster = aDispatcher.sink<NotifyPartyInfo>().connect<&MapService::OnRoster>(this);
    m_disconnect = aDispatcher.sink<DisconnectedEvent>().connect<&MapService::OnDisconnected>(this);
    m_update = aDispatcher.sink<UpdateEvent>().connect<&MapService::OnUpdate>(this);
    m_draw = m_world.ctx().at<ImguiService>().OnDraw.connect<&MapService::OnDraw>(this);
}

bool MapService::Current() const noexcept
{
    const auto& party = m_world.GetPartyService();
    return m_mode && m_transport.IsOnline() && Gardner::g_boundary.Current(m_session) &&
           party.IsInParty() && party.GetMembershipId() == m_membership && party.GetPartyMembers().size() <= 3;
}

void MapService::ResetView() noexcept
{
    m_peers = {};
    m_received = {};
    std::scoped_lock lock(m_lock);
    m_panel = {};
}

bool MapService::SetSharing(bool pins, bool locations) noexcept
{
    const auto& party = m_world.GetPartyService();
    if (!m_transport.IsOnline() || !party.IsInParty() || !party.GetMembershipId() || party.GetPartyMembers().size() > 3)
        return false;
    RequestRemoveWaypoint control;
    control.Membership = party.GetMembershipId();
    control.Sequence = ++m_request;
    control.Mode = (pins ? PM::Pins : 0u) | (locations ? PM::Locations : 0u);
    if (!m_transport.Send(control))
        return false;
    ResetView();
    m_session = Gardner::g_boundary.Capture();
    m_membership = control.Membership;
    m_mode = control.Mode;
    m_consent = control.Sequence;
    m_lastFrame = 0;
    m_resync = false;
    return true;
}

bool MapService::Choose(bool pins, bool locations) noexcept
{
    if (!SetSharing(pins, locations))
        return false;
    m_wanted = m_mode;
    return true;
}

void MapService::OnSetWaypoint(const SetWaypointEvent& event) noexcept
{
    if (!Current() || !(m_mode & PM::Pins))
        return;

    auto* form = event.WorldSpaceFormID ? TESForm::GetById(event.WorldSpaceFormID) : nullptr;
    PM::Point point;
    point.Position = event.Position;
    // Validate before quantization. An unsupported replacement (e.g. an
    // interior map pin) withdraws our previous shared pin, never Skyrim's.
    if (!form || !Cast<TESWorldSpace>(form) || form->IsTemporary() ||
        !m_world.GetModSystem().GetServerModId(event.WorldSpaceFormID, point.Space) || !point.Valid())
    {
        OnRemoveWaypoint(RemoveWaypointEvent{});
        return;
    }
    RequestSetWaypoint msg;
    msg.Membership = m_membership;
    msg.Sequence = ++m_request;
    msg.WorldSpaceFormID = point.Space;
    msg.Position = point.Position;
    m_transport.Send(msg);
}

void MapService::OnRemoveWaypoint(const RemoveWaypointEvent&) noexcept
{
    if (!Current() || !(m_mode & PM::Pins))
        return;
    RequestRemoveWaypoint clear;
    clear.Membership = m_membership;
    clear.Sequence = ++m_request;
    m_transport.Send(clear);
}

void MapService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_mode = 0;
    m_outside = {};
    m_resync = false;
    ResetView();
}

void MapService::OnRoster(const NotifyPartyInfo&) noexcept
{
    if (m_mode)
    {
        // Wait until PartyService has consumed the same notification, then
        // require a frame acknowledging the new roster's refresh.
        m_resync = true;
        ResetView();
    }
}

// Whoever travels to a friend inside a house never came through its door. The friend did, or knows as little as they do.
void MapService::Follow(uint32_t aPlayer, const PM::Point& acLive) noexcept
{
    const auto is = [](uint32_t aId) { return [aId](const auto& acOne) { return acOne.Player == aId; }; };
    auto one = std::ranges::find_if(m_outside, is(aPlayer));
    if (one == m_outside.end())
    {
        one = std::ranges::find_if(m_outside, [&](const auto& acOne)
        { return !acOne.Player || (acOne.Player != m_transport.GetLocalPlayerId() && std::ranges::none_of(m_peers, is(acOne.Player))); });
        if (one == m_outside.end())
            return;
        *one = {aPlayer};
    }
    if (!acLive.Interior)
    {
        one->At = acLive;
        one->Room = {};
        return;
    }
    if (one->Room == acLive.Space)
        return;
    one->Room = acLive.Space;
    const auto friendly = std::ranges::find_if(m_outside, [&](const auto& acOne) { return acOne.Player && acOne.Player != aPlayer && acOne.Room == acLive.Space; });
    if (friendly != m_outside.end())
        one->At = friendly->At;
}

// Where this player is
std::optional<PM::Point> MapService::Here() const noexcept
{
    const auto* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || pPlayer->IsStillLoading())
        return std::nullopt;
    const auto* pWorld = pPlayer->GetWorldSpace();
    PM::Point own;
    own.Interior = !pWorld;
    own.Position = glm::vec3(pPlayer->position);
    if (!m_world.GetModSystem().GetServerModId(pWorld ? pWorld->formID : pPlayer->parentCell->formID, own.Space) || !own.Valid())
        return std::nullopt;
    return own;
}

// The first or the second friend. Everybody keeps their color for as long as they are in the party, also while nobody knows where
// one of them is.
size_t MapService::FriendOf(const uint32_t aPlayer) noexcept
{
    auto one = std::ranges::find(m_friends, aPlayer);
    if (one == m_friends.end())
    {
        const auto& members = m_world.GetPartyService().GetPartyMembers();
        one = std::ranges::find_if(m_friends, [&](uint32_t aId) { return !aId || std::ranges::find(members, aId) == members.end(); });
        if (one == m_friends.end())
            return 0;
        *one = aPlayer;
    }
    return static_cast<size_t>(one - m_friends.begin());
}

// The friends on Skyrim's own compass, as far as a straight line leads to them. Whoever is inside somewhere is at the door.
void MapService::ShowOnCompass() noexcept
{
    std::array<std::optional<HUDCompass::Dot>, 2> dots{};
    const auto stand = [&](const PM::Point& acPoint)
    { return PM::Stand{m_world.GetModSystem().GetGameId(acPoint.Space), acPoint.Interior, acPoint.Position.x, acPoint.Position.y, acPoint.Position.z}; };
    const auto own = Current() && Clock::now() - m_received < std::chrono::seconds(3) ? Here() : std::nullopt;
    const auto tick = m_world.GetTick();
    for (size_t i = 0; own && i < m_peers.size(); ++i)
    {
        const auto& peer = m_peers[i];
        if (!peer.Player || !peer.Live.Space || (tick > peer.Sample && tick - peer.Sample >= 3000))
            continue;
        const auto here = stand(*own);
        auto& dot = dots[FriendOf(peer.Player)];
        // The news come once a second. Whoever walks beside this player is seen here, and that is smooth.
        if (const auto* pBody = m_world.GetCharacterService().ResolveRemotePlayer(peer.Player))
        {
            auto there = here;
            there.X = pBody->position.x, there.Y = pBody->position.y, there.Z = pBody->position.z;
            if (const auto heading = PM::Heading(here, there))
                dot = HUDCompass::Dot{*heading, false};
            continue;
        }
        const auto* point = &peer.Live;
        const bool away = point->Interior && !(own->Interior && own->Space == point->Space);
        if (away)
        {
            const auto outside = std::ranges::find_if(m_outside, [&](const auto& acOne) { return acOne.Player == peer.Player; });
            if (outside == m_outside.end() || !outside->At.Space)
                continue;
            point = &outside->At;
        }
        const auto there = stand(*point);
        if (const auto heading = here.Place && there.Place ? PM::Heading(here, there) : std::nullopt)
            dot = HUDCompass::Dot{*heading, away};
    }
    // Once more after the last one, so that it does not stay there
    const bool any = std::ranges::any_of(dots, [](const auto& acDot) { return acDot.has_value(); });
    if (!any && !m_dotted)
        return;
    const bool shown = HUDCompass::Show(dots);
    m_dotted = any || !shown;
    if (any && std::exchange(m_compass, shown ? 1 : 0) != (shown ? 1 : 0))
        spdlog::info("Party on the compass: {}", shown ? "shown" : "this interface has another one");
}

void MapService::OnNotifySetWaypoint(const NotifySetWaypoint& frame) noexcept
{
    if (!Current() || m_resync || frame.Membership != m_membership || frame.Sequence <= m_lastFrame ||
        frame.Acknowledged < m_consent || frame.Acknowledged > m_request ||
        !PM::ValidFrame(frame.Peers, m_transport.GetLocalPlayerId(), m_membership, m_mode, frame.Tick))
        return;
    const auto& members = m_world.GetPartyService().GetPartyMembers();
    for (const auto& peer : frame.Peers)
        if (peer.Player && std::find(members.begin(), members.end(), peer.Player) == members.end())
            return;
    m_lastFrame = frame.Sequence;
    m_peers = frame.Peers;
    if (const auto own = Here())
        Follow(m_transport.GetLocalPlayerId(), *own);
    for (const auto& peer : m_peers)
        if (peer.Player && peer.Live.Space)
            Follow(peer.Player, peer.Live);
    m_received = Clock::now();
}

void MapService::OnUpdate(const UpdateEvent&) noexcept
{
    ShowOnCompass();
    if (!m_mode)
    {
        // In a new party, and after a save was loaded
        if (m_wanted)
            SetSharing((m_wanted & PM::Pins) != 0, (m_wanted & PM::Locations) != 0);
        return;
    }
    if (!Current())
    {
        m_mode = 0;
        m_resync = false;
        m_outside = {};
        ResetView();
        return;
    }
    if (m_resync)
    {
        SetSharing((m_mode & PM::Pins) != 0, (m_mode & PM::Locations) != 0);
        return;
    }

    static const BSFixedString mapMenu("MapMenu"), loadingMenu("Loading Menu");
    auto* ui = UI::Get();
    if (!ui || !ui->GetMenuOpen(mapMenu))
    {
        m_drawn = -1;
        std::scoped_lock lock(m_lock);
        m_panel = {};
        return;
    }

    Panel panel;
    const auto now = Clock::now();
    auto* player = PlayerCharacter::Get();
    auto* window = BSGraphics::GetMainWindow();
    if (now - m_received < std::chrono::seconds(3) && window && window->IsForeground() && !PlaytestService::Writing() &&
        !m_world.GetOverlayService().GetActive() && player && player->parentCell && !player->IsStillLoading() &&
        !ui->GetMenuOpen(loadingMenu) &&
        Gardner::ValidPose(player->position.x, player->position.y, player->position.z, 0.f, player->rotation.z, 0.f))
    {
        panel.Time = now;
        panel.Session = m_session;
        const auto* world = player->GetWorldSpace();
        const auto view = MapMenu::GetView(world ? world->formID : 0);
        if (std::exchange(m_drawn, view ? 1 : 0) != (view ? 1 : 0))
            spdlog::info("Party on the map: {}", view ? fmt::format("shown on land {:X}", view->World) : "only named beside it");
        const auto here = world ? PM::OnMap(world->formID, player->position.x, player->position.y, player->position.z) : std::nullopt;
        const auto& names = m_world.GetPartyService().GetPlayers();
        const auto tick = m_world.GetTick();
        for (size_t i = 0; i < m_peers.size(); ++i)
        {
            const auto& peer = m_peers[i];
            if (!peer.Player)
                continue;
            std::string name;
            const auto it = names.find(peer.Player);
            if (it != names.end())
                for (const unsigned char ch : it->second)
                {
                    if (name.size() >= 16)
                        break;
                    if (ch >= 32 && ch < 127)
                        name += static_cast<char>(ch);
                }
            if (name.empty())
                name = "Player " + std::to_string(peer.Player);
            const auto outside = std::find_if(m_outside.begin(), m_outside.end(), [&](const auto& acLast) { return acLast.Player == peer.Player; });
            for (const auto* source : {&peer.Live, &peer.Pin})
            {
                const bool pin = source == &peer.Pin;
                if (!source->Space || (!pin && tick > peer.Sample && tick - peer.Sample >= 3000))
                    continue;
                auto& mark = panel.Marks[panel.Count++];
                mark.Pin = pin;
                mark.Friend = FriendOf(peer.Player);
                mark.Faded = !pin && source->Interior;
                mark.Label = name + (pin ? "'s marker" : mark.Faded ? "  (inside)" : "");
                const auto* point = mark.Faded && outside != m_outside.end() && outside->At.Space ? &outside->At : source;
                const auto local = point->Interior ? 0 : m_world.GetModSystem().GetGameId(point->Space);
                const auto spot = local ? PM::OnMap(local, point->Position.x, point->Position.y, point->Position.z) : std::nullopt;
                if (!spot)
                {
                    if (!mark.Faded)
                        mark.Label += "  in another world";
                    continue;
                }
                const auto sight = view && spot->Land == view->World ?
                    MapMenu::ToScreen(*view, glm::vec3{spot->X, spot->Y, spot->Z}, mark.X, mark.Y) : MapMenu::Sight::Unknown;
                mark.Placed = sight == MapMenu::Sight::Shown;
                // Whoever is off the screen comes back as soon as the map is moved.
                if (sight == MapMenu::Sight::Outside)
                    --panel.Count;
                if (sight != MapMenu::Sight::Unknown)
                    continue;
                if (!here || here->Land != spot->Land)
                    mark.Label += spot->Land == PM::Solstheim ? "  on Solstheim" : spot->Land == PM::Tamriel ? "  in Skyrim" : "  in another world";
                else if (const float x = spot->X - here->X, y = spot->Y - here->Y; std::hypot(x, y) > 700.f)
                    mark.Label += fmt::format("  {} m {}", static_cast<int>(std::hypot(x, y) / 70.f), PM::Toward(x, y));
                else
                    mark.Label += "  right here";
            }
        }
    }
    std::scoped_lock lock(m_lock);
    m_panel = std::move(panel);
}

void MapService::OnDraw() noexcept
{
    Panel panel;
    {
        std::scoped_lock lock(m_lock);
        if (!m_panel.Count || !Gardner::g_boundary.Current(m_panel.Session) ||
            Clock::now() - m_panel.Time > std::chrono::milliseconds(250))
            return;
        panel = m_panel;
    }

    // Skyrim's own map with the friends on it. The one personal marker of this player stays theirs.
    auto* draw = ImGui::GetForegroundDrawList();
    const auto size = ImGui::GetIO().DisplaySize;
    if (size.x < 650.f || size.y < 450.f)
        return;
    const float scale = std::max(1.f, size.y / 1080.f), font = ImGui::GetFontSize() * scale * 1.25f, line = font + 6.f;
    const auto color = [](const Mark& mark, int alpha)
    {
        const uint32_t rgb = PM::FriendColors[mark.Friend];
        return IM_COL32(rgb >> 16, rgb >> 8 & 0xFF, rgb & 0xFF, mark.Faded ? alpha * 6 / 10 : alpha);
    };
    const auto text = [&](float x, float y, const Mark& mark)
    {
        const auto shade = IM_COL32(8, 12, 17, mark.Faded ? 150 : 235);
        for (const auto& [dx, dy] : {std::pair{-1.f, 0.f}, {1.f, 0.f}, {0.f, -1.f}, {0.f, 1.f}, {1.f, 2.f}})
            draw->AddText(nullptr, font, {x + dx * scale, y + dy * scale}, shade, mark.Label.c_str());
        draw->AddText(nullptr, font, {x, y}, color(mark, 255), mark.Label.c_str());
    };
    const auto width = [&](const Mark& mark) { return ImGui::CalcTextSize(mark.Label.c_str()).x * font / ImGui::GetFontSize(); };
    float beside = size.y * .16f;
    for (size_t i = 0; i < panel.Count; ++i)
    {
        const auto& mark = panel.Marks[i];
        if (!mark.Placed)
        {
            draw->AddRectFilled({18.f, beside - 4.f}, {30.f + width(mark), beside + font + 4.f}, IM_COL32(13, 21, 30, 200), 4.f);
            text(24.f, beside, mark);
            beside += line + 6.f;
            continue;
        }
        const float x = mark.X * size.x, y = mark.Y * size.y, r = 7.f * scale;
        const auto edge = IM_COL32(8, 12, 17, mark.Faded ? 150 : 255);
        if (mark.Pin)
        {
            draw->AddQuadFilled({x, y - r * 1.5f}, {x + r, y}, {x, y + r * 1.5f}, {x - r, y}, color(mark, 255));
            draw->AddQuad({x, y - r * 1.5f}, {x + r, y}, {x, y + r * 1.5f}, {x - r, y}, edge, 2.f * scale);
        }
        else
        {
            // A pin whose point is where they stand
            draw->AddTriangleFilled({x - r * .8f, y - r * 1.3f}, {x + r * .8f, y - r * 1.3f}, {x, y}, edge);
            draw->AddCircleFilled({x, y - r * 2.f}, r + 2.f * scale, edge, 24);
            draw->AddCircleFilled({x, y - r * 2.f}, r, color(mark, 255), 24);
        }
        text(x - width(mark) * .5f, y - r * 3.2f - font, mark);
    }
}
