#pragma once

struct World;
struct ImguiService;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyPlayerList;
struct NotifyPartyInfo;
struct NotifyPartyInvite;
struct NotifyPartyJoined;
struct NotifyPartyLeft;
struct NotifyPartyReturn;

/**
 * @brief Manages the party of the local player.
 */
struct PartyService
{
    PartyService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransportService) noexcept;
    ~PartyService() = default;

    TP_NOCOPYMOVE(PartyService);

    [[nodiscard]] bool IsInParty() const noexcept { return m_inParty; }
    [[nodiscard]] uint64_t GetMembershipId() const noexcept { return m_membershipId; }
    [[nodiscard]] bool IsLeader() const noexcept { return m_isLeader; }
    [[nodiscard]] uint32_t GetLeaderPlayerId() const noexcept { return m_leaderPlayerId; }

    const Vector<uint32_t>& GetPartyMembers() const noexcept { return m_partyMembers; }
    [[nodiscard]] bool IsMember(uint32_t aPlayerId) const noexcept
    {
        return m_inParty && std::find(m_partyMembers.begin(), m_partyMembers.end(), aPlayerId) != m_partyMembers.end();
    }
    const Map<uint32_t, String>& GetPlayers() const noexcept { return m_players; }
    const auto& GetInvitations() const noexcept { return m_invitations; }
    [[nodiscard]] bool HasPendingInvitations() const noexcept { return !m_invitations.empty(); }

    void CreateParty() const noexcept;
    void LeaveParty() const noexcept;
    void CreateInvite(const uint32_t aPlayerId) const noexcept;
    void AcceptInvite(const uint32_t aInviterId) const noexcept;
    bool AskForTheWayBack() const noexcept;
    void KickPartyMember(const uint32_t aPlayerId) const noexcept;
    void ChangePartyLeader(const uint32_t aPlayerId) const noexcept;
    // Somebody in sight is not in this party. The player reads once what that means.
    void Introduce(uint32_t aPlayerId) noexcept;

protected:
    void OnUpdate(const UpdateEvent& acEvent) noexcept;
    void OnDisconnected(const DisconnectedEvent& acEvent) noexcept;
    void OnPlayerList(const NotifyPlayerList& acPlayerList) noexcept;
    void OnPartyInfo(const NotifyPartyInfo& acPartyInfo) noexcept;
    void OnPartyInvite(const NotifyPartyInvite& acPartyInvite) noexcept;
    void OnPartyJoined(const NotifyPartyJoined& acPartyJoined) noexcept;
    void OnPartyLeft(const NotifyPartyLeft& acPartyLeft) noexcept;
    void OnPartyReturn(const NotifyPartyReturn& acPartyReturn) noexcept;

private:
    bool CanReceiveInvite() const noexcept
    {
        return !m_inParty || (m_isLeader && m_partyMembers.size() == 1 && m_partyMembers.front() == m_leaderPlayerId);
    }
    void DestroyParty() noexcept;
    void ExplainAlone() noexcept;
    void Tell(const std::string& acText) const noexcept;

    Map<uint32_t, String> m_players;
    struct Invite
    {
        uint64_t Token{};
        uint64_t ExpiryTick{};
    };
    Map<uint32_t, Invite> m_invitations;
    uint64_t m_membershipId{};
    uint64_t m_nextUpdate{0};
    uint64_t m_aloneSince{};
    // Playing alone takes one explanation per connection. In company there is one for every outsider.
    bool m_explained{};
    bool m_cutOff{}; // the connection broke off while others were in the party, and the game is on its way back
    Set<uint32_t> m_introduced;

    bool m_inParty = false;
    bool m_isLeader = false;
    uint32_t m_leaderPlayerId{};
    Vector<uint32_t> m_partyMembers;

    World& m_world;
    TransportService& m_transport;

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectConnection;
    entt::scoped_connection m_playerListConnection;
    entt::scoped_connection m_partyInfoConnection;
    entt::scoped_connection m_partyInviteConnection;
    entt::scoped_connection m_partyJoinedConnection;
    entt::scoped_connection m_partyLeftConnection;
    entt::scoped_connection m_partyReturnConnection;
};
