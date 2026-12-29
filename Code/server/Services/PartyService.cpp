#include <Services/PartyService.h>
#include <Components.h>
#include <GameServer.h>
#include <Setting.h>

#include <Events/PlayerJoinEvent.h>
#include <Events/PlayerLeaveEvent.h>
#include <Events/UpdateEvent.h>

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
#include <Messages/NotifyPlayerJoined.h>
#include <Messages/NotifyPartyReturn.h>
#include <Messages/NotifyChatMessageBroadcast.h>

namespace
{
Console::Setting uPartyReturnSeconds{"Gardner:uPartyReturnSeconds", "How many seconds a party keeps the place of a member who lost the connection", 600u, Console::SettingsFlags::kLocked};

bool Fits(const Gardner::PartyPlace& acPlace, const Player* apPlayer) noexcept
{
    return acPlace.Fits(apPlayer->GetUsername(), apPlayer->GetEndPoint(), apPlayer->GetConnectedAt());
}

void Tell(Player* apPlayer, const char* apText) noexcept
{
    NotifyChatMessageBroadcast line{};
    line.MessageType = kLocalChat;
    line.PlayerName = "Gardner (private)";
    line.ChatMessage = apText;
    apPlayer->Send(line);
}
}

PartyService::PartyService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
    , m_updateEvent(aDispatcher.sink<UpdateEvent>().connect<&PartyService::OnUpdate>(this))
    , m_playerJoinConnection(aDispatcher.sink<PlayerJoinEvent>().connect<&PartyService::OnPlayerJoin>(this))
    , m_playerLeaveConnection(aDispatcher.sink<PlayerLeaveEvent>().connect<&PartyService::OnPlayerLeave>(this))
    , m_partyInviteConnection(aDispatcher.sink<PacketEvent<PartyInviteRequest>>().connect<&PartyService::OnPartyInvite>(this))
    , m_partyAcceptInviteConnection(aDispatcher.sink<PacketEvent<PartyAcceptInviteRequest>>().connect<&PartyService::OnPartyAcceptInvite>(this))
    , m_partyLeaveConnection(aDispatcher.sink<PacketEvent<PartyLeaveRequest>>().connect<&PartyService::OnPartyLeave>(this))
    , m_partyCreateConnection(aDispatcher.sink<PacketEvent<PartyCreateRequest>>().connect<&PartyService::OnPartyCreate>(this))
    , m_partyChangeLeaderConnection(aDispatcher.sink<PacketEvent<PartyChangeLeaderRequest>>().connect<&PartyService::OnPartyChangeLeader>(this))
    , m_partyKickConnection(aDispatcher.sink<PacketEvent<PartyKickRequest>>().connect<&PartyService::OnPartyKick>(this))
{
}

const PartyService::Party* PartyService::GetById(uint32_t aId) const noexcept
{
    auto itor = m_parties.find(aId);
    if (itor != std::end(m_parties))
        return &itor->second;

    return nullptr;
}

bool PartyService::IsPlayerInParty(Player* const apPlayer) const noexcept
{
    return apPlayer->GetParty().JoinedPartyId.has_value();
}

bool PartyService::IsPlayerLeader(const Player* const apPlayer) const noexcept
{
    const auto& inviterPartyComponent = apPlayer->GetParty();
    if (inviterPartyComponent.JoinedPartyId)
    {
        if (const auto* const pParty = GetById(*inviterPartyComponent.JoinedPartyId))
            return pParty->LeaderPlayerId == apPlayer->GetId();
    }

    return false;
}

PartyService::Party* PartyService::GetPlayerParty(Player* const apPlayer) noexcept
{
    if (!apPlayer || !apPlayer->GetParty().JoinedPartyId || !apPlayer->GetParty().MembershipId)
        return nullptr;

    auto it = m_parties.find(*apPlayer->GetParty().JoinedPartyId);
    if (it == m_parties.end())
        return nullptr;

    auto& members = it.value().Members;
    return std::find(members.begin(), members.end(), apPlayer) == members.end() ? nullptr : &it.value();
}

void PartyService::RevokeInvitations(uint32_t aInviterId) noexcept
{
    for (Player* pPlayer : m_world.GetPlayerManager())
        pPlayer->GetParty().Invitations.erase(aInviterId);
}

