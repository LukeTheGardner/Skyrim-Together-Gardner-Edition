#pragma once
#include "Structs/Inventory.h"
#include "Structs/ActorData.h"
#include <Gardner/Encounter.h>
#include <Gardner/Farewell.h>
#include <Gardner/LastRide.h>
#include <Gardner/Recovery.h>
#include <Gardner/PlayerArrival.h>
#include <Messages/NotifyDialogue.h>
#include <Messages/RequestOwnershipTransfer.h>
#include <Messages/SceneHandoff.h>

struct ActorAddedEvent;
struct ActorRemovedEvent;
struct UpdateEvent;
struct ConnectedEvent;
struct DisconnectedEvent;
struct EquipmentChangeEvent;
struct FormIdComponent;
struct ActionEvent;
struct AssignCharacterResponse;
struct CharacterSpawnRequest;
struct ServerReferencesMoveRequest;
struct NotifyActionEvents;
struct NotifyInventoryChanges;
struct NotifyFactionsChanges;
struct NotifyRemoveCharacter;
struct NotifyOwnershipTransfer;
struct SpellCastEvent;
struct NotifySpellCast;
struct InterruptCastEvent;
struct NotifyInterruptCast;
struct AddTargetEvent;
struct NotifyAddTarget;
struct ProjectileLaunchedEvent;
struct NotifyProjectileLaunch;
struct MountEvent;
struct NotifyMount;
struct NotifyRespawn;
struct NotifyDrawWeapon;
struct BeastFormChangeEvent;
struct AddExperienceEvent;
struct NotifySyncExperience;
struct DialogueEvent;
struct SubtitleEvent;
struct NotifySubtitle;
struct WorldChangedEvent;

struct Actor;
struct World;
struct TransportService;

/**
 * @brief Handles actors and players.
 */
struct CharacterService
{
    CharacterService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~CharacterService() noexcept = default;

    TP_NOCOPYMOVE(CharacterService);

    bool IsLocalOnly(uint32_t aFormId) const noexcept { return m_preserved.contains(aFormId); }
    // This player's own one lives although the shared one is dead
    bool Outlives(uint32_t aFormId) const noexcept
    {
        const auto it = m_preserved.find(aFormId);
        return it != m_preserved.end() && it->second == Gardner::Encounter::EarlierDeath;
    }
    // This player's own one has fallen now as well. A partner may have brought a living one since.
    void OutlivesNoMore(uint32_t aFormId) const noexcept { ShowBesideBody(0, aFormId, false); }
    // This player's own one, for whom a partner's one appears as a stand-in, or zero
    uint32_t StandsFor(entt::entity aEntity) const noexcept;
    const Gardner::LastRide& RecentRide() const noexcept { return m_ride; }
    void RecordMountImpact(uint32_t aVictim, uint32_t aHitter) noexcept;
    std::string EncounterStatus() const noexcept;
    size_t KeptLocal() const noexcept { return m_preserved.size(); }
    // Asks for somebody whom HideDoubles has taken away
    void ShowAgain(uint32_t aServerId) noexcept;
    // How many people of a partner's save HideDoubles has taken away, and how many bodies are off for a rebuild. Only for private notes.
    size_t Hidden() const noexcept { return std::count_if(m_doubles.begin(), m_doubles.end(), [](const auto& acDouble) { return acDouble.second != 0; }); }
    size_t SwitchedOffNow() const noexcept { return m_switchedOff.size(); }
    Actor* ResolveRemotePlayer(uint32_t aPlayerId) const noexcept;
    Vector<Actor*> LoadedPlayers() const noexcept;
    bool HasNpcReplica(uint32_t aRef, uint32_t aServer, uint32_t aEpoch) const noexcept;
    // An enemy who still gets the body that the owner's game has rolled. This one goes, with everything in it.
    bool ChangesBody(uint32_t aFormId) const noexcept { return m_pendingLeveledConforms.contains(aFormId); }
    void Wake(Actor* apSleeper, Actor* apStriker) const noexcept;
    void WakeStruck(Actor* apStriker) const noexcept;


