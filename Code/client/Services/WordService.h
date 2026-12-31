#pragma once

#include <Gardner/SessionBoundary.h>
#include <Gardner/Words.h>

struct World;
struct TransportService;
struct UpdateEvent;
struct PlayerDialogueEvent;
struct NotifyOwnWords;

/**
 * @brief Tells friends who go through a quest together when one of them has moved it on in a talk that everybody has to have themselves.
 *
 * It only speaks to the players. Nobody's quest changes, and each talk is told once.
 */
struct WordService
{
    WordService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~WordService() noexcept = default;

    TP_NOCOPYMOVE(WordService);

private:
    // What a friend has said and this player may still have to say
    struct Heard
    {
        uint32_t Quest{};
        uint16_t Stage{};
        uint16_t Before{};
        uint32_t Speaker{};
        String Player{};
        String Said{};
        uint32_t Looks{};
        uint32_t Sender{};
        uint64_t Membership{};
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnPlayerDialogue(const PlayerDialogueEvent& acEvent) noexcept;
    void OnOwnWords(const NotifyOwnWords& acMessage) noexcept;
    void Forget() noexcept;
    void Tell(uint64_t aNow) noexcept;
    void Listen() noexcept;

    World& m_world;
    TransportService& m_transport;

    Gardner::SessionBoundary::Stamp m_session{};
    uint64_t m_wordMembership{};
    bool m_known{};               // The steps below are from this save.
    Set<uint32_t> m_done{};       // which of the steps in the list this save has
    Map<uint32_t, uint16_t> m_stages{}; // how far each of the quests was at the last look
    // The last words that this player has chosen, and whom they were for
    String m_said{};
    uint32_t m_saidTo{};
    uint64_t m_saidAt{};
    uint64_t m_nextLook{};
    Vector<Heard> m_heard{};
    Set<uint64_t> m_told{}; // each talk that this player was told of since they joined the party

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_dialogueConnection;
    entt::scoped_connection m_wordsConnection;
};