void PartyService::OnUpdate(const UpdateEvent& acEvent) noexcept
{
    const auto cCurrentTick = GameServer::Get()->GetTick();
    for (auto it = m_parties.begin(); it != m_parties.end(); ++it)
        InviteBack(it.value(), cCurrentTick);

    if (m_nextInvitationExpire > cCurrentTick)
        return;

    // Only expire once every 10 seconds
    m_nextInvitationExpire = cCurrentTick + 10000;

    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        auto& partyComponent = pPlayer->GetParty();
        auto itor = std::begin(partyComponent.Invitations);
        while (itor != std::end(partyComponent.Invitations))
        {
            if (itor->second.ExpiryTick <= cCurrentTick)
            {
                itor = partyComponent.Invitations.erase(itor);
            }
            else
            {
                ++itor;
            }
        }
    }
}

void PartyService::OnPartyCreate(const PacketEvent<PartyCreateRequest>& acPacket) noexcept
{
    Player* const player = acPacket.pPlayer;
    auto& inviterPartyComponent = player->GetParty();

    spdlog::debug("[PartyService]: Received request to create party");

    if (!inviterPartyComponent.JoinedPartyId) // Ensure not in party
    {
        uint32_t partyId = m_nextId++;
        Party& party = m_parties[partyId];
        party.Members.push_back(player);
        party.LeaderPlayerId = player->GetId();
        inviterPartyComponent.JoinedPartyId = partyId;

        spdlog::debug("[PartyService]: Created party for {}", player->GetId());
        SendPartyJoinedEvent(party, player);

        if (m_parties.size() == 1 && GameServer::Get()->AllowsAutoPartyJoin())
        {
            for (Player* otherPlayer : m_world.GetPlayerManager())
            {
                if (otherPlayer != player && !IsPlayerInParty(otherPlayer))
                {
                    party.Members.push_back(otherPlayer);
                    otherPlayer->GetParty().JoinedPartyId = partyId;

                    SendPartyJoinedEvent(party, otherPlayer);
                }
            }

            BroadcastPartyInfo(partyId);
        }
    }
}

void PartyService::OnPartyChangeLeader(const PacketEvent<PartyChangeLeaderRequest>& acPacket) noexcept
{
    auto& message = acPacket.Packet;
    Player* const player = acPacket.pPlayer;
    Player* const pNewLeader = m_world.GetPlayerManager().GetById(message.PartyMemberPlayerId);

    Party* pParty = GetPlayerParty(player);
    if (!pParty || player == pNewLeader || !IsPlayerLeader(player) || GetPlayerParty(pNewLeader) != pParty)
        return;

    RevokeInvitations(player->GetId());
    pParty->LeaderPlayerId = pNewLeader->GetId();
    BroadcastPartyInfo(*player->GetParty().JoinedPartyId);
}

void PartyService::OnPartyKick(const PacketEvent<PartyKickRequest>& acPacket) noexcept
{
    auto& message = acPacket.Packet;
    Player* const player = acPacket.pPlayer;
    Player* const pKick = m_world.GetPlayerManager().GetById(message.PartyMemberPlayerId);

    Party* pParty = GetPlayerParty(player);
    if (!pParty || player == pKick || !IsPlayerLeader(player) || GetPlayerParty(pKick) != pParty)
        return;

    RemovePlayerFromParty(pKick);
    BroadcastPlayerList();
}

void PartyService::OnPlayerJoin(const PlayerJoinEvent& acEvent) noexcept
{
    BroadcastPlayerList();

    NotifyPlayerJoined notify{};
    notify.PlayerId = acEvent.pPlayer->GetId();
    notify.Username = acEvent.pPlayer->GetUsername();

    notify.WorldSpaceId = acEvent.WorldSpaceId;
    notify.CellId = acEvent.CellId;

    notify.Level = acEvent.pPlayer->GetLevel();

    spdlog::debug("[Party] New notify player {:x} {}", notify.PlayerId, notify.Username.c_str());

    GameServer::Get()->SendToPlayers(notify, acEvent.pPlayer);

    if (m_parties.size() == 1 && GameServer::Get()->AllowsAutoPartyJoin())
    {
        for (Player* player : m_world.GetPlayerManager())
        {
            if (Party* pParty = GetPlayerParty(player); pParty && !IsPlayerInParty(acEvent.pPlayer))
            {
                auto& playerPartyComponent = player->GetParty();
                Party& party = *pParty;

                party.Members.push_back(acEvent.pPlayer);
                acEvent.pPlayer->GetParty().JoinedPartyId = *playerPartyComponent.JoinedPartyId;

                SendPartyJoinedEvent(party, acEvent.pPlayer);

                BroadcastPartyInfo(*playerPartyComponent.JoinedPartyId);

                break;
            }
        }
        
    }
}