    void OnActorAdded(const ActorAddedEvent& acEvent) noexcept;
    void OnActorRemoved(const ActorRemovedEvent& acEvent) noexcept;
    void OnUpdate(const UpdateEvent& acUpdateEvent) noexcept;
    void OnConnected(const ConnectedEvent& acConnectedEvent) const noexcept;
    void OnDisconnected(const DisconnectedEvent& acDisconnectedEvent) noexcept;
    void OnAssignCharacter(const AssignCharacterResponse& acMessage) noexcept;
    void OnCharacterSpawn(const CharacterSpawnRequest& acMessage) noexcept;
    void OnReferencesMoveRequest(const ServerReferencesMoveRequest& acMessage) const noexcept;
    void OnNotifyActionEvents(const NotifyActionEvents& acMessage) const noexcept;
    void OnActionEvent(const ActionEvent& acActionEvent) const noexcept;
    void OnFactionsChanges(const NotifyFactionsChanges& acEvent) const noexcept;
    void OnOwnershipTransfer(const NotifyOwnershipTransfer& acMessage) noexcept;
    void OnRemoveCharacter(const NotifyRemoveCharacter& acMessage) noexcept;
    void OnMountEvent(const MountEvent& acEvent) noexcept;
    void OnNotifyMount(const NotifyMount& acMessage) noexcept;
    void OnNotifyRespawn(const NotifyRespawn& acMessage) const noexcept;
    void DisengageAttackers(Actor* apRecovered) const noexcept;
    void EndGuardRecovery(uint32_t aPlayerId) noexcept { m_guardRecovery.erase(aPlayerId); }
    bool IsRecovering(uint32_t aPlayerId, uint64_t aNow) const noexcept
    {
        const auto it = m_guardRecovery.find(aPlayerId);
        return it != m_guardRecovery.end() && it->second.Active(aNow);
    }
    void OnNotifyDrawWeapon(const NotifyDrawWeapon& acMessage) noexcept;
    void OnBeastFormChange(const BeastFormChangeEvent& acEvent) const noexcept;
    void OnAddExperienceEvent(const AddExperienceEvent& acEvent) noexcept;
    void OnNotifySyncExperience(const NotifySyncExperience& acMessage) noexcept;
    void OnDialogueEvent(const DialogueEvent& acEvent) noexcept;
    void OnNotifyDialogue(const NotifyDialogue& acMessage) noexcept;
    void OnSubtitleEvent(const SubtitleEvent& acEvent) noexcept;
    void OnNotifySubtitle(const NotifySubtitle& acMessage) noexcept;
    void OnWorldChangedEvent(const WorldChangedEvent& acEvent) noexcept;

