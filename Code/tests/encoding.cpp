#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Hash.hpp>
#include <TiltedCore/Serialization.hpp>

#include <algorithm>
#include <cctype>
#include <iterator>
#include <numeric>
#include <optional>
#include <string>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "StringCache.h"
#include "Messages/StringCacheUpdate.h"

#include <catch2/catch.hpp>

#include <Messages/ClientMessageFactory.h>
#include <Messages/ServerMessageFactory.h>
#include <Structs/Vector2_NetQuantize.h>

#include <TiltedCore/Math.hpp>
#include <TiltedCore/Platform.hpp>
#include <Gardner/Furniture.h>
#include <Gardner/Routine.h>
#include <Messages/TeleportRequest.h>
#include <Messages/RequestActorValueChanges.h>
#include <Messages/NotifyActorValueChanges.h>
#include <Messages/NotifyTeleport.h>

using namespace TiltedPhoques;

TEST_CASE("A seated pose and a workbench use compatible, stationary human snapshots", "[encoding.pose]")
{
    using namespace Gardner;
    const auto& slots = Slots();
    const auto* pGraph = AnimationGraphDescriptorManager::Get().GetDescriptor(HumanGraph::m_key);
    REQUIRE(pGraph);
    AnimationVariables vars;
    vars.GraphKey = HumanGraph::m_key;
    REQUIRE_FALSE(slots.Valid(vars));
    vars.Booleans.resize(slots.Booleans);
    vars.Floats.resize(slots.Floats);
    vars.Integers.resize(slots.Integers);
    REQUIRE(slots.Valid(vars));
    REQUIRE(MatchingGraph(vars, vars.GraphKey, *pGraph));
    REQUIRE(ReadPose(vars) == Pose::Free);
    REQUIRE(HasMotionSlots(vars));
    vars.Booleans[slots.Moving] = true;
    vars.Floats[slots.Sampled] = 120.f;
    REQUIRE(MovingOnFoot(vars));
    auto resting = vars;
    REQUIRE(SettleFeet(resting));
    REQUIRE_FALSE(MovingOnFoot(resting));
    REQUIRE_FALSE(resting.Booleans[slots.Moving]);
    REQUIRE(MovingOnFoot(vars));
    vars.Booleans[slots.Furniture] = true;
    REQUIRE(ReadPose(vars) == Pose::Working);
    vars.Booleans[slots.Sitting] = true;
    REQUIRE(ReadPose(vars) == Pose::Seated);
    REQUIRE_FALSE(SettleFeet(vars));
    Buffer buffer(2048);
    Buffer::Writer writer(&buffer);
    vars.GenerateDiff({}, writer);
    Buffer::Reader reader(&buffer);
    AnimationVariables copy;
    copy.ApplyDiff(reader);
    REQUIRE(copy == vars);
    REQUIRE(ReadPose(copy) == Pose::Seated);
    REQUIRE(HoldStation(Pose::Seated, Pose::Seated, 1, 3));
    REQUIRE(HoldStation(Pose::Working, Pose::Working, 2, 4));
    REQUIRE_FALSE(HoldStation(Pose::Seated, Pose::Free, 0, 0));
    REQUIRE_FALSE(HoldStation(Pose::Working, Pose::Working, 12, 0));
    REQUIRE_FALSE(HoldStation(Pose::Working, Pose::Working, 0, 32));
    vars.Booleans[slots.Riding] = true;
    REQUIRE(ReadPose(vars) == Pose::Mounted);
    REQUIRE_FALSE(HoldStation(Pose::Mounted, Pose::Mounted, 0, 0));
    ++vars.GraphKey;
    REQUIRE_FALSE(MatchingGraph(vars, HumanGraph::m_key, *pGraph));
    REQUIRE(ReadPose(vars) == Pose::Unknown);
    copy.Floats[0] = std::numeric_limits<float>::quiet_NaN();
    REQUIRE_FALSE(MatchingGraph(copy, HumanGraph::m_key, *pGraph));
    REQUIRE(StationEntry("IdleBlackSmithEnterInstant"));
    REQUIRE(StationEntry("IdleChairEnterInstant"));
    REQUIRE_FALSE(StationEntry("IdleChairExitToStand"));
}