bool PartyService::CanReceiveInvite(Player* apPlayer) noexcept
{
    if (!apPlayer)
        return false;
    if (!IsPlayerInParty(apPlayer))
        return !apPlayer->GetParty().MembershipId;
    // A reconnect can leave both players leading a party of one. Only
    // the recipient may decide to replace their own single-person party.
    const auto* party = GetPlayerParty(apPlayer);
    return party && party->Members.size() == 1 && IsPlayerLeader(apPlayer);
}

void PartyService::OnPartyInvite(const PacketEvent<PartyInviteRequest>& acPacket) noexcept
{
    Player* const pInviter = acPacket.pPlayer;
    Player* const pInvitee = m_world.GetPlayerManager().GetById(acPacket.Packet.PlayerId);
    if (Invite(pInviter, pInvitee))
        return;

    Party* pTheirs = GetPlayerParty(pInvitee);
    if (!pTheirs || pTheirs == GetPlayerParty(pInviter))
        return;
    // Whoever lost the connection may do what every evening begins with. The others can't join them, but the way back is open.
    if (!CanReceiveInvite(pInviter) || !Reopen(*pTheirs, pInviter))
        Tell(pInviter, "This player is in another party. Ask its leader to invite you, or invite them again when they have left it.");
}

bool PartyService::Invite(Player* apInviter, Player* apInvitee) noexcept
{
    if (apInviter == apInvitee || !CanReceiveInvite(apInvitee) || !GetPlayerParty(apInviter) || !IsPlayerLeader(apInviter))
    {
        spdlog::info("Party invite declined recipientAvailable {} leader {}", CanReceiveInvite(apInvitee), IsPlayerLeader(apInviter));
        return false;
    }

    auto& invite = apInvitee->GetParty().Invitations[apInviter->GetId()];
    invite.Token = m_nextInvite++;
    invite.ExpiryTick = GameServer::Get()->GetTick() + 60000;
    invite.LeaderMembership = apInviter->GetParty().MembershipId;
    invite.RecipientMembership = apInvitee->GetParty().MembershipId;
    // The recipient's party holds everything that the two have done. Whoever founds one alone after a crash has little to lose.
    const auto* pTheirs = GetPlayerParty(apInvitee);
    invite.Returns = pTheirs && GetPlayerParty(apInviter)->Members.size() == 1 &&
                     std::any_of(pTheirs->Places.begin(), pTheirs->Places.end(), [apInviter](const auto& acPlace) { return Fits(acPlace, apInviter); });
    spdlog::info("Party invite offered soloRecipient {} returns {}", !!invite.RecipientMembership, invite.Returns);

    NotifyPartyInvite notification;
    notification.InviterId = apInviter->GetId();
    notification.Token = invite.Token;
    notification.ExpiryTick = invite.ExpiryTick;
    notification.Returns = invite.Returns;
    apInvitee->Send(notification);
    return true;
}

// Somebody with a place in this party asks for the way back once more, so the next update invites them again.
bool PartyService::Reopen(Party& aParty, Player* apPlayer) noexcept
{
    bool found = false;
    for (auto& place : aParty.Places)
    {
        if (!Fits(place, apPlayer))
            continue;
        place.Invited = 0;
        found = true;
    }
    if (found)
        apPlayer->GetParty().Invitations.erase(aParty.LeaderPlayerId);
    return found;
}