    bool LeaveBody(entt::entity aEntity, Actor* apActor, bool aDeadThere, bool aRaised, uint32_t aRaiser) noexcept;
    void ProcessNewEntity(entt::entity aEntity) const noexcept;
    void KeepOwn(entt::entity aEntity, Actor* apActor, Gardner::Encounter aReason) noexcept;
    [[nodiscard]] Gardner::SentAway WhereSent(entt::entity aEntity, Actor* apActor) const noexcept;
    void GoWhereSent(Actor* apActor, const Gardner::SentAway& acAway) const noexcept;
    // Takes away a copy that must not die here, because its own scripts would tell this save. True if this was one.
    bool SeeOff(entt::entity aEntity, Actor* apActor) noexcept;
    // Asks for the partner's one of somebody who isn't here in this save
    void AskForStandIn(uint32_t aServerId, uint32_t aFormId) const noexcept;
    void ShowBesideBody(uint32_t aServerId, uint32_t aFormId, bool aDeadThere) const noexcept;
    // Somebody whom this save alone kept is there for the whole party again.
    void ShareAgain(entt::entity aEntity) noexcept;
    bool HasRider(const Actor* apHorse) const noexcept;

private:
    // StandsFor is this player's own one, who is somewhere else in their save. One who fades must not die here, see SeeOff.
    // MadeFrom is the record from which a partner's quest has made them, see HideDoubles. Remains are left here only to be seen, see
    // KeepRemains. Beside means that this player's own one can be here at the same time, because both players have the same companion.
    struct NetworkReplica { uint32_t RefId; uint32_t StandsFor{}; bool Fades{}, Named{}; uint32_t MadeFrom{}; bool Returned{}; std::chrono::steady_clock::time_point QuietSince{}; bool Remains{}; bool Beside{}; };
    void RetryReadyActors() const noexcept;
    bool DeleteReplica(entt::entity aEntity, Actor* apActor) const noexcept;
    // Whoever is on the way out, by the engine's handle in one loaded save
    struct Leaving
    {
        uint32_t Handle{};
        uint64_t Load{};
        Gardner::Farewell Wait{};
        uint64_t AskAt{};
        uint32_t Fought{}; // how often somebody still went for them
    };
    mutable Vector<Leaving> m_leaving{};
    uint64_t m_foughtAt{}, m_nextFightLook{}; // when anybody around was last in a fight
    bool TakeAway(Actor* apActor) const noexcept;
    void SeeThemOff() noexcept;
    bool CanAssociate(FormIdComponent* apBinding, Actor* apActor, bool aServerDead, bool aDiedInSession, const ActorValues& acValues) const noexcept;
    void AskAgain(uint32_t aFormId) noexcept;
    void RemoveStandIn(entt::entity aEntity) noexcept;
    bool KeepRemains(entt::entity aEntity, Actor* apActor) const noexcept;
    [[nodiscard]] bool HasMade(uint32_t aRecord, bool aInScene) noexcept;
    void HideDoubles() noexcept;
    // Whom HideDoubles has taken away, by their number and with their record. Whoever has come back stays and has a zero here.
    Map<uint32_t, uint32_t> m_doubles;
    // When a soldier of this save made from a record of Gardner::Squads was last here
    Map<uint32_t, std::chrono::steady_clock::time_point> m_squads;
    std::chrono::steady_clock::time_point m_nextDoubleCheck{};
    void UpdateScenePause() noexcept;
    void OnSceneOffer(const NotifySceneOffer& acMessage) noexcept;
    void SpeakLine(const NotifyDialogue& acMessage, bool aAgain) noexcept;
    void UpdateLines() noexcept;
    void HideText(uint32_t aFormId) const noexcept;
    void EndLines(const DisconnectedEvent& acEvent) noexcept;
    struct UnspokenLine { NotifyDialogue Line; uint64_t At; };
    Vector<UnspokenLine> m_unspoken{};
    // Whose text from another game is on the screen, and until when
    Map<uint32_t, uint64_t> m_texts{};
    Vector<SceneKey> m_offers;
    bool m_menuPaused{}, m_worldPaused{};
    uint32_t m_offerSequence{};
    // Who sits on a horse of another game, the two bodies that have been put together, since when the rider is on foot in their own
    // game, and how often this one was told to let them get off
    struct Saddle { uint32_t Rider{}, RiderRef{}, HorseRef{}; uint64_t OffAt{}; uint32_t Told{}; bool Rode{}; };
    void LetDown(Saddle& aSaddle, Actor* apRider, const InterpolationComponent* apMotion, uint64_t aNow) const noexcept;
    void SetRider(uint32_t aHorseId, uint32_t aRiderId) noexcept;
    void SeatRiders() noexcept;
    Map<uint32_t, Saddle> m_saddles{}; // by the server's number of the horse
    uint64_t m_nextSaddleCheck{};
    // Bodies of this game whose raised one is shown beside them, by the server's number, if they have none that every save knows
    Map<uint32_t, uint32_t> m_besides{};
    // Copies that a partner has raised where they lay here, or whose spell is over, by the server's number
    Map<uint32_t, uint64_t> m_risen{}; // and when they fell again
    std::array<uint32_t, 4> m_mountAsked{};
    uint64_t m_mountAskedAt{};
    void TakeReins() noexcept;
    std::pair<uint32_t, uint32_t> m_reins{}; // the last copy of a horse, and its epoch, that this player asked for
    uint64_t m_reinsAt{}; // when it has asked
    uint64_t m_nextReinsCheck{};
    // The partner's horse that this player sat on when the session ended
    struct LentHorse
    {
        uint32_t Handle{};
        uint64_t Load{};
        bool Afoot{};
        std::chrono::steady_clock::time_point NextLook{};
    };
    LentHorse m_lentHorse{};
    bool KeepHorse(Actor* apHorse) noexcept;
    void ReturnHorse() noexcept;
    void UpdateLastRide() noexcept;
    uint32_t BeginGuardRecovery(Actor* apPlayer) const noexcept;
    void UpdateGuardRecovery() noexcept;
    void SettleObserverFights() noexcept;
    void WatchCopies() noexcept;
    void SettleOutsiders() noexcept;
    void SettleGuests() noexcept;
    void SettleGarrisons() noexcept;
    // Who was made by whom in a fight, see Gardner/Brood.h. The surplus ones go away with the next update after this time.
    Map<uint32_t, uint32_t> m_broods{};
    Map<uint32_t, uint64_t> m_surplus{};
    uint64_t m_broodsOf{}, m_nextBroodCheck{};
    void KeepBroodsOf(uint64_t aSave) noexcept;
    bool NoteBrood(Actor* apActor) noexcept;
    Vector<Actor*> ListBroods() noexcept;
    void TendBroods() noexcept;
    void RememberOwnFight(entt::entity aEntity, Actor* apActor) const noexcept;
    void TakeBack(entt::entity aEntity, Actor* apActor, uint64_t aSessionEnd = 0) const noexcept;
    bool KilledInLastTurn(entt::entity aEntity, Actor* apActor, bool aDeadOnServer) const noexcept;
    void UpdateSummoners() noexcept;
    uint64_t m_nextSummonCheck{};
    mutable Map<uint32_t, Gardner::PlayerRediscovery> m_lostPlayers;
    mutable Map<uint32_t, Gardner::GuardRecovery> m_guardRecovery;
    uint64_t m_nextGuardCheck{};
    uint64_t m_nextObserverCheck{};
    uint64_t m_nextCopyCheck{};
    uint64_t m_nextCopyReport{};
    uint64_t m_nextOutsiderCheck{};
    uint64_t m_nextGarrisonCheck{};
    Gardner::LastRide m_ride{};
    mutable Map<uint32_t, Gardner::Encounter> m_preserved{};
    void RememberBody(const ActorRemovedEvent& acEvent) noexcept;
    // Who lay dead here when this game put them away. That is only known until another save is loaded.
    Set<uint32_t> m_bodies{};
    uint64_t m_bodiesOf{};
    mutable bool m_conflictNotified{};

