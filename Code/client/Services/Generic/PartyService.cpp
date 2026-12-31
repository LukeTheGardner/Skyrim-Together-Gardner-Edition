#include <Services/PartyService.h>
#include <Services/MissionService.h>
#include <Services/StepService.h>
#include <World.h>

#include <Services/TransportService.h>

#include <Events/UpdateEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/PartyJoinedEvent.h>
#include <Events/PartyLeftEvent.h>
#include <Events/PartyRoleEvent.h>
#include <Events/WorldChangedEvent.h>

#include <Messages/NotifyPlayerList.h>
#include <Messages/NotifyPartyInfo.h>
#include <Messages/NotifyPartyInvite.h>
#include <Messages/PartyInviteRequest.h>
#include <Messages/PartyAcceptInviteRequest.h>
#include <Messages/PartyLeaveRequest.h>
#include <Messages/NotifyPartyJoined.h>
#include <Messages/NotifyPartyLeft.h>
#include <Messages/PartyCreateRequest.h>
#include <Messages/PartyChangeLeaderRequest.h>
#include <Messages/PartyKickRequest.h>
#include <Messages/NotifyPartyReturn.h>
#include <Messages/NotifyChatMessageBroadcast.h>

#include <OverlayApp.hpp>

PartyService::PartyService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransportService) noexcept
    : m_world(aWorld)
    , m_transport(aTransportService)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&PartyService::OnUpdate>(this);
    m_disconnectConnection = aDispatcher.sink<DisconnectedEvent>().connect<&PartyService::OnDisconnected>(this);

    m_playerListConnection = aDispatcher.sink<NotifyPlayerList>().connect<&PartyService::OnPlayerList>(this);
    m_partyInfoConnection = aDispatcher.sink<NotifyPartyInfo>().connect<&PartyService::OnPartyInfo>(this);
    m_partyInviteConnection = aDispatcher.sink<NotifyPartyInvite>().connect<&PartyService::OnPartyInvite>(this);
    m_partyJoinedConnection = aDispatcher.sink<NotifyPartyJoined>().connect<&PartyService::OnPartyJoined>(this);
    m_partyLeftConnection = aDispatcher.sink<NotifyPartyLeft>().connect<&PartyService::OnPartyLeft>(this);
    m_partyReturnConnection = aDispatcher.sink<NotifyPartyReturn>().connect<&PartyService::OnPartyReturn>(this);
}

void PartyService::CreateParty() const noexcept
{
    PartyCreateRequest request;
    m_transport.Send(request);
}

void PartyService::LeaveParty() const noexcept
{
    PartyLeaveRequest request;
    m_transport.Send(request);
}

void PartyService::CreateInvite(const uint32_t aPlayerId) const noexcept
{
    if (!m_transport.IsOnline() || !m_players.contains(aPlayerId))
        return;
    spdlog::info("Party invite requested inParty {} leader {}", m_inParty, m_isLeader);
    PartyInviteRequest request;
    request.PlayerId = aPlayerId;
    m_transport.Send(request);
}

void PartyService::AcceptInvite(const uint32_t aInviterId) const noexcept
{
    auto invite = m_invitations.find(aInviterId);
    if (!CanReceiveInvite() || invite == m_invitations.end() || !m_players.contains(aInviterId) ||
        invite->second.ExpiryTick <= m_transport.GetClock().GetCurrentTick())
    {
        m_world.GetOverlayService().SendSystemMessage("This party invite is no longer available. Ask the leader to invite you again.");
        return;
    }

    spdlog::info("Party acceptance requested soloRecipient {}", m_inParty);
    PartyAcceptInviteRequest request;
    request.InviterId = aInviterId;
    request.Token = invite->second.Token;
    m_transport.Send(request);
}

// The server knows whether a party still keeps a place for this player, and answers either way.
bool PartyService::AskForTheWayBack() const noexcept
{
    return CanReceiveInvite() && m_transport.Send(PartyAcceptInviteRequest{});
}

void PartyService::KickPartyMember(const uint32_t aPlayerId) const noexcept
{
    PartyKickRequest kickMessage;
    kickMessage.PartyMemberPlayerId = aPlayerId;
    m_transport.Send(kickMessage);
}

void PartyService::ChangePartyLeader(const uint32_t aPlayerId) const noexcept
{
    PartyChangeLeaderRequest changeMessage;
    changeMessage.PartyMemberPlayerId = aPlayerId;
    m_transport.Send(changeMessage);
}

