#pragma once

#include <Gardner/SessionBoundary.h>
#include <Gardner/Ways.h>
#include <map>
#include <optional>
#include <set>

struct World;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct ActivateEvent;
struct NotifyActivate;
struct TESObjectREFR;

/**
 * @brief Makes a dungeon one dungeon for the party. A way that is open for one of them opens for all who are there.
 *
 * It does not matter how it was opened, by a lever, a puzzle, a claw or before the others came. The turns of pillars and rings
 * are shared as well, so that friends can solve a puzzle together. Traps, quests and rewards stay with each player.
 */
struct PassageService
{
    PassageService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~PassageService() noexcept = default;

    TP_NOCOPYMOVE(PassageService);

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnActivate(const ActivateEvent& acEvent) noexcept;
    void OnActivateNotify(const NotifyActivate& acMessage) noexcept;

    // Two paths lead to the same gate, the pull of a partner and the news that it is open. These two keep them apart after a pause.
    void OnItsWay(uint32_t aThing) noexcept { m_ways.OnItsWay(aThing, m_now); }
    bool Moves(uint32_t aThing) const noexcept { return m_ways.Moves(aThing, m_now) || Opens(aThing); }
    bool Opens(uint32_t aThing) const noexcept { return m_ways.Opens(aThing, m_now); }

    // For private notes: the party has opened or turned it, and this game has not followed yet.
    bool Wants(uint32_t aThing) const noexcept { return m_ways.Wants(aThing); }

private:
    void Forget() noexcept;
    bool Ready() const noexcept;
    std::optional<uint32_t> OwnId() const noexcept;
    bool Tell(TESObjectREFR* apThing, uint8_t aSign) noexcept;
    bool Reaches(uint32_t aCell, uint64_t aNow) const noexcept;
    void Look(uint64_t aNow) noexcept;
    uint8_t Read(TESObjectREFR* apThing, uint8_t aScript, uint64_t aNow) noexcept;
    void LookAt(const Gardner::Passage& acPassage, uint64_t aNow, std::set<uint32_t>& aCells) noexcept;
    void LookAt(const Gardner::Picture& acPicture, uint64_t aNow) noexcept;
    TESObjectREFR* FindHere(uint32_t aId) const noexcept;
    bool RingsFit(uint32_t aKeyhole, uint64_t aNow) noexcept;
    void Unlock(const Gardner::Passage& acPassage, const Gardner::ClawDoor& acDoor, uint8_t aState, uint64_t aNow) noexcept;

    World& m_world;
    TransportService& m_transport;

    Gardner::WayKeeper m_ways;
    Gardner::WayQuestions m_questions; // about the loaded cells
    uint64_t m_tellAt{};               // not before that, as the line had no room
    // What this player or the log has heard about once: a door without its claw, a gate without its lever, a pillar whose gate
    // says nothing
    std::set<uint32_t> m_told;
    std::set<uint32_t> m_moved; // the parts of a claw door that are open while others still have to move
    std::map<uint32_t, uint64_t> m_silent; // whose script says nothing, and since when, or 0 once the log knows it
    Gardner::SessionBoundary::Stamp m_session{};
    uint64_t m_membership{};
    uint64_t m_tick{};
    uint64_t m_now{1}; // how long the game has run, in milliseconds, without its pauses
    uint64_t m_nextLook{};
    uint64_t m_cameAt{}; // into the cell where the player is
    uint32_t m_cell{}, m_land{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_activateConnection;
    entt::scoped_connection m_notifyConnection;
};