    // Whether the body of a copy sleeps on in its furniture like the owner's one. Nothing must move it then.
    bool SleepsOn(entt::entity aEntity, Actor* apActor) noexcept;
    void KeepLook(Actor* apActor) noexcept;
    void MoveActor(const Actor* apActor, const GameId& acWorldSpaceId, const GameId& acCellId, const Vector3_NetQuantize& acPosition) const noexcept;

    void RequestServerAssignment(entt::entity aEntity) const noexcept;
    void CancelServerAssignment(entt::entity aEntity, uint32_t aFormId) const noexcept;
    void DeleteRemoteEntityComponents(entt::entity aEntity) const noexcept;
    void ReportDepartingKill(uint32_t aServerId, uint32_t aEpoch) const noexcept;
    void DeclineOwnership(uint32_t aServerId, uint32_t aOwnershipEpoch, OwnershipReleaseReason aReason = OwnershipReleaseReason::DeclineGrant) const noexcept;
    void ReconcileActorData(entt::entity aEntity, Actor* apActor, uint32_t aOwnershipEpoch, const ActorData& acActorData, bool aApplyInventory, bool aIsLocalOwner) noexcept;

    Actor* CreateCharacterForEntity(entt::entity aEntity) const noexcept;
    ActorData BuildActorData(Actor* apActor) const noexcept;
    void ApplyLeveledNpcPick(Actor* apActor, const GameId& acPickId) const noexcept;
    void ProcessLeveledConforms() noexcept;
    void SwitchOnAgain(bool aPaused) noexcept;