TEST_CASE("Flame atronachs and slaughterfish show how they move", "[encoding.pose]")
{
    struct Creature
    {
        uint64_t Key;
        std::vector<std::string> Names; // of all variables of the behavior, in the order of their numbers
        std::vector<std::string> Booleans, Floats, Integers;
    };
    const std::vector<Creature> creatures{
        {15308051897993541273ull,
         {"Speed", "bEquipOk", "IsStaggering", "IsRecoiling", "iState", "iState_AtronachFlameDefault", "IsAttacking",
          "IsSummoned", "IsPowerAttacking", "DirectionDamped", "SpeedAcc", "TimeDelta", "Direction", "bAnimationDriven",
          "bAllowRotation", "bWantCastLeft", "bMLh_Ready", "isCasting", "iSyncIdleLocomotion", "IntDirection",
          "bHeadTrackingOn", "TargetLocation", "fMinSpeed", "TurnDamped", "TurnDelta", "FootIKEnable", "m_onOffGain",
          "m_groundAscendingGain", "m_groundDescendingGain", "m_footPlantedGain", "m_footRaisedGain", "m_footUnlockGain",
          "m_worldFromModelFeedbackGain", "m_errorUpDownBias", "m_alignWorldFromModelGain", "m_hipOrientationGain",
          "m_footPlantedAnkleHeightMS", "m_footRaisedAnkleHeightMS", "m_maxAnkleHeightMS", "m_minAnkleHeightMS",
          "SpeedSampled", "fMinMoveSpeed", "SpeedDamped", "DirectionDamping", "acc", "iWeapCategory", "iRightHandType",
          "bWantCastRight", "bMRh_Ready", "CastBlend", "CastBlendDamped", "BlendAcc", "InDualMagicState", "IsDualActive",
          "iEquippedItemState", "iLeftHandType", "bHeadTrackingOff", "iState_DragonPriestDefault", "blendDefault",
          "staggerMagnitude", "blendSlow", "iSyncDefaultState", "iSyncTurnState", "blendXtraSlow", "bHeadTracking",
          "IsAttackReady", "bDisableHeadTrack", "blendFast", "camerafromx", "camerafromy", "camerafromz", "bNoHeadTrack",
          "staggerDirection", "iGetUpType", "bForceIdleStop"},
         {"bEquipOk", "bAnimationDriven", "IsAttackReady", "bAllowRotation", "IsRecoiling", "IsStaggering", "IsAttacking",
          "bHeadTracking", "bHeadTrackingOn", "bDisableHeadTrack", "bMLh_Ready", "bWantCastLeft", "isCasting"},
         {"Speed", "TurnDelta", "Direction", "SpeedSampled", "CastBlend", "CastBlendDamped"},
         {"iSyncIdleLocomotion", "iSyncTurnState", "iSyncDefaultState"}},
        {16841759923128033557ull,
         {"iCombatStance", "iSyncIdleLocomotion", "Int32Variable00", "IsAttackReady", "iSyncTurnDirection", "bAnimationDriven",
          "blendFast", "TurnDelta", "fMinTurnDelta", "Speed", "Direction", "IsStaggering", "IsRecoiling", "bEquipOk",
          "iState_SlaughterfishSwim", "iGetUpType", "blendDefault", "iCurrentStateID", "AggroWarningBlend", "bAllowRotation",
          "iState", "SpeedSampled", "Int32Variable01"},
         {"bEquipOk", "bAnimationDriven", "IsAttackReady", "bAllowRotation", "IsRecoiling", "IsStaggering"},
         {"Speed", "TurnDelta", "Direction", "SpeedSampled"},
         {"iSyncIdleLocomotion", "iCombatStance", "iCurrentStateID"}},
    };
    for (const auto& creature : creatures)
    {
        // The game makes the key from all names, so these numbers belong to it.
        std::string names;
        for (const auto& name : creature.Names)
            std::transform(name.begin(), name.end(), std::back_inserter(names), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        REQUIRE(FHash::Crc64(reinterpret_cast<const unsigned char*>(names.data()), names.size()) == creature.Key);
        const auto* pTable = AnimationGraphDescriptorManager::Get().GetDescriptor(creature.Key);
        REQUIRE(pTable);
        const auto read = [&](const auto& acTable)
        {
            std::vector<std::string> found;
            for (const uint32_t index : acTable)
                found.push_back(creature.Names.at(index));
            return found;
        };
        REQUIRE(read(pTable->BooleanLookUpTable) == creature.Booleans);
        REQUIRE(read(pTable->FloatLookupTable) == creature.Floats);
        REQUIRE(read(pTable->IntegerLookupTable) == creature.Integers);
    }
}

TEST_CASE("Encoding factory", "[encoding.factory]")
{
    Buffer buff(1000);

    {
        AuthenticationRequest request;
        request.Token = "TesSt";

        Buffer::Writer writer(&buff);
        request.Serialize(writer);

        Buffer::Reader reader(&buff);

        const ClientMessageFactory factory;
        auto pMessage = factory.Extract(reader);

        REQUIRE(pMessage);
        REQUIRE(pMessage->GetOpcode() == request.GetOpcode());

        auto pRequest = CastUnique<AuthenticationRequest>(std::move(pMessage));
        REQUIRE(pRequest->Token == request.Token);
    }

    {
        PartyAcceptInviteRequest request;
        request.InviterId = 123456;
        request.Token = 0x100000002ull;

        Buffer::Writer writer(&buff);
        request.Serialize(writer);

        Buffer::Reader reader(&buff);

        const ClientMessageFactory factory;
        auto pMessage = factory.Extract(reader);

        REQUIRE(pMessage);
        REQUIRE(pMessage->GetOpcode() == request.GetOpcode());

        auto pRequest = CastUnique<PartyAcceptInviteRequest>(std::move(pMessage));
        REQUIRE(*pRequest == request);
    }
}

TEST_CASE("Party invitations and memberships preserve distinct generations", "[encoding.party]")
{
    NotifyPartyInvite invitation;
    invitation.InviterId = 9;
    invitation.Token = 0x100000002ull;
    invitation.ExpiryTick = 0x200000003ull;
    invitation.Returns = true;
    NotifyPartyJoined joined;
    joined.LeaderPlayerId = 9;
    joined.PlayerIds = {9, 2, 3};
    joined.MembershipId = 0x300000004ull;
    NotifyPartyReturn returned;
    returned.PlayerId = 0x80000005u;

    const auto check = [](const auto& acMessage)
    {
        Buffer buffer(128);
        Buffer::Writer writer(&buffer);
        acMessage.Serialize(writer);
        Buffer::Reader reader(&buffer);
        const ServerMessageFactory factory;
        auto pMessage = factory.Extract(reader);
        REQUIRE(pMessage);
        REQUIRE(pMessage->GetOpcode() == acMessage.GetOpcode());
        auto pResult = CastUnique<std::decay_t<decltype(acMessage)>>(std::move(pMessage));
        REQUIRE(*pResult == acMessage);
    };
    check(invitation);
    check(joined);
    check(returned);
}

TEST_CASE("Static structures", "[encoding.static]")
{
    GIVEN("GameId")
    {
        GameId sendObjects, recvObjects;
        sendObjects.ModId = 1456987;
        sendObjects.BaseId = 0x789654;

        {
            Buffer buff(1000);
            Buffer::Writer writer(&buff);

            sendObjects.Serialize(writer);

            Buffer::Reader reader(&buff);
            recvObjects.Deserialize(reader);

            REQUIRE(sendObjects == recvObjects);
        }
    }

    GIVEN("Vector3_NetQuantize")
    {
        Vector3_NetQuantize sendObjects, recvObjects;
        sendObjects.x = 142.56f;
        sendObjects.y = 45687.7f;
        sendObjects.z = -142.56f;

        {
            Buffer buff(1000);
            Buffer::Writer writer(&buff);

            sendObjects.Serialize(writer);

            Buffer::Reader reader(&buff);
            recvObjects.Deserialize(reader);

            REQUIRE(sendObjects == recvObjects);
        }
    }

    GIVEN("Vector2_NetQuantize")
    {
        Vector2_NetQuantize sendObjects, recvObjects;
        sendObjects.x = 1000.89f;
        sendObjects.y = -485632.75f;

        {
            Buffer buff(1000);
            Buffer::Writer writer(&buff);

            sendObjects.Serialize(writer);

            Buffer::Reader reader(&buff);
            recvObjects.Deserialize(reader);

            REQUIRE(sendObjects == recvObjects);
        }
    }

    GIVEN("Rotator2_NetQuantize")
    {
        Rotator2_NetQuantize sendObjects, recvObjects;
        sendObjects.x = 1.89f;
        sendObjects.y = TiltedPhoques::Pi * 2.0f;

        {
            Buffer buff(1000);
            Buffer::Writer writer(&buff);

            sendObjects.Serialize(writer);

            Buffer::Reader reader(&buff);
            recvObjects.Deserialize(reader);

            REQUIRE(sendObjects == recvObjects);
        }
    }

    GIVEN("Rotator2_NetQuantize needing wrap")
    {
        // This test is a bit dangerous as floating errors can lead to sendObjects != recvObjects but the difference is minuscule so we don't care abut such cases
        Rotator2_NetQuantize sendObjects, recvObjects;
        sendObjects.x = -1.87f;
        sendObjects.y = static_cast<float>(TiltedPhoques::Pi) * 18.0f + 3.6f;

        {
            Buffer buff(1000);
            Buffer::Writer writer(&buff);

            sendObjects.Serialize(writer);

            Buffer::Reader reader(&buff);
            recvObjects.Deserialize(reader);

            REQUIRE(sendObjects == recvObjects);
        }
    }
}

TEST_CASE("Differential structures", "[encoding.differential]")
{
    GIVEN("Full ActionEvent")
    {
        ActionEvent sendAction, recvAction;

        sendAction.ActionId = 42;
        sendAction.State1 = 6547;
        sendAction.Tick = 48;
        sendAction.ActorId = 12345678;
        sendAction.EventName = "test";
        sendAction.IdleId = 87964;
        sendAction.State2 = 8963;
        sendAction.TargetEventName = "toast";
        sendAction.TargetId = 963741;
        sendAction.TargetMod = ActionEvent::NetworkActor;
        sendAction.Type = 4;

        {
            Buffer buff(1000);
            Buffer::Writer writer(&buff);

            sendAction.GenerateDifferential(recvAction, writer);

            Buffer::Reader reader(&buff);
            recvAction.ApplyDifferential(reader);

            REQUIRE(sendAction == recvAction);
        }

        {
            Buffer buff(1000);
            Buffer::Writer writer(&buff);

            sendAction.EventName = "Plot twist !";

            sendAction.GenerateDifferential(recvAction, writer);

            Buffer::Reader reader(&buff);
            recvAction.ApplyDifferential(reader);

            REQUIRE(sendAction == recvAction);
        }
    }

    GIVEN("A single cached event name")
    {
        ActionEvent sendAction, recvAction;

        TP_UNUSED(StringCache::Get().Add("test"))

        sendAction.ActionId = 42;
        sendAction.State1 = 6547;
        sendAction.Tick = 48;
        sendAction.ActorId = 12345678;
        sendAction.EventName = "test";
        sendAction.IdleId = 87964;
        sendAction.State2 = 8963;
        sendAction.TargetEventName = "toast";
        sendAction.TargetId = 963741;
        sendAction.TargetMod = ActionEvent::NetworkActor;
        sendAction.Type = 4;

        {
            Buffer buff(1000);
            Buffer::Writer writer(&buff);

            sendAction.GenerateDifferential(recvAction, writer);

            Buffer::Reader reader(&buff);
            recvAction.ApplyDifferential(reader);

            REQUIRE(sendAction == recvAction);
        }

        {
            Buffer buff(1000);
            Buffer::Writer writer(&buff);

            sendAction.EventName = "Plot twist !";

            sendAction.GenerateDifferential(recvAction, writer);

            Buffer::Reader reader(&buff);
            recvAction.ApplyDifferential(reader);

            REQUIRE(sendAction == recvAction);
        }
    }

    GIVEN("Full Mods")
    {
        Mods sendMods, recvMods;

        Buffer buff(1000);
        Buffer::Writer writer(&buff);

        sendMods.ModList.push_back({"Hello", 42});
        sendMods.ModList.push_back({"Hi", 14});
        sendMods.ModList.push_back({"Test", 8});
        sendMods.ModList.push_back({"Toast", 49});

        sendMods.Serialize(writer);

        Buffer::Reader reader(&buff);
        recvMods.Deserialize(reader);

        REQUIRE(sendMods == recvMods);
    }

    GIVEN("AnimationVariables")
    {
        AnimationVariables vars, recvVars;
 
        vars.Booleans.resize(76);
        String testString("\xDE\xAD\xBE\xEF"
                          "\xDE\xAD\xBE\xEF\x76\xB");
        vars.String_to_VectorBool(testString, vars.Booleans);

        vars.Floats.push_back(1.f);
        vars.Floats.push_back(7.f);
        vars.Floats.push_back(12.f);
        vars.Floats.push_back(0.f);
        vars.Floats.push_back(145.f);
        vars.Floats.push_back(100.f);
        vars.Floats.push_back(-1.f);

        vars.Integers.push_back(0);
        vars.Integers.push_back(12000);
        vars.Integers.push_back(06);
        vars.Integers.push_back(7778);
        vars.Integers.push_back(41104539);

        Buffer buff(1000);
        {
            Buffer::Writer writer(&buff);

            vars.GenerateDiff(recvVars, writer);

            Buffer::Reader reader(&buff);
            recvVars.ApplyDiff(reader);

            REQUIRE(vars.Booleans == recvVars.Booleans);
            REQUIRE(vars.Floats == recvVars.Floats);
            REQUIRE(vars.Integers == recvVars.Integers);
        }

        vars.Booleans.resize(33);
        vars.Booleans[16] = false;
        vars.Booleans[17] = false;
        vars.Booleans[18] = false;
        vars.Booleans[19] = false;
        vars.Floats[3] = 42.f;
        vars.Integers[0] = 18;
        vars.Integers[3] = 0;

        {
            Buffer::Writer writer(&buff);

            vars.GenerateDiff(recvVars, writer);

            Buffer::Reader reader(&buff);
            recvVars.ApplyDiff(reader);

            REQUIRE(vars.Booleans == recvVars.Booleans);
            REQUIRE(vars.Floats == recvVars.Floats);
            REQUIRE(vars.Integers == recvVars.Integers);
        }
    }
}

TEST_CASE("Packets", "[encoding.packets]")
{
    SECTION("AuthenticationRequest")
    {
        Buffer buff(1000);

        AuthenticationRequest sendMessage, recvMessage;
        sendMessage.Token = "TesSt";
        sendMessage.UserMods.ModList.push_back({"Hello", 42});
        sendMessage.UserMods.ModList.push_back({"Hi", 14});
        sendMessage.UserMods.ModList.push_back({"Test", 8});
        sendMessage.UserMods.ModList.push_back({"Toast", 49});

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("AuthenticationResponse")
    {
        Buffer buff(1000);

        AuthenticationResponse sendMessage, recvMessage;
        sendMessage.Type = AuthenticationResponse::ResponseType::kAccepted;
        sendMessage.UserMods.ModList.push_back({"Hello", 42});
        sendMessage.UserMods.ModList.push_back({"Hi", 14});
        sendMessage.UserMods.ModList.push_back({"Test", 8});
        sendMessage.UserMods.ModList.push_back({"Toast", 49});

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("AssignCharacterRequest")
    {
        Buffer buff(1000);

        ActionEvent sendAction;
        sendAction.ActionId = 42;
        sendAction.State1 = 6547;
        sendAction.Tick = 48;
        sendAction.ActorId = 12345678;
        sendAction.EventName = "test";
        sendAction.IdleId = 87964;
        sendAction.State2 = 8963;
        sendAction.TargetEventName = "toast";
        sendAction.TargetId = 963741;
        sendAction.TargetMod = ActionEvent::NetworkActor;
        sendAction.Type = 4;

        AssignCharacterRequest sendMessage, recvMessage;
        sendMessage.Cookie = 14523698;
        sendMessage.AppearanceBuffer = "toto";
        sendMessage.CellId.BaseId = 45;
        sendMessage.Ridden = true;
        sendMessage.FormId.ModId = 48;
        sendMessage.ReferenceId.BaseId = 456799;
        sendMessage.ReferenceId.ModId = 4079;
        sendMessage.LatestAction = sendAction;
        sendMessage.Position.x = -452.4f;
        sendMessage.Position.y = 452.4f;
        sendMessage.Position.z = 125452.4f;
        sendMessage.Rotation.x = -1.87f;
        sendMessage.Rotation.y = 45.35f;
        sendMessage.Need = Gardner::Need::Story;
        sendMessage.Errand = {4000000001u, true};
        sendMessage.Apart = true;
        sendMessage.Returned = true;
        sendMessage.Outlasts = Gardner::Outlasts::FallsToo;
        sendMessage.MadeFrom = GameId(0, 0x2BFC2);
        sendMessage.OldFight = true;
        sendMessage.Along = true;
        sendMessage.HeldFor = 86400000001ull;

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
        REQUIRE((recvMessage.Need == Gardner::Need::Story && recvMessage.Errand == Gardner::Errand{4000000001u, true} && recvMessage.Apart && recvMessage.Returned && recvMessage.Outlasts == Gardner::Outlasts::FallsToo && recvMessage.OldFight && recvMessage.Along && recvMessage.HeldFor == 86400000001ull));
    }

    SECTION("EnterInteriorCellRequest")
    {
        for (const auto& [own, host] : {std::pair<bool, uint32_t>{false, 0}, {true, 0}, {false, 7}, {true, 0xFFFFFFFF}})
        {
            Buffer buff(100);
            EnterInteriorCellRequest sendMessage, recvMessage;
            sendMessage.CellId = GameId(3, 0x165A8);
            sendMessage.Own = own;
            sendMessage.Host = host;
            sendMessage.Stays = !own;
            Buffer::Writer writer(&buff);
            sendMessage.Serialize(writer);
            Buffer::Reader reader(&buff);
            uint64_t trash;
            reader.ReadBits(trash, 8); // pop opcode
            recvMessage.DeserializeRaw(reader);
            REQUIRE(sendMessage == recvMessage);
            REQUIRE((recvMessage.Own == own && recvMessage.Host == host && recvMessage.Stays == !own && recvMessage.CellId == GameId(3, 0x165A8)));
        }
    }

    GIVEN("An NPC that changes hands")
    {
        for (int one = 0; one != 3; ++one)
        {
            NotifyOwnershipTransfer sendMessage, recvMessage;
            sendMessage.ServerId = 48;
            sendMessage.OwnershipEpoch = 7;
            sendMessage.Victim = one == 1 ? 70000 : 0;
            (one == 0 ? sendMessage.GuardHit : one == 1 ? sendMessage.Attacks : sendMessage.OldFight) = true;

            Buffer buffer(4096);
            Buffer::Writer writer(&buffer);
            sendMessage.Serialize(writer);

            Buffer::Reader reader(&buffer);

            uint64_t trash;
            reader.ReadBits(trash, 8); // pop opcode

            recvMessage.DeserializeRaw(reader);

            REQUIRE(sendMessage == recvMessage);
            REQUIRE((recvMessage.GuardHit == (one == 0) && recvMessage.Attacks == (one == 1) && recvMessage.OldFight == (one == 2) && recvMessage.Victim == (one == 1 ? 70000 : 0)));
        }
    }

    GIVEN("What a save needs of its NPCs")
    {
        RequestNpcNeeds sendMessage;
        sendMessage.Needs[7] = Gardner::Need::Grudge;
        sendMessage.Needs[70000] = Gardner::Need::Story;
        sendMessage.Errands[70000] = {815, false};
        sendMessage.Errands[7] = {4000000001u, true};
        sendMessage.Needs[9] = static_cast<Gardner::Need>(6); // from a broken game
        sendMessage.Attacks[70000] = 7;
        sendMessage.Attacks[11] = 80000;
        sendMessage.Facing[11] = 80001;
        sendMessage.Along.insert(70000);
        sendMessage.Along.insert(12);

        Buffer buff(1000);
        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);
        Buffer::Reader reader(&buff);
        const auto pMessage = ClientMessageFactory{}.Extract(reader);
        REQUIRE((pMessage && pMessage->GetOpcode() == RequestNpcNeeds::Opcode));

        sendMessage.Needs[9] = Gardner::Need::None;
        REQUIRE(static_cast<const RequestNpcNeeds&>(*pMessage) == sendMessage);
        sendMessage.Along.erase(12);
        REQUIRE_FALSE(static_cast<const RequestNpcNeeds&>(*pMessage) == sendMessage);

        NotifyNpcApart sendApart;
        sendApart.ServerId = 70001;
        Buffer other(100);
        Buffer::Writer otherWriter(&other);
        sendApart.Serialize(otherWriter);
        Buffer::Reader otherReader(&other);
        const auto pApart = ServerMessageFactory{}.Extract(otherReader);
        REQUIRE((pApart && pApart->GetOpcode() == NotifyNpcApart::Opcode));
        REQUIRE(static_cast<const NotifyNpcApart&>(*pApart) == sendApart);
    }

    GIVEN("A stand-in for somebody who is somewhere else in the receiver's save")
    {
        RequestStandIn request;
        request.ServerId = 70001;
        request.FormId = GameId(1, 0x198BC);
        Buffer buff(100);
        Buffer::Writer writer(&buff);
        request.Serialize(writer);
        Buffer::Reader reader(&buff);
        const auto pRequest = ClientMessageFactory{}.Extract(reader);
        REQUIRE((pRequest && pRequest->GetOpcode() == RequestStandIn::Opcode));
        REQUIRE(static_cast<const RequestStandIn&>(*pRequest) == request);
        request.FormId = {};
        REQUIRE_FALSE(static_cast<const RequestStandIn&>(*pRequest) == request);
        request.FormId = GameId(1, 0x198BC);
        request.ServerId = 70002;
        REQUIRE_FALSE(static_cast<const RequestStandIn&>(*pRequest) == request);

        CharacterSpawnRequest arrival;
        arrival.ServerId = 70001;
        arrival.BaseId = GameId(0, 0x13BBD);
        arrival.StandsFor = GameId(0, 0x198BC);
        arrival.RiderId = 70003;
        arrival.LeveledNpcPickId = GameId(0, 0x10BF44);
        arrival.CellId = GameId(0, 0x9BCD);
        arrival.WorldSpaceId = GameId(0, 0x3C);
        arrival.MadeFrom = GameId(0, 0x2BFC2);
        arrival.Beside = true;
        arrival.IsDragon = true;
        Buffer large(1 << 16);
        Buffer::Writer largeWriter(&large);
        arrival.Serialize(largeWriter);
        Buffer::Reader largeReader(&large);
        const auto pArrival = ServerMessageFactory{}.Extract(largeReader);
        REQUIRE((pArrival && pArrival->GetOpcode() == CharacterSpawnRequest::Opcode));
        REQUIRE(static_cast<const CharacterSpawnRequest&>(*pArrival) == arrival);
        arrival.StandsFor = {};
        REQUIRE_FALSE(static_cast<const CharacterSpawnRequest&>(*pArrival) == arrival);
        arrival.StandsFor = GameId(0, 0x198BC);
        arrival.RiderId = 0;
        REQUIRE_FALSE(static_cast<const CharacterSpawnRequest&>(*pArrival) == arrival);
        arrival.RiderId = 70003;
        arrival.WorldSpaceId = GameId(0, 0x1A26F);
        REQUIRE_FALSE(static_cast<const CharacterSpawnRequest&>(*pArrival) == arrival);
        arrival.WorldSpaceId = GameId(0, 0x3C);
        arrival.MadeFrom = {};
        REQUIRE_FALSE(static_cast<const CharacterSpawnRequest&>(*pArrival) == arrival);
        arrival.MadeFrom = GameId(0, 0x2BFC2);
        REQUIRE(static_cast<const CharacterSpawnRequest&>(*pArrival) == arrival);
        arrival.IsDragon = false;
        REQUIRE_FALSE(static_cast<const CharacterSpawnRequest&>(*pArrival) == arrival);
        arrival.IsDragon = true;
        arrival.Beside = !arrival.Beside;
        REQUIRE_FALSE(static_cast<const CharacterSpawnRequest&>(*pArrival) == arrival);

        // The one that this player keeps for themselves while the party has another one
        AssignCharacterResponse answer;
        answer.ServerId = 70004;
        answer.OwnershipEpoch = 1;
        answer.Owner = answer.Beside = true;
        answer.KillerPlayerId = 70005;
        answer.Fell = true;
        Buffer third(1 << 16);
        Buffer::Writer thirdWriter(&third);
        answer.Serialize(thirdWriter);
        Buffer::Reader thirdReader(&third);
        const auto pAnswer = ServerMessageFactory{}.Extract(thirdReader);
        REQUIRE((pAnswer && pAnswer->GetOpcode() == AssignCharacterResponse::Opcode));
        REQUIRE(static_cast<const AssignCharacterResponse&>(*pAnswer) == answer);
        REQUIRE(static_cast<const AssignCharacterResponse&>(*pAnswer).Beside);
        answer.Fell = false;
        REQUIRE_FALSE(static_cast<const AssignCharacterResponse&>(*pAnswer) == answer);
        answer.Fell = true;
        answer.KillerPlayerId = 0;
        REQUIRE_FALSE(static_cast<const AssignCharacterResponse&>(*pAnswer) == answer);
        answer.KillerPlayerId = 70005;
        answer.Beside = false;
        REQUIRE_FALSE(static_cast<const AssignCharacterResponse&>(*pAnswer) == answer);
    }

    GIVEN("A quest step that a party may share")
    {
        const auto carried = [](const auto& acMessage, const auto& acFactory)
        {
            Buffer buff(2000);
            Buffer::Writer writer(&buff);
            acMessage.Serialize(writer);
            Buffer::Reader reader(&buff);
            const auto pMessage = acFactory.Extract(reader);
            REQUIRE((pMessage && pMessage->GetOpcode() == acMessage.GetOpcode()));
            return static_cast<const std::remove_cvref_t<decltype(acMessage)>&>(*pMessage);
        };
        RequestQuestStep request;
        request.Step.Quest = GameId(0, 0xD0800);
        request.Step.Speaker = GameId(4, 0x1A68C);
        request.Step.Before = {10, 20};
        request.Step.Since = {50, 65000};
        REQUIRE(carried(request, ClientMessageFactory{}) == request);
        REQUIRE(request.Step.Valid());
        NotifyQuestStep notify;
        notify.PlayerId = 70001;
        notify.Step = request.Step;
        notify.Step.Accepted = true;
        notify.Step.Goals = {0xFEDCBA98, 0, 7};
        notify.Step.Round = 300;
        notify.Far = true;
        const auto heard = carried(notify, ServerMessageFactory{});
        REQUIRE((heard == notify && heard.Far && heard.Step.Goals == notify.Step.Goals && heard.Step.Round == 300));
        notify.Far = false;
        REQUIRE((carried(notify, ServerMessageFactory{}) == notify && heard != notify));
        notify.Old = true;
        REQUIRE((carried(notify, ServerMessageFactory{}) == notify && carried(notify, ServerMessageFactory{}).Old && !heard.Old));
        notify.Again = true;
        REQUIRE((carried(notify, ServerMessageFactory{}) == notify && carried(notify, ServerMessageFactory{}).Again && !heard.Again));
        request.Step.Late = true;
        REQUIRE((carried(request, ClientMessageFactory{}) == request && request != RequestQuestStep{} && request.Step.Valid()));
        // Where a quest stands after a load is no step.
        RequestQuestStep stands = request;
        stands.Step.Loaded = true;
        REQUIRE_FALSE(stands.Step.Valid());
        stands.Step.Since.clear();
        REQUIRE((carried(stands, ClientMessageFactory{}) == stands && carried(stands, ClientMessageFactory{}).Step.Loaded && stands.Step.Valid()));

        // Lists from a broken game are not passed on, however long they are.
        const auto valid = [&](std::vector<uint16_t> aBefore, std::vector<uint16_t> aSince, bool aAccepted = false)
        {
            RequestQuestStep odd = request;
            odd.Step.Accepted = aAccepted;
            odd.Step.Before.assign(aBefore.begin(), aBefore.end());
            odd.Step.Since.assign(aSince.begin(), aSince.end());
            const bool good = odd.Step.Valid();
            REQUIRE(carried(odd, ClientMessageFactory{}).Step.Valid() == good);
            return good;
        };
        std::vector<uint16_t> most(Gardner::QuestStep::kMost);
        std::iota(most.begin(), most.end(), uint16_t{1});
        REQUIRE((valid({}, {5}) && valid(most, {200}) && valid({}, most) && valid({}, {}, true)));
        REQUIRE_FALSE((valid({}, {}) || valid({20, 10}, {30}) || valid({10}, {30, 30}) || valid({10, 10}, {30})));
        most.push_back(5000);
        REQUIRE_FALSE((valid(most, {6000}) || valid({}, most)));
        most.resize(400);
        std::iota(most.begin(), most.end(), uint16_t{1});
        REQUIRE_FALSE((valid(most, {6000}) || valid({}, most)));
        request.Step.Goals.assign(Gardner::QuestStep::kMost, 5);
        REQUIRE((carried(request, ClientMessageFactory{}) == request && request.Step.Valid()));
        request.Step.Goals.assign(400, 5);
        REQUIRE_FALSE(carried(request, ClientMessageFactory{}).Step.Valid());
        request.Step.Goals.clear();
        request.Step.Quest = {};
        REQUIRE_FALSE(request.Step.Valid());
        REQUIRE(carried(RequestEarlierSteps{}, ClientMessageFactory{}) == RequestEarlierSteps{});

        RequestOwnWords alone;
        REQUIRE_FALSE(alone.Talk.Valid());
        alone.Talk.Quest = GameId(0, 0x32926);
        REQUIRE_FALSE(alone.Talk.Valid());
        alone.Talk.Speaker = GameId(3, 0x13485);
        alone.Talk.Before = 5;
        alone.Talk.Stage = 65000;
        REQUIRE((carried(alone, ClientMessageFactory{}) == alone && alone.Talk.Valid() && alone != RequestOwnWords{}));
        alone.Talk.Said = "I'd like to rent the attic room.";
        NotifyOwnWords told;
        told.PlayerId = 70001;
        told.Talk = alone.Talk;
        REQUIRE((carried(told, ServerMessageFactory{}) == told && carried(told, ServerMessageFactory{}).Talk == alone.Talk && told != NotifyOwnWords{}));
        alone.Talk.Said = std::string(Gardner::OwnTalk::kMost, 'x').c_str();
        REQUIRE(carried(alone, ClientMessageFactory{}).Talk.Valid());
        alone.Talk.Said = std::string(Gardner::OwnTalk::kMost + 1, 'x').c_str();
        REQUIRE_FALSE(carried(alone, ClientMessageFactory{}).Talk.Valid());
    }

    GIVEN("What a party does to its bosses")
    {
        const auto carried = [](const auto& acMessage, const auto& acFactory)
        {
            Buffer buff(100);
            Buffer::Writer writer(&buff);
            acMessage.Serialize(writer);
            Buffer::Reader reader(&buff);
            const auto pMessage = acFactory.Extract(reader);
            REQUIRE((pMessage && pMessage->GetOpcode() == acMessage.GetOpcode()));
            return static_cast<const std::remove_cvref_t<decltype(acMessage)>&>(*pMessage);
        };
        RequestBossWound request;
        request.Wound = {1, 0.375f};
        REQUIRE(carried(request, ClientMessageFactory{}) == request);
        NotifyBossWound notify;
        notify.Wound = {0, 0.0125f};
        REQUIRE(carried(notify, ServerMessageFactory{}) == notify);
        REQUIRE_FALSE(carried(request, ClientMessageFactory{}) == RequestBossWound{});
        RequestBodyRest fallen;
        fallen.Rest = {0x1234, 7};
        fallen.Rest.Position = glm::vec3(-12345.f, 678.f, -90.f);
        REQUIRE(carried(fallen, ClientMessageFactory{}) == fallen);
        NotifyBodyRest rests;
        rests.Rest = fallen.Rest;
        REQUIRE(carried(rests, ServerMessageFactory{}) == rests);
        REQUIRE_FALSE(carried(fallen, ClientMessageFactory{}) == RequestBodyRest{});
    }

    GIVEN("The books on a friend's shelves")
    {
        const auto carried = [](const auto& acMessage, const auto& acFactory)
        {
            Buffer buff(1 << 17);
            Buffer::Writer writer(&buff);
            acMessage.Serialize(writer);
            Buffer::Reader reader(&buff);
            const auto pMessage = acFactory.Extract(reader);
            REQUIRE((pMessage && pMessage->GetOpcode() == acMessage.GetOpcode()));
            return static_cast<const std::remove_cvref_t<decltype(acMessage)>&>(*pMessage);
        };
        using News = Gardner::ShelfNews;
        RequestShelves question;
        question.News.Player = 70001;
        question.News.Asks = true;
        REQUIRE((carried(question, ClientMessageFactory{}) == question && question.News.Valid()));
        // Nobody who asks tells anything, and nobody asks nobody.
        question.News.Homes = {{GameId(0, 0x165A8), {}}};
        REQUIRE_FALSE(carried(question, ClientMessageFactory{}).News.Valid());
        REQUIRE_FALSE(RequestShelves{}.News.Valid());

        RequestShelves request;
        request.News.Player = 3;
        request.News.Homes = {{GameId(0, 0x165A8), {{{GameId(0, 0x1ACE5), 1}, {GameId(7, 0x801), 999}}, {}}}, {GameId(4, 0x17EBE), {}}};
        const auto heard = carried(request, ClientMessageFactory{});
        REQUIRE((heard == request && heard.News.Valid() && heard.News.Homes[0].Shelves[0][1] == News::Books{GameId(7, 0x801), 999}));
        NotifyShelves notify;
        notify.News = request.News;
        REQUIRE((carried(notify, ServerMessageFactory{}) == notify && !(notify == NotifyShelves{})));
        // A player who has not been at home yet has nothing to tell, and that is an answer as well.
        notify.News.Homes.clear();
        REQUIRE((carried(notify, ServerMessageFactory{}) == notify && notify.News.Valid()));

        request.News.Homes[0].Shelves[0] = {{GameId(0, 0x1ACE5), 0}, {GameId(0, 0x1ACE6), 0xFFFFFFFF}};
        const auto odd = carried(request, ClientMessageFactory{});
        REQUIRE((odd.News.Valid() && odd.News.Homes[0].Shelves[0][0].Count == 1 && odd.News.Homes[0].Shelves[0][1].Count == News::kMostCopies));
        request.News.Homes[0].Shelves[0] = {{GameId{}, 1}};
        REQUIRE_FALSE(carried(request, ClientMessageFactory{}).News.Valid());

        // The largest message that counts, and one too many of each list
        const auto sized = [&](const size_t aHomes, const size_t aShelves, const size_t aBooks)
        {
            const News::Shelf shelf(aBooks, News::Books{GameId(0, 0x1ACE5), 2});
            const News::Home home{GameId(0, 0x165A8), {aShelves, shelf}};
            RequestShelves large;
            large.News.Player = 3;
            large.News.Homes.assign(aHomes, home);
            const auto read = carried(large, ClientMessageFactory{});
            REQUIRE(read.News.Valid() == large.News.Valid());
            REQUIRE((read == large || (!read.News.Valid() && read.News.Homes.empty())));
            return read.News.Valid();
        };
        REQUIRE(sized(News::kMostHomes, News::kMostShelves, News::kMostBooks));
        REQUIRE_FALSE((sized(News::kMostHomes + 1, 1, 1) || sized(1, News::kMostShelves + 1, 1) || sized(1, 1, News::kMostBooks + 1)));
    }

    GIVEN("ClientReferencesMoveRequest")
    {
        ClientReferencesMoveRequest sendMessage, recvMessage;
        sendMessage.Tick = 1712345678901;
        sendMessage.Paused = true;
        auto& move = sendMessage.Updates[1];
        move.Position.x = 1234.5f;
        move.Direction = 0.75f;
        move.Calm = true;

        AnimationVariables vars;
        vars.Booleans.resize(76);
        String testString("\xDE\xAD\xBE\xEF\x76\xB");
        vars.String_to_VectorBool(testString, vars.Booleans);

        vars.Floats.push_back(1.f);
        vars.Floats.push_back(7.f);
        vars.Floats.push_back(12.f);
        vars.Floats.push_back(0.f);
        vars.Floats.push_back(145.f);
        vars.Floats.push_back(100.f);
        vars.Floats.push_back(-1.f);

        vars.Integers.push_back(0);
        vars.Integers.push_back(12000);
        vars.Integers.push_back(06);
        vars.Integers.push_back(7778);
        vars.Integers.push_back(41104539);

        move.Variables = vars;

        Buffer buff(1000);
        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(recvMessage.Tick == sendMessage.Tick);
        REQUIRE(recvMessage.Updates[1] == sendMessage.Updates[1]);
    }

    GIVEN("RequestActionEvents")
    {
        ActionEvent firstAction;
        firstAction.Tick = 1712345678901;
        firstAction.ActionId = 42;
        firstAction.TargetId = 963741;
        firstAction.TargetMod = 2;
        firstAction.State1 = 6547;
        firstAction.EventName = "jumpStandingStart";

        ActionEvent secondAction = firstAction;
        secondAction.Tick += 120;
        secondAction.ActionId = 43;
        secondAction.EventName = "attackStart";
        secondAction.TargetEventName = "toast";

        RequestActionEvents sendMessage, recvMessage;
        sendMessage.OwnershipEpochs[1] = 42;
        sendMessage.OwnershipEpochs[7] = 51;
        sendMessage.Actions[1] = {firstAction, secondAction};
        sendMessage.Actions[7] = {secondAction};

        Buffer buff(1000);
        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    GIVEN("NotifyActionEvents")
    {
        ActionEvent action;
        action.Tick = 1712345678901;
        action.ActionId = 42;
        action.EventName = "blockStart";

        NotifyActionEvents sendMessage;
        sendMessage.OwnershipEpochs[3] = 471;
        sendMessage.Actions[3] = {action, action};

        Buffer buff(1000);
        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        const ServerMessageFactory factory;
        auto pMessage = factory.Extract(reader);

        REQUIRE(pMessage);
        REQUIRE(pMessage->GetOpcode() == sendMessage.GetOpcode());
        REQUIRE(*CastUnique<NotifyActionEvents>(std::move(pMessage)) == sendMessage);
    }

    GIVEN("RequestInventorySnapshot")
    {
        Inventory::Entry armor;
        armor.BaseId.BaseId = 0x12E46;
        armor.Count = 1;
        armor.ExtraWorn = true;

        Inventory::Entry gold;
        gold.BaseId.BaseId = 0xF;
        gold.Count = 250;

        RequestInventorySnapshot sendMessage;
        sendMessage.ServerId = 0x10042;
        sendMessage.OwnershipEpoch = 7;
        sendMessage.CurrentInventory.Entries = {armor, gold};
        sendMessage.CurrentInventory.CurrentMagicEquipment.RightHandSpell.BaseId = 0x12FCD;

        Buffer buff(1000);
        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        const ClientMessageFactory factory;
        auto pMessage = factory.Extract(reader);

        REQUIRE(pMessage);
        REQUIRE(pMessage->GetOpcode() == sendMessage.GetOpcode());
        REQUIRE(*CastUnique<RequestInventorySnapshot>(std::move(pMessage)) == sendMessage);
    }

    GIVEN("NotifyInventorySnapshot")
    {
        Inventory::Entry armor;
        armor.BaseId.BaseId = 0x12E46;
        armor.Count = 1;
        armor.ExtraWornLeft = true;

        NotifyInventorySnapshot sendMessage;
        sendMessage.ServerId = 0x10042;
        sendMessage.OwnershipEpoch = 7;
        sendMessage.CurrentInventory.Entries = {armor};
        sendMessage.CurrentInventory.CurrentMagicEquipment.Shout.BaseId = 0x13E07;

        Buffer buff(1000);
        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        const ServerMessageFactory factory;
        auto pMessage = factory.Extract(reader);

        REQUIRE(pMessage);
        REQUIRE(pMessage->GetOpcode() == sendMessage.GetOpcode());
        REQUIRE(*CastUnique<NotifyInventorySnapshot>(std::move(pMessage)) == sendMessage);
    }
}

TEST_CASE("StringCache", "[encoding.string_cache]")
{
    SECTION("Messages")
    {
        StringCacheUpdate update;
        update.Values.push_back("Hello");
        update.Values.push_back("Bye");

        Buffer buff(1000);
        Buffer::Writer writer(&buff);
        update.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        StringCacheUpdate recvUpdate;
        recvUpdate.DeserializeRaw(reader);

        REQUIRE(update == recvUpdate);
    }
}

TEST_CASE("A routine check is bounded to the stalled authority interval", "[gardner][routine]")
{
    Gardner::Routine travel, post, stuck, adopted;
    adopted.Adopted = true;
    unsigned idle{}, moving{}, resets{}, resumed{};
    for (int t = 1; t <= 140; ++t)
    {
        idle += post.Observe(t * 100, 0, 0, 0, false, true);
        moving += travel.Observe(t * 100, 4.f * t, 0, 0, true, true);
        resets += stuck.Observe(t * 100, t % 2 ? 5.f : -5.f, 0, 0, true, t != 37);
        resumed += adopted.Observe(t * 100, 0, 0, 0, false, t > 15);
        if (t == 81)
            REQUIRE(resets == 0);
        if (t == 36)
            REQUIRE(resumed == 0);
    }
    REQUIRE(idle == 0);
    REQUIRE(moving == 0);
    REQUIRE(resets == 1);
    REQUIRE(resumed == 1);
}

TEST_CASE("Used doors, picked locks and chests arrive as they were sent", "[encoding.objects]")
{
    const auto check = [](const auto& acFactory, const auto& acMessage)
    {
        Buffer buffer(256);
        Buffer::Writer writer(&buffer);
        acMessage.Serialize(writer);
        Buffer::Reader reader(&buffer);
        auto pMessage = acFactory.Extract(reader);
        REQUIRE(pMessage);
        REQUIRE(pMessage->GetOpcode() == acMessage.GetOpcode());
        REQUIRE(*CastUnique<std::decay_t<decltype(acMessage)>>(std::move(pMessage)) == acMessage);
    };
    const ClientMessageFactory client;
    const ServerMessageFactory server;

    ActivateRequest used;
    used.Id = GameId(0, 0x94190);
    used.CellId = GameId(3, 0x1A26F);
    used.ActivatorId = 0x80000005u;
    used.PreActivationOpenState = 3;
    check(client, used);
    NotifyActivate repeated;
    repeated.Id = used.Id;
    repeated.ActivatorId = used.ActivatorId;
    repeated.PreActivationOpenState = used.PreActivationOpenState;
    check(server, repeated);

    LockChangeRequest picked;
    picked.Id = used.Id;
    picked.CellId = used.CellId;
    check(client, picked);
    NotifyLockChange opened;
    opened.Id = used.Id;
    check(server, opened);

    // Two in a row, so a field that only one side knows moves everything after it.
    AssignObjectsRequest seen;
    for (uint32_t id : {0x9A5B7u, 0x9A5B8u})
    {
        ObjectData chest;
        chest.ServerId = id + 1;
        chest.Id = GameId(0, id);
        chest.CellId = used.CellId;
        chest.WorldSpaceId = GameId(0, 0x3C);
        chest.CurrentCoords = GridCellCoords(-17, 20);
        chest.CurrentInventory.Entries.emplace_back().BaseId = GameId(0, 0xF);
        chest.CurrentInventory.Entries.back().Count = 25;
        chest.IsContainer = true;
        chest.TreasureBase = 0x3AC21;
        seen.Objects.push_back(chest);
    }
    check(client, seen);
    AssignObjectsResponse agreed;
    agreed.Objects = seen.Objects;
    agreed.Objects.back().IsSenderFirst = true;
    check(server, agreed);
}

TEST_CASE("A travel ticket survives both wire directions without truncation", "[gardner.motion]")
{
    TeleportRequest request{};
    request.PlayerId = 70001;
    request.Ticket = 0x123400000003ULL;
    Buffer outgoing(128);
    Buffer::Writer send(&outgoing);
    request.Serialize(send);
    Buffer::Reader read(&outgoing);
    const ClientMessageFactory client;
    auto first = client.Extract(read);
    REQUIRE(first);
    REQUIRE(first->GetOpcode() == request.GetOpcode());
    REQUIRE(*CastUnique<TeleportRequest>(std::move(first)) == request);

    NotifyTeleport reply{};
    reply.Ticket = request.Ticket;
    reply.CellId = GameId(0, 0x1234);
    reply.WorldSpaceId = GameId(0, 0x3C);
    reply.Position = glm::vec3(40000.f, -63000.f, 7.f);
    Buffer incoming(128);
    Buffer::Writer respond(&incoming);
    reply.Serialize(respond);
    Buffer::Reader receive(&incoming);
    const ServerMessageFactory server;
    auto second = server.Extract(receive);
    REQUIRE(second);
    REQUIRE(second->GetOpcode() == reply.GetOpcode());
    REQUIRE(*CastUnique<NotifyTeleport>(std::move(second)) == reply);
}

TEST_CASE("A raised body is told apart from somebody who got up again", "[gardner.motion]")
{
    for (const bool raised : {false, true})
    {
        RequestDeathStateChange report{};
        report.Id = 91;
        report.OwnershipEpoch = 130;
        report.Raised = raised;
        Buffer outgoing(128);
        Buffer::Writer send(&outgoing);
        report.Serialize(send);
        Buffer::Reader read(&outgoing);
        const ClientMessageFactory client;
        auto request = client.Extract(read);
        REQUIRE(request);
        REQUIRE(request->GetOpcode() == report.GetOpcode());
        REQUIRE(static_cast<const RequestDeathStateChange&>(*request).Raised == raised);
        REQUIRE(*CastUnique<RequestDeathStateChange>(std::move(request)) == report);

        AddTargetRequest spell{};
        spell.TargetId = 91;
        spell.ApplyStaminaPerkBonus = !raised;
        spell.Raises = raised;
        Buffer cast(128);
        Buffer::Writer sendSpell(&cast);
        spell.Serialize(sendSpell);
        Buffer::Reader readSpell(&cast);
        auto claim = client.Extract(readSpell);
        REQUIRE(claim);
        REQUIRE(claim->GetOpcode() == spell.GetOpcode());
        REQUIRE(static_cast<const AddTargetRequest&>(*claim).Raises == raised);
        REQUIRE(*CastUnique<AddTargetRequest>(std::move(claim)) == spell);

        NotifyDeathStateChange news{};
        news.Id = 91;
        news.OwnershipEpoch = 130;
        news.KillerPlayerId = 300;
        news.Raised = raised;
        news.RaiserPlayerId = raised ? 200 : 0;
        Buffer incoming(128);
        Buffer::Writer reply(&incoming);
        news.Serialize(reply);
        Buffer::Reader readReply(&incoming);
        const ServerMessageFactory server;
        auto notice = server.Extract(readReply);
        REQUIRE(notice);
        REQUIRE(notice->GetOpcode() == news.GetOpcode());
        REQUIRE(static_cast<const NotifyDeathStateChange&>(*notice).Raised == raised);
        REQUIRE(static_cast<const NotifyDeathStateChange&>(*notice).RaiserPlayerId == news.RaiserPlayerId);
        REQUIRE(*CastUnique<NotifyDeathStateChange>(std::move(notice)) == news);
    }
}

TEST_CASE("NPC health condition is paired with the correct owner and value", "[gardner.motion]")
{
    for (const auto state : {Gardner::NpcCondition::Unknown, Gardner::NpcCondition::Down, Gardner::NpcCondition::Standing})
    {
        RequestActorValueChanges report{};
        report.Id = 74;
        report.OwnershipEpoch = 130;
        report.LastHealthSequence = 0x100000007ULL;
        report.Condition = state;
        report.Values[Gardner::kHealth] = 45.f;
        report.Values[26] = 13.5f;
        Buffer outgoing(128);
        Buffer::Writer send(&outgoing);
        report.Serialize(send);
        Buffer::Reader read(&outgoing);
        const ClientMessageFactory client;
        auto request = client.Extract(read);
        REQUIRE(request);
        REQUIRE(request->GetOpcode() == report.GetOpcode());
        REQUIRE(*CastUnique<RequestActorValueChanges>(std::move(request)) == report);
        NotifyActorValueChanges notice{};
        notice.Id = report.Id;
        notice.OwnershipEpoch = report.OwnershipEpoch;
        notice.Condition = report.Condition;
        notice.Values = report.Values;
        Buffer incoming(128);
        Buffer::Writer respond(&incoming);
        notice.Serialize(respond);
        Buffer::Reader receive(&incoming);
        const ServerMessageFactory server;
        auto reply = server.Extract(receive);
        REQUIRE(reply);
        REQUIRE(reply->GetOpcode() == notice.GetOpcode());
        REQUIRE(*CastUnique<NotifyActorValueChanges>(std::move(reply)) == notice);
    }
}