void PartyService::OnUpdate(const UpdateEvent& acEvent) noexcept
{
    const auto cCurrentTick = m_transport.GetClock().GetCurrentTick();
    if (m_nextUpdate > cCurrentTick)
        return;

    // Update once every second
    m_nextUpdate = cCurrentTick + 1000;

    auto itor = std::begin(m_invitations);
    while (itor != std::end(m_invitations))
    {
        if (itor->second.ExpiryTick <= cCurrentTick)
            itor = m_invitations.erase(itor);
        else
            ++itor;
    }

    // Whoever is about to send or accept an invite needs no advice.
    if (m_inParty || m_players.empty() || !m_invitations.empty() || !m_world.GetServerSettings().SeparateWorlds)
        m_aloneSince = 0;
    else if (!m_aloneSince)
        m_aloneSince = cCurrentTick;
    else if (cCurrentTick - m_aloneSince >= 10000)
        ExplainAlone();
}

void PartyService::OnDisconnected(const DisconnectedEvent& acEvent) noexcept
{
    m_cutOff = acEvent.Returns && (m_cutOff || m_partyMembers.size() > 1);
    DestroyParty();
    m_players.clear();
    m_nextUpdate = 0;
    m_aloneSince = 0;
    m_explained = false;
    m_introduced.clear();
}

void PartyService::OnPlayerList(const NotifyPlayerList& acPlayerList) noexcept
{
    m_players = acPlayerList.Players;
    for (auto it = m_invitations.begin(); it != m_invitations.end();)
    {
        if (!m_players.contains(it->first))
            it = m_invitations.erase(it);
        else
            ++it;
    }
}

void PartyService::OnPartyInfo(const NotifyPartyInfo& acPartyInfo) noexcept
{
    if (m_inParty)
    {
        spdlog::debug("[PartyService]: Got party info update");
        const bool changed = std::exchange(m_isLeader, acPartyInfo.IsLeader) != acPartyInfo.IsLeader;
        m_leaderPlayerId = acPartyInfo.LeaderPlayerId;
        m_partyMembers = acPartyInfo.PlayerIds;
        const std::span<const uint32_t> members{m_partyMembers.data(), m_partyMembers.size()};
        m_world.ctx().at<MissionService>().Roster(members);
        m_world.ctx().at<StepService>().Roster(members);
        if (!CanReceiveInvite())
            m_invitations.clear();
        spdlog::info("Party roster members {} leader {}", m_partyMembers.size(), m_isLeader);

        auto pArguments = CefListValue::Create();

        auto pPlayerIds = CefListValue::Create();
        for (int i = 0; i < m_partyMembers.size(); i++)
            pPlayerIds->SetInt(i, m_partyMembers[i]);

        pArguments->SetList(0, pPlayerIds);
        pArguments->SetInt(1, acPartyInfo.LeaderPlayerId);

        m_world.GetOverlayService().GetOverlayApp()->ExecuteAsync("partyInfo", pArguments);

        if (changed)
            m_world.GetDispatcher().trigger(PartyRoleEvent{m_isLeader});
    }
}

void PartyService::OnPartyInvite(const NotifyPartyInvite& acPartyInvite) noexcept
{
    spdlog::debug("[PartyService]: Got party invite from {}", acPartyInvite.InviterId);

    if (!CanReceiveInvite() || !acPartyInvite.Token || acPartyInvite.ExpiryTick <= m_transport.GetClock().GetCurrentTick())
        return;
    spdlog::info("Party invite received soloRecipient {}", m_inParty);
    if (const auto player = m_players.find(acPartyInvite.InviterId); acPartyInvite.Returns && player != m_players.end())
        m_world.GetOverlayService().SendSystemMessage(fmt::format("{} is back and wants to lead your party. Type /accept to go on together.", player->second.c_str()));
    else if (m_inParty && !acPartyInvite.Returns)
        m_world.GetOverlayService().SendSystemMessage("You are alone in a party. Accepting this invite replaces it. Type /accept to join.");
    m_invitations[acPartyInvite.InviterId] = Invite{acPartyInvite.Token, acPartyInvite.ExpiryTick};

    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, acPartyInvite.InviterId);
    m_world.GetOverlayService().GetOverlayApp()->ExecuteAsync("partyInviteReceived", pArguments);
}

