#pragma once

#include <Events/PacketEvent.h>
#include <Structs/ActorData.h>
#include <Gardner/Need.h>
#include <Gardner/Realm.h>

struct UpdateEvent;
struct CharacterInteriorCellChangeEvent;
struct CharacterSpawnedEvent;
struct World;
struct AssignCharacterRequest;
struct AssignCharacterResponse;
struct CharacterSpawnRequest;
struct ClientReferencesMoveRequest;
struct RequestActionEvents;
struct RequestFactionsChanges;
struct GridCellCoords;
struct RequestOwnershipTransfer;
struct CharacterRemoveEvent;
struct CharacterExteriorCellChangeEvent;
struct OwnershipTransferEvent;
struct MountRequest;
struct RequestRespawn;
struct SyncExperienceRequest;
struct DialogueRequest;
struct RequestSceneHandoff;
struct RequestNpcNeeds;
struct RequestStandIn;
struct SubtitleRequest;
struct Player;

/**
 * @brief Manages player and actor state.
 */
struct CharacterService
{
    CharacterService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~CharacterService() noexcept = default;

    TP_NOCOPYMOVE(CharacterService);

    void FollowGuardStrike(Player* apAttacker, entt::entity aGuard, uint32_t aEpoch) const noexcept;
    static void Serialize(World& aRegistry, entt::entity aEntity, CharacterSpawnRequest* apSpawnRequest) noexcept;
    // Shows somebody to one player.
    void Announce(Player* apViewer, entt::entity aEntity) const noexcept;
    // Called by RealmService, when others live in the world this player leaves or enters.
    void ChangeRealm(Player* apPlayer, Gardner::Realm aFrom, Gardner::Realm aTo) const noexcept;
    // Tells everybody nearby that this player sits on a horse of their own game.
    void StartRide(Player* apRider, entt::entity aHorse) const noexcept;
    // Takes a horse without a rider away from everybody who only saw it under them.
    void HideHorse(entt::entity aHorse) const noexcept;
    // Only the game that runs a body can raise it, so a caster gets the one that their spell has hit.
    void HandOverBody(Player* apCaster, entt::entity aBody) const noexcept;
    // This player was there before and is somewhere else now.
    void LeaveBehind(Player* apPlayer, const CellIdComponent& acLeft) const noexcept;

protected:
    enum class OwnershipTransferReason : uint8_t
    {
        Conversation,
        ScenePause,
        GuardHit,
        Attack,
        Mount,
        Relinquish,
        OwnerUnavailable,
        Conceded,
        Need,
        Raise
    };

    void OnUpdate(const UpdateEvent& acEvent) const noexcept;
    void OnCharacterExteriorCellChange(const CharacterExteriorCellChangeEvent& acEvent) const noexcept;
    void OnCharacterInteriorCellChange(const CharacterInteriorCellChangeEvent& acEvent) const noexcept;
    void OnAssignCharacterRequest(const PacketEvent<AssignCharacterRequest>& acMessage) const noexcept;
    void OnOwnershipTransferRequest(const PacketEvent<RequestOwnershipTransfer>& acMessage) const noexcept;
    void Concede(entt::entity aEntity) const noexcept;
    [[nodiscard]] Gardner::Impact Unanswered(entt::entity aEntity) const noexcept;
    void PassOn(entt::entity aEntity, const Gardner::Impact& acBlow) const noexcept;
    void ShowStandIn(Player* apViewer, entt::entity aEntity) const noexcept;
    void LoseThrall(Player* apViewer, entt::entity aEntity) const noexcept;
    void LayToRest(entt::entity aEntity) const noexcept;
    void OnOwnershipTransferEvent(const OwnershipTransferEvent& acEvent) const noexcept;
    void OnCharacterRemoveEvent(const CharacterRemoveEvent& acEvent) const noexcept;
    void MeetAgain(Player* apPlayer, const GameId& acReference) const noexcept;
    // Theirs goes on alone, unless the shared one is where this player is.
    void PartFrom(Player* apPlayer, entt::entity aEntity) const noexcept;
    void SetAlong(entt::entity aEntity, bool aAlong) const noexcept;
    void EndAlong(entt::entity aEntity) const noexcept;
    void SettleCompanions() const noexcept;
    void OnCharacterSpawned(const CharacterSpawnedEvent& acEvent) const noexcept;
    void OnReferencesMoveRequest(const PacketEvent<ClientReferencesMoveRequest>& acMessage) const noexcept;
    void OnActionEventsRequest(const PacketEvent<RequestActionEvents>& acMessage) const noexcept;
    void OnFactionsChanges(const PacketEvent<RequestFactionsChanges>& acMessage) const noexcept;
    void OnMountRequest(const PacketEvent<MountRequest>& acMessage) const noexcept;
    void OnRequestRespawn(const PacketEvent<RequestRespawn>& acMessage) const noexcept;
    void OnSyncExperienceRequest(const PacketEvent<SyncExperienceRequest>& acMessage) const noexcept;
    void OnDialogueRequest(const PacketEvent<DialogueRequest>& acMessage) const noexcept;
    void OnSubtitleRequest(const PacketEvent<SubtitleRequest>& acMessage) const noexcept;
    void OnNpcNeeds(const PacketEvent<RequestNpcNeeds>& acMessage) const noexcept;
    void OnStandInRequest(const PacketEvent<RequestStandIn>& acMessage) const noexcept;