void PartyService::InviteBack(Party& aParty, uint64_t aTick) noexcept
{
    for (auto it = aParty.Places.begin(); it != aParty.Places.end();)
    {
        // After a second crash an older connection of theirs can still be listed.
        Player* pBack = nullptr;
        for (Player* pPlayer : m_world.GetPlayerManager())
        {
            if (GetPlayerParty(pPlayer) != &aParty && Fits(*it, pPlayer) && (!pBack || pBack->GetId() < pPlayer->GetId()))
                pBack = pPlayer;
        }

        const bool loading = pBack && !pBack->GetCharacter();
        if (pBack && !loading && CanReceiveInvite(pBack) && it->Ask(pBack->GetId(), aParty.LeaderPlayerId))
        {
            // The leader may have been faster. That invitation is as good, and a game that has come back by itself takes it.
            const auto& invitations = pBack->GetParty().Invitations;
            const auto invite = invitations.find(aParty.LeaderPlayerId);
            if (invite != invitations.end() && invite->second.ExpiryTick > aTick && !invite->second.Returns)
            {
                NotifyPartyReturn notice;
                notice.PlayerId = aParty.LeaderPlayerId;
                pBack->Send(notice);
            }
            else if ((invite == invitations.end() || invite->second.ExpiryTick <= aTick) &&
                Invite(m_world.GetPlayerManager().GetById(aParty.LeaderPlayerId), pBack))
            {
                spdlog::info("Invited a member back who had lost the connection");
                NotifyPartyReturn notice;
                notice.PlayerId = aParty.LeaderPlayerId;
                pBack->Send(notice);
                notice.PlayerId = pBack->GetId();
                for (Player* pMember : aParty.Members)
                    pMember->Send(notice);
            }
        }

        if (it->ExpiryTick <= aTick && !loading)
            it = aParty.Places.erase(it);
        else
            ++it;
    }
}

void PartyService::OnPartyAcceptInvite(const PacketEvent<PartyAcceptInviteRequest>& acPacket) noexcept
{
    auto& message = acPacket.Packet;

    Player* const pInviter = m_world.GetPlayerManager().GetById(message.InviterId);
    Player* pSelf = acPacket.pPlayer;

    // They have no invitation any more. After a lost connection it was only good for a minute.
    if (!message.InviterId)
    {
        bool found = false;
        for (auto it = m_parties.begin(); CanReceiveInvite(pSelf) && it != m_parties.end(); ++it)
            found |= &it.value() != GetPlayerParty(pSelf) && Reopen(it.value(), pSelf);
        if (!found)
            Tell(pSelf, "No active party invite. Ask the leader to type /invite.");
        return;
    }

    auto& self = pSelf->GetParty();
    if (!pInviter || pInviter == pSelf || !CanReceiveInvite(pSelf))
        return;

    auto invitation = self.Invitations.find(message.InviterId);
    if (invitation == self.Invitations.end() || invitation->second.Token != message.Token)
        return;

    const auto invite = invitation->second;
    self.Invitations.erase(invitation);
    Party* pParty = GetPlayerParty(pInviter);
    if (!pParty || !IsPlayerLeader(pInviter) || invite.LeaderMembership != pInviter->GetParty().MembershipId ||
        invite.RecipientMembership != self.MembershipId || invite.ExpiryTick <= GameServer::Get()->GetTick())
        return;

    // The inviter has found other company since. Nobody agreed to give up their own party for that.
    if (invite.Returns && pParty->Members.size() != 1)
        return;

    Player* const pHost = invite.Returns ? pSelf : pInviter;
    Player* const pGuest = invite.Returns ? pInviter : pSelf;
    if (pGuest->GetParty().JoinedPartyId)
    {
        // Use the normal departure path to retire old offers and quest
        // participation. The party map can move entries when erased.
        RemovePlayerFromParty(pGuest);
        pParty = GetPlayerParty(pHost);
        if (!pParty)
            return;
    }
    if (invite.Returns)
    {
        // Whoever invites leads, as in every other party.
        RevokeInvitations(pHost->GetId());
        pParty->LeaderPlayerId = pGuest->GetId();
    }
    spdlog::info("Party invite accepted soloRecipient {} returns {}", !!invite.RecipientMembership, invite.Returns);
    pParty->Members.push_back(pGuest);
    pGuest->GetParty().JoinedPartyId = pHost->GetParty().JoinedPartyId;
    SendPartyJoinedEvent(*pParty, pGuest);
    BroadcastPartyInfo(*pHost->GetParty().JoinedPartyId);
}

void PartyService::OnPartyLeave(const PacketEvent<PartyLeaveRequest>& acPacket) noexcept
{
    RemovePlayerFromParty(acPacket.pPlayer);
}

void PartyService::OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    RemovePlayerFromParty(acEvent.pPlayer, true);
    BroadcastPlayerList(acEvent.pPlayer);
}