void PartyService::OnPartyJoined(const NotifyPartyJoined& acPartyJoined) noexcept
{
    spdlog::debug("[PartyService]: Joined party. LeaderId: {}, IsLeader: {}", acPartyJoined.LeaderPlayerId, acPartyJoined.IsLeader);

    // Founding a party alone answers no invitation.
    if (acPartyJoined.PlayerIds.size() > 1)
        m_invitations.clear();
    spdlog::info("Party joined members {} leader {}", acPartyJoined.PlayerIds.size(), acPartyJoined.IsLeader);
    m_membershipId = acPartyJoined.MembershipId;
    m_inParty = true;
    m_isLeader = acPartyJoined.IsLeader;
    m_leaderPlayerId = acPartyJoined.LeaderPlayerId;
    m_partyMembers = acPartyJoined.PlayerIds;

    // A new party of one goes on in the world its founder was in.
    if (m_world.GetServerSettings().SeparateWorlds && m_partyMembers.size() > 1)
        m_world.GetDispatcher().trigger(WorldChangedEvent{});
    m_world.GetDispatcher().trigger(PartyJoinedEvent(m_isLeader));
}

void PartyService::OnPartyLeft(const NotifyPartyLeft& acPartyLeft) noexcept
{
    spdlog::info("Party left members {}", m_partyMembers.size());

    const bool company = m_partyMembers.size() > 1;
    DestroyParty();

    if (m_world.GetServerSettings().SeparateWorlds && company)
        m_world.GetDispatcher().trigger(WorldChangedEvent{});
    m_world.GetDispatcher().trigger(PartyLeftEvent());
}

void PartyService::DestroyParty() noexcept
{
    m_invitations.clear();
    m_membershipId = 0;
    m_inParty = false;
    m_isLeader = false;
    m_leaderPlayerId = -1;
    m_partyMembers.clear();
}

void PartyService::OnPartyReturn(const NotifyPartyReturn& acPartyReturn) noexcept
{
    const auto player = m_players.find(acPartyReturn.PlayerId);
    const bool invited = m_invitations.contains(acPartyReturn.PlayerId);
    if (player == m_players.end() || (!invited && !m_inParty))
        return;

    m_introduced.insert(acPartyReturn.PlayerId);
    if (!invited)
        return Tell(fmt::format("{} is back and can type /accept within a minute to rejoin your party.", player->second.c_str()));
    m_explained = true;
    // Nobody left it, only the connection was gone. Whoever had stayed out of it before is asked like any other time.
    if (m_transport.HasReturned() && std::exchange(m_cutOff, false))
    {
        Tell(fmt::format("The connection is back. You go on in {}'s party.", player->second.c_str()));
        AcceptInvite(acPartyReturn.PlayerId);
        return;
    }
    Tell(fmt::format("{}'s party is still here{}. Type /accept within a minute to rejoin it.", player->second.c_str(),
                     m_world.GetServerSettings().SeparateWorlds ? ", but you are in a world of your own" : ""));
}

void PartyService::Introduce(uint32_t aPlayerId) noexcept
{
    if (!m_inParty)
        return ExplainAlone();
    if (m_introduced.contains(aPlayerId) || (m_partyMembers.size() == 1 && std::exchange(m_explained, true)))
        return;

    m_introduced.insert(aPlayerId);
    const auto player = m_players.find(aPlayerId);
    Tell(fmt::format("{} is not in your party. You each play in your own world, so quests, enemies and loot stay apart. "
                     "Invite them to share one.", player != m_players.end() ? player->second.c_str() : "This player"));
}

void PartyService::ExplainAlone() noexcept
{
    if (std::exchange(m_explained, true))
        return;
    const std::string how = m_players.size() == 1 ? fmt::format("Type /invite to share a world with {}.", m_players.begin()->second.c_str()) :
                                                    "To share a world, invite somebody in the party menu or ask for an invite.";
    Tell("You are not in a party, so NPCs, quests and loot are your own. " + how);
}

void PartyService::Tell(const std::string& acText) const noexcept
{
    NotifyChatMessageBroadcast local;
    local.MessageType = kLocalChat;
    local.PlayerName = "Gardner (private)";
    local.ChatMessage = acText;
    m_world.GetDispatcher().trigger(local);
}