    void CreateCharacter(const PacketEvent<AssignCharacterRequest>& acMessage, bool aOwnOne = false) const noexcept;
    void FallAsWell(const PacketEvent<AssignCharacterRequest>& acMessage, uint32_t aStriker) const noexcept;
    void PopulateAssignmentResponse(entt::entity aEntity, AssignCharacterResponse& aResponse) const noexcept;
    static const char* GetOwnershipTransferReasonName(OwnershipTransferReason aReason) noexcept;
    bool InConversation(Player* apSpeaker, entt::entity aEntity, uint32_t aEpoch) const noexcept;
    void FollowConversation(Player* apSpeaker, entt::entity aEntity, uint32_t aEpoch, bool aWhilePaused = false) const noexcept;
    bool SpeaksFor(const Player* apPlayer, entt::entity aEntity, uint32_t aEpoch, bool aMenu, const GameId& acScene) const noexcept;
    void OnSceneHandoff(const PacketEvent<RequestSceneHandoff>& acMessage) const noexcept;
    bool CanClaimOwnership(Player* apPlayer, entt::entity aEntity, uint32_t aExpectedOwnershipEpoch, OwnershipTransferReason aReason) const noexcept;
    bool IsFighting(entt::entity aEntity) const noexcept;
    bool OwnerFighting(entt::entity aEntity) const noexcept;
    float Distance(const Player* apPlayer, entt::entity aEntity) const noexcept;
    Gardner::Need OwnerNeed(entt::entity aEntity) const noexcept;
    Gardner::Errand OwnerErrand(entt::entity aEntity) const noexcept;
    Player* Attacked(entt::entity aEntity) const noexcept;
    void SettleNeeds(entt::entity aEntity) const noexcept;
    void Adopt(entt::entity aEntity, const AssignCharacterRequest& acMessage) const noexcept;
    bool TransferOwnership(Player* apPlayer, entt::entity aEntity, OwnershipTransferReason aReason, bool aResetInvalidOwners = true) const noexcept;
    void TransferToNextOwner(entt::entity aEntity, OwnershipTransferReason aReason) const noexcept;
    ActorData BuildActorData(const entt::entity acEntity) const noexcept;

    void ProcessFactionsChanges() const noexcept;
    void RelieveSilentOwners() const noexcept;
    void SettleAllNeeds() const noexcept;
    void ReturnLent() const noexcept;
    bool GiveBack(const PacketEvent<AssignCharacterRequest>& acMessage, entt::entity aEntity) const noexcept;

private:
    World& m_world;
    mutable uint64_t m_nextRelief{};
    mutable uint64_t m_nextSettling{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_exteriorCellChangeEventConnection;
    entt::scoped_connection m_interiorCellChangeEventConnection;
    entt::scoped_connection m_characterAssignRequestConnection;
    entt::scoped_connection m_transferOwnershipConnection;
    entt::scoped_connection m_ownershipTransferEventConnection;
    entt::scoped_connection m_removeCharacterConnection;
    entt::scoped_connection m_characterSpawnedConnection;
    entt::scoped_connection m_referenceMovementSnapshotConnection;
    entt::scoped_connection m_actionEventsConnection;
    entt::scoped_connection m_factionsChangesConnection;
    entt::scoped_connection m_mountConnection;
    entt::scoped_connection m_requestRespawnConnection;
    entt::scoped_connection m_syncExperienceConnection;
    entt::scoped_connection m_sceneConnection;
    entt::scoped_connection m_dialogueConnection;
    entt::scoped_connection m_subtitleConnection;
    entt::scoped_connection m_needsConnection;
    entt::scoped_connection m_standInConnection;
};
