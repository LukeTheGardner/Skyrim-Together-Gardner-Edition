#include "Player.h"
#include <GameServer.h>

static uint32_t GenerateId()
{
    // NOTE(Vince): Start counting like a MAD man at 1, so we can pass this value to lua without
    // having to add 1 to it
    static constinit std::atomic<uint32_t> s_counter{1};
    return s_counter.fetch_add(1);
}

Player::Player(ConnectionId_t aConnectionId)
    : m_id(GenerateId())
    , m_connectionId(aConnectionId)
    , m_connectedAt(GameServer::Get()->GetTick())
{
}

Player::Player(Player&& aRhs) noexcept
    : m_id{std::exchange(aRhs.m_id, 0)}
    , m_lastHealthSequence{aRhs.m_lastHealthSequence}
    , m_lastBountySequence{aRhs.m_lastBountySequence}
    , m_connectionId{std::exchange(aRhs.m_connectionId, 0)}
    , m_character{std::exchange(aRhs.m_character, std::nullopt)}
    , m_mods{std::exchange(aRhs.m_mods, {})}
    , m_modIds{std::exchange(aRhs.m_modIds, {})}
    , m_discordId{std::exchange(aRhs.m_discordId, 0)}
    , m_endpoint{std::exchange(aRhs.m_endpoint, {})}
    , m_username{std::exchange(aRhs.m_username, {})}
    , m_characterName{std::exchange(aRhs.m_characterName, {})}
    , m_party{std::exchange(aRhs.m_party, {})}
    , m_questLog{std::exchange(aRhs.m_questLog, {})}
    , m_cell{std::exchange(aRhs.m_cell, {})}
    , m_leftCell{std::exchange(aRhs.m_leftCell, {})}
    , m_cellChangedAt{aRhs.m_cellChangedAt}
    , m_motion{aRhs.m_motion}
    , m_connectedAt{aRhs.m_connectedAt}
    , m_realm{aRhs.m_realm}
    , m_heardAt{aRhs.m_heardAt}
    , m_waitHours{aRhs.m_waitHours}
    , m_skippedAt{aRhs.m_skippedAt}
{
}

CellIdComponent& Player::GetCellComponent() noexcept
{
    return m_cell;
}

const CellIdComponent& Player::GetCellComponent() const noexcept
{
    return m_cell;
}

QuestLogComponent& Player::GetQuestLogComponent() noexcept
{
    return m_questLog;
}

const QuestLogComponent& Player::GetQuestLogComponent() const noexcept
{
    return m_questLog;
}

void Player::SetDiscordId(uint64_t aDiscordId) noexcept
{
    m_discordId = aDiscordId;
}

void Player::SetEndpoint(String aEndpoint) noexcept
{
    m_endpoint = std::move(aEndpoint);
}

void Player::SetUsername(String aUsername) noexcept
{
    m_username = std::move(aUsername);
}

void Player::SetMods(Vector<String> aMods) noexcept
{
    m_mods = std::move(aMods);
}

void Player::SetModIds(Vector<uint16_t> aModIds) noexcept
{
    m_modIds = std::move(aModIds);
}

void Player::SetCharacter(entt::entity aCharacter) noexcept
{
    m_character = aCharacter;
}

void Player::SetStringCacheId(uint32_t aStringCacheId) noexcept
{
    m_stringCacheId = aStringCacheId;
}

void Player::SetLevel(uint16_t aLevel) noexcept
{
    m_level = aLevel;
}

void Player::SetCellComponent(const CellIdComponent& aCellComponent) noexcept
{
    // Reliable cell changes and unreliable movement can cross. Returning to
    // the same room must not make the previous visit's position usable again.
    if (m_cell.Cell != aCellComponent.Cell || m_cell.WorldSpaceId != aCellComponent.WorldSpaceId)
        m_cellChangedAt = GameServer::Get()->GetTick();
    // A walk outdoors only shifts the land around the player.
    if (m_cell && !m_cell.IsInRange(aCellComponent, false))
        m_leftCell = m_cell;
    m_cell = aCellComponent;
}

void Player::Send(const ServerMessage& acServerMessage, const TiltedPhoques::EPacketFlags aPacketFlags) const
{
    GameServer::Get()->Send(GetConnectionId(), acServerMessage, aPacketFlags);
}