    void RunLocalUpdates() const noexcept;
    void RunRemoteUpdates() noexcept;
    void RunFactionsUpdates() const noexcept;
    void RunSpawnUpdates() const noexcept;
    void RunExperienceUpdates() noexcept;
    void ApplyCachedWeaponDraws(const UpdateEvent& acUpdateEvent) noexcept;

    World& m_world;
    entt::dispatcher& m_dispatcher;
    TransportService& m_transport;

    float m_cachedExperience = 0.f;

    // TODO: revamp this, read the local anim var like vampire lord?
    struct WeaponDrawData
    {
        WeaponDrawData() = default;
        WeaponDrawData(bool aDrawWeapon)
            : m_drawWeapon(aDrawWeapon)
        {
        }

        double m_timer = 0.0;
        bool m_drawWeapon = false;
        bool m_isFirstPass = true;
    };

    Map<uint32_t, WeaponDrawData> m_weaponDrawUpdates{};

    // Actor form ID -> pick form ID. The active stage lives in ActorExtension.
    // Written from const message handlers, drained by ProcessLeveledConforms.
    mutable Map<uint32_t, uint32_t> m_pendingLeveledConforms{};

    // Whoever a rebuild has switched off and who has not been seen on again. The rebuild itself can be given up at any time.
    struct SwitchedOff
    {
        bool Off{};         // the game has carried it out
        uint32_t Updates{}; // since the last request, without pauses
        uint32_t Calls{};   // to switch them on
    };
    Map<uint32_t, SwitchedOff> m_switchedOff{};
    uint64_t m_switchedOffIn{}; // the loaded save

    entt::scoped_connection m_referenceAddedConnection;
    entt::scoped_connection m_referenceRemovedConnection;
    entt::scoped_connection m_bodyConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_actionConnection;
    entt::scoped_connection m_factionsConnection;
    entt::scoped_connection m_ownershipTransferConnection;
    entt::scoped_connection m_removeCharacterConnection;
    entt::scoped_connection m_connectedConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_assignCharacterConnection;
    entt::scoped_connection m_characterSpawnConnection;
    entt::scoped_connection m_referenceMovementSnapshotConnection;
    entt::scoped_connection m_actionEventsConnection;
    entt::scoped_connection m_mountConnection;
    entt::scoped_connection m_notifyMountConnection;
    entt::scoped_connection m_notifyRespawnConnection;
    entt::scoped_connection m_drawWeaponConnection;
    entt::scoped_connection m_beastFormChangeConnection;
    entt::scoped_connection m_addExperienceEventConnection;
    entt::scoped_connection m_syncExperienceConnection;
    entt::scoped_connection m_sceneConnection;
    entt::scoped_connection m_dialogueEventConnection;
    entt::scoped_connection m_dialogueSyncConnection;
    entt::scoped_connection m_subtitleEventConnection;
    entt::scoped_connection m_subtitleSyncConnection;
    entt::scoped_connection m_linesEndConnection;
    entt::scoped_connection m_worldChangedConnection;
    entt::scoped_connection m_faceGenRemovedConnection;
};
