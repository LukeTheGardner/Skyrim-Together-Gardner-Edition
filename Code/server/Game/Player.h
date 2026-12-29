#pragma once

#include <Gardner/Authority.h>
#include <Gardner/Realm.h>

struct ServerMessage;
struct Player
{
    Player(ConnectionId_t aConnectionId);
    ~Player() noexcept = default;

    Player(Player&&) noexcept;
    Player& operator=(Player&&) noexcept = default;

    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    [[nodiscard]] uint32_t GetId() const noexcept { return m_id; }
    [[nodiscard]] ConnectionId_t GetConnectionId() const noexcept { return m_connectionId; }
    [[nodiscard]] std::optional<entt::entity> GetCharacter() const noexcept { return m_character; }
    [[nodiscard]] PartyComponent& GetParty() noexcept { return m_party; }
    [[nodiscard]] const PartyComponent& GetParty() const noexcept { return m_party; }
    // What the others see. That is the name of the character, unless the host gives them another one.
    [[nodiscard]] const String& GetUsername() const noexcept { return m_username; }
    [[nodiscard]] const String& GetCharacterName() const noexcept { return m_characterName; }
    [[nodiscard]] const String& GetEndPoint() const noexcept { return m_endpoint; }
    [[nodiscard]] const uint64_t GetDiscordId() const noexcept { return m_discordId; }
    [[nodiscard]] const uint32_t GetStringCacheId() const noexcept { return m_stringCacheId; }
    [[nodiscard]] const uint16_t GetLevel() const noexcept { return m_level; }

    [[nodiscard]] CellIdComponent& GetCellComponent() noexcept;
    [[nodiscard]] const CellIdComponent& GetCellComponent() const noexcept;
    [[nodiscard]] uint64_t GetCellChangedAt() const noexcept { return m_cellChangedAt; }
    // Where this player was before the last door or journey
    [[nodiscard]] const CellIdComponent& GetLeftCell() const noexcept { return m_leftCell; }
    [[nodiscard]] Gardner::Motion& GetMotion() noexcept { return m_motion; }
    [[nodiscard]] const Gardner::Motion& GetMotion() const noexcept { return m_motion; }
    // Server tick of the login.
    [[nodiscard]] uint64_t GetConnectedAt() const noexcept { return m_connectedAt; }
    // The world this player's game shows. RealmService changes it together with everything in that world.
    [[nodiscard]] Gardner::Realm GetRealm() const noexcept { return m_realm; }
    void SetRealm(Gardner::Realm aRealm) noexcept { m_realm = aRealm; }
    // Server tick of the last movement at all. It keeps coming while a menu pauses the game, but not while it loads.
    [[nodiscard]] uint64_t GetHeardAt() const noexcept { return m_heardAt; }
    void SetHeardAt(uint64_t aTick) noexcept { m_heardAt = aTick; }
    // Hours this player asked for in the open sleep and wait menu, otherwise zero.
    [[nodiscard]] float GetWaitHours() const noexcept { return m_waitHours; }
    void SetWaitHours(float aHours) noexcept { m_waitHours = aHours; }
    // Server tick of the last wait or sleep that moved this player's clock.
    [[nodiscard]] uint64_t GetSkippedAt() const noexcept { return m_skippedAt; }
    void SetSkippedAt(uint64_t aTick) noexcept { m_skippedAt = aTick; }
    [[nodiscard]] QuestLogComponent& GetQuestLogComponent() noexcept;
    [[nodiscard]] const QuestLogComponent& GetQuestLogComponent() const noexcept;

    // Reliable inventory and health messages have independent per-connection sequences.
    bool AcceptInventorySequence(uint64_t aSequence) noexcept
    {
        if (aSequence <= m_lastInventorySequence)
            return false;
        m_lastInventorySequence = aSequence;
        return true;
    }

    bool AcceptHealthSequence(uint64_t aSequence) noexcept
    {
        if (aSequence <= m_lastHealthSequence)
            return false;
        m_lastHealthSequence = aSequence;
        return true;
    }

    bool AcceptBountySequence(uint64_t aSequence) noexcept
    {
        if (aSequence <= m_lastBountySequence)
            return false;
        m_lastBountySequence = aSequence;
        return true;
    }

    void SetDiscordId(uint64_t aDiscordId) noexcept;
    void SetEndpoint(String aEndpoint) noexcept;
    void SetUsername(String aUsername) noexcept;
    void SetCharacterName(String aName) noexcept { m_characterName = std::move(aName); }
    void SetMods(Vector<String> aMods) noexcept;
    void SetModIds(Vector<uint16_t> aModIds) noexcept;
    bool HasMapMod(uint32_t aId) const noexcept { return std::find(m_modIds.begin(), m_modIds.end(), aId) != m_modIds.end(); }
    void SetCharacter(entt::entity aCharacter) noexcept;
    void SetStringCacheId(uint32_t aStringCacheId) noexcept;
    // TODO(cosideci): update on level up
    void SetLevel(uint16_t aLevel) noexcept;

    void SetCellComponent(const CellIdComponent& aCellComponent) noexcept;

    void Send(const ServerMessage& acServerMessage, TiltedPhoques::EPacketFlags aPacketFlags = TiltedPhoques::kReliable) const;

private:
    uint32_t m_id{0};
    uint64_t m_lastHealthSequence{};
    uint64_t m_lastInventorySequence{};
    uint64_t m_lastBountySequence{};
    ConnectionId_t m_connectionId;
    std::optional<entt::entity> m_character;
    Vector<String> m_mods;
    Vector<uint16_t> m_modIds;
    uint64_t m_discordId{0};
    String m_endpoint;
    String m_username;
    String m_characterName;
    PartyComponent m_party;
    QuestLogComponent m_questLog;
    CellIdComponent m_cell;
    CellIdComponent m_leftCell;
    uint64_t m_cellChangedAt{};
    Gardner::Motion m_motion{};
    uint64_t m_connectedAt{};
    Gardner::Realm m_realm{};
    uint64_t m_heardAt{};
    float m_waitHours{};
    uint64_t m_skippedAt{};
    uint32_t m_stringCacheId{0};
    uint16_t m_level{0};
};