void PartyService::RemovePlayerFromParty(Player* apPlayer, bool aDisconnected) noexcept
{
    m_world.GetQuestService().Depart(apPlayer, aDisconnected);
    RevokeInvitations(apPlayer->GetId());
    auto& state = apPlayer->GetParty();
    Party* pParty = GetPlayerParty(apPlayer);
    if (!state.JoinedPartyId)
        return;

    const uint32_t id = *state.JoinedPartyId;
    state.Invitations.clear();
    state.JoinedPartyId.reset();
    state.MembershipId = 0;
    if (pParty)
    {
        auto& members = pParty->Members;
        members.erase(std::find(members.begin(), members.end(), apPlayer));
        if (members.empty())
            m_parties.erase(id);
        else
        {
            if (pParty->LeaderPlayerId == apPlayer->GetId())
                pParty->LeaderPlayerId = members.front()->GetId();
            if (aDisconnected)
            {
                auto& place = pParty->Places.emplace_back();
                place.Name = apPlayer->GetUsername().c_str();
                place.Address = apPlayer->GetEndPoint().c_str();
                place.SeenAt = std::max(apPlayer->GetConnectedAt(), apPlayer->GetMotion().LiveAt);
                place.ExpiryTick = GameServer::Get()->GetTick() + uPartyReturnSeconds.value_as<uint32_t>() * uint64_t{1000};
            }
            BroadcastPartyInfo(id);
        }
    }

    apPlayer->Send(NotifyPartyLeft{});
    // Whoever leaves the server leaves their NPCs to the party in GameServer::OnDisconnection.
    if (!aDisconnected)
        m_world.GetRealmService().Settle(apPlayer);
}

void PartyService::BroadcastPlayerList(Player* apPlayer) const noexcept
{
    auto pIgnoredPlayer = apPlayer;
    for (auto pSelf : m_world.GetPlayerManager())
    {
        if (pIgnoredPlayer == pSelf)
            continue;

        NotifyPlayerList playerList;
        for (auto pPlayer : m_world.GetPlayerManager())
        {
            if (pSelf == pPlayer)
                continue;

            if (pIgnoredPlayer == pPlayer)
                continue;

            playerList.Players[pPlayer->GetId()] = pPlayer->GetUsername();
        }

        pSelf->Send(playerList);
    }
}

void PartyService::BroadcastPartyInfo(uint32_t aPartyId) const noexcept
{
    auto itor = m_parties.find(aPartyId);
    if (itor == std::end(m_parties))
        return;

    auto& party = itor->second;
    auto& members = party.Members;

    NotifyPartyInfo message;
    message.LeaderPlayerId = party.LeaderPlayerId;

    for (auto pPlayer : members)
    {
        message.PlayerIds.push_back(pPlayer->GetId());
    }

    for (auto pPlayer : members)
    {
        // A solo invitation must not revive if the new member later leaves.
        if (members.size() > 1)
            pPlayer->GetParty().Invitations.clear();
        message.IsLeader = pPlayer->GetId() == party.LeaderPlayerId;
        pPlayer->Send(message);
    }
}

void PartyService::SendPartyJoinedEvent(Party& aParty, Player* aPlayer) noexcept
{
    auto& state = aPlayer->GetParty();
    state.MembershipId = m_nextMembership++;
    // Founding a party alone answers no invitation.
    if (aParty.Members.size() == 1)
    {
        for (auto it = state.Invitations.begin(); it != state.Invitations.end(); ++it)
            it.value().RecipientMembership = state.MembershipId;
    }
    // Somebody who plays in company again needs no way back.
    else
    {
        state.Invitations.clear();
        const auto isHere = [&aParty](const auto& acPlace)
        { return std::any_of(aParty.Members.begin(), aParty.Members.end(), [&acPlace](const Player* apMember) { return Fits(acPlace, apMember); }); };
        for (auto it = m_parties.begin(); it != m_parties.end(); ++it)
            std::erase_if(it.value().Places, isHere);
    }

    NotifyPartyJoined joinedMessage;
    joinedMessage.MembershipId = state.MembershipId;
    joinedMessage.LeaderPlayerId = aParty.LeaderPlayerId;
    joinedMessage.IsLeader = aParty.LeaderPlayerId == aPlayer->GetId();
    for (auto pPlayer : aParty.Members)
    {
        joinedMessage.PlayerIds.push_back(pPlayer->GetId());
    }
    spdlog::debug("[PartyService]: Sending party join event to player");
    aPlayer->Send(joinedMessage);
    m_world.GetRealmService().Settle(aPlayer);
}
