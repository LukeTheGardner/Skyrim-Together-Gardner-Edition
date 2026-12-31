// Test-only peer. No game, Steam account, registry, saves or external host input.
#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/ViewBuffer.hpp>
#include <TiltedCore/Serialization.hpp>
#include <TiltedCore/Platform.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <optional>
#include <chrono>
#include <iostream>
#include <thread>
#include <mutex>
#include <deque>
#include <random>
#include <sstream>

#include <BuildInfo.h>
#include <Client.hpp>
#include <Packet.hpp>
#include <steam/isteamnetworkingutils.h>
#include <StringCache.h>
#include <Messages/AddTargetRequest.h>
#include <Messages/ClientMessageFactory.h>
#include <Messages/ServerMessageFactory.h>
#include <Gardner/BountySession.h>
#include <Gardner/LabPolicy.h>
#include <Gardner/Furniture.h>
#include <Gardner/FamilySession.h>
#include <Gardner/Respawn.h>
#include <Gardner/SessionBoundary.h>
#include <Gardner/Furniture.h>

using namespace TiltedPhoques;
using namespace std::chrono_literals;

namespace
{
template <typename... Args> void Report(const char* apName, const Args&... acValues)
{
    std::cout << "LAB " << apName;
    ((std::cout << ' ' << acValues), ...);
    std::cout << std::endl;
}

float Health(const ActorValues& acValues)
{
    auto it = acValues.ActorValuesList.find(24);
    return it == acValues.ActorValuesList.end() ? -1.f : it->second;
}

// Whose side somebody is on. What their record says comes first, then what has become of them, each as a number and a rank.
std::string Sides(const Factions& acFactions)
{
    std::string text;
    for (const auto* pList : {&acFactions.NpcFactions, &acFactions.ExtraFactions})
    {
        text += pList == &acFactions.ExtraFactions ? "|" : "";
        for (const auto& entry : *pList)
            text += (text.empty() || text.back() == '|' ? "" : ",") + std::to_string(entry.Id.BaseId) + ':' + std::to_string(entry.Rank);
    }
    return text;
}

struct Peer final : Client
{
    explicit Peer(char aName) : m_name(aName) {}

    // What the server knows about somebody apart from their health. Every NPC of a scripted player starts with 100 at most.
    void ReportValues(uint32_t aId, const ActorValues& acValues)
    {
        for (const auto& [key, value] : acValues.ActorValuesList)
            if (key != 24)
                Report("known", aId, key, value);
        for (const auto& [key, value] : acValues.ActorMaxValuesList)
            if (key != 24 || value != 100.f)
                Report("known_most", aId, key, value);
    }

    void Emit(const ClientMessage& acMessage, EPacketFlags aFlags = kReliable)
    {
        Buffer buffer(65536);
        Buffer::Writer writer(&buffer);
        writer.WriteBits(0, 8);
        acMessage.Serialize(writer);
        PacketView packet(reinterpret_cast<char*>(buffer.GetWriteData()), static_cast<uint32_t>(writer.Size()));
        Client::Send(&packet, aFlags);
    }

    void OnConnected() override
    {
        AuthenticationRequest msg;
        msg.Version = m_name == 'X' ? "incompatible-test" : BUILD_COMMIT;
        msg.Token = Gardner::SelectedSession().Pass.data();
        msg.Username = "Peer-";
        msg.Username += m_name;
        msg.Level = 10;
        msg.CellId = GameId(0, 500);
        msg.PlayerTime = m_time;
        auto& mods = msg.UserMods.ModList;
        mods.push_back({"Skyrim.esm", 0, false});
        if (m_name == 'D')
        {
            mods.push_back({"Fixture.esp", 3, false});
            mods.push_back({"FixtureLight.esl", 3, true});
        }
        else if (m_name == 'E')
        {
            mods.push_back({"local-only.esp", 1, false});
            mods.push_back({"FIXTURELIGHT.ESL", 64, true});
            mods.push_back({"fixture.ESP", 2, false});
        }
        else if (m_name == 'F')
            mods.push_back({"Other.esm", 0, false});
        else if (m_name == 'G')
            mods.push_back({"Fixture.esp", 1, true});
        else if (m_name == 'H')
            mods.front().Filename = "MissingBase.esm";
        Emit(msg);
    }

    void OnDisconnected(EDisconnectReason aReason) override
    {
        m_session.Disconnected(m_settings.RecoverBounties && m_linkLoad == Gardner::g_boundary.Load());
        m_respawn = {};
        m_simulatedGold = 1000;
        Gardner::g_boundary.ChangeLink();
        m_assigned = false;
        m_membership = 0;
        m_serial = 0;
        m_timeAt = m_skippedAt = 0;
        Report("closed", static_cast<int>(aReason));
    }

    bool OpenLab()
    {
        SteamNetworkingIPAddr addr{};
        const auto& session = Gardner::SelectedSession();
        if (session.Mode == Gardner::SessionMode::Invalid || session.Address != Gardner::kHome)
            return false;
        // Several test servers can run at once, each with a loopback port of its own.
        const char* pPort = session.Family() ? nullptr : std::getenv("GARDNER_TEST_PORT");
        const int port = pPort ? std::atoi(pPort) : session.Port();
        if (pPort && !Gardner::IsLabEndpointAllowed(static_cast<uint32_t>(port), false))
            return false;
        addr.SetIPv4(Gardner::kHome, static_cast<uint16_t>(port));
        m_linkLoad = Gardner::g_boundary.Load();
        return Client::Connect(addr);
    }

    void OnUpdate() override
    {
        if (!m_assigned || !m_settings.CooperativeBounties || m_settings.AutoPartyJoin)
            return;
        const uint64_t now = Time();
        if (now < m_nextPoll)
            return;
        m_nextPoll = now + 100;
        for (size_t i = 0; i < m_observations.size(); ++i)
        {
            const auto& view = m_observations[i].Observation;
            if (view.Local.Known)
            {
                const auto rule = static_cast<Gardner::Bounty>(i + 1);
                Dispatch(m_session.Poll(now, rule, view, m_membership, m_settings.ApplyBounties,
                    [this] { return Gardner::Capability{++m_key, static_cast<uint64_t>(m_name)}; }));
            }
        }
    }

    void OnConsume(const void* apData, uint32_t aSize) override
    {
        ViewBuffer buf(static_cast<uint8_t*>(const_cast<void*>(apData)), aSize);
        Buffer::Reader reader(&buf);
        const ServerMessageFactory factory;
        auto pMsg = factory.Extract(reader);
        if (!pMsg)
        {
            Report("error", "decode");
            return;
        }
        switch (pMsg->GetOpcode())
        {
        case AuthenticationResponse::Opcode:
        {
            const auto& msg = static_cast<const AuthenticationResponse&>(*pMsg);
            m_settings = msg.Settings;
            for (const auto& mod : msg.UserMods.ModList)
                Report("plugin", mod.Filename.c_str(), mod.Id, mod.IsLite);
            Report("auth", static_cast<int>(msg.Type), msg.PlayerId, msg.Settings.AutoPartyJoin);
            Report("settings", msg.Settings.CooperativeBounties, msg.Settings.RecoverBounties, msg.Settings.ApplyBounties);
            Report("penalties", msg.Settings.DeathSystemEnabled, msg.Settings.GoldLossRate, msg.Settings.PayAllFinesOnDeath);
            break;
        }
        case StringCacheUpdate::Opcode: StringCache::Get().Deserialize(static_cast<const StringCacheUpdate&>(*pMsg)); break;
        case ServerTimeSettings::Opcode:
        {
            const auto& msg = static_cast<const ServerTimeSettings&>(*pMsg);
            const auto& time = msg.timeModel;
            m_timeAt = msg.Tick;
            Report("time", msg.Alone, time.Time, time.Day, time.Month, time.Year, time.TimeScale);
            break;
        }
        case NotifySetTimeResult::Opcode: Report("settime", static_cast<unsigned>(static_cast<const NotifySetTimeResult&>(*pMsg).Result)); break;
        case NotifyTimeSkip::Opcode:
        {
            const auto& msg = static_cast<const NotifyTimeSkip&>(*pMsg);
            if (msg.Hours > 0.f)
                m_skippedAt = msg.Tick;
            std::string missing;
            for (const auto player : msg.Missing)
                missing += ' ' + std::to_string(player);
            Report("skip", msg.ReadyCount, msg.RequiredCount, msg.Hours, missing);
            break;
        }
        case NotifyPlayerList::Opcode: Report("list", static_cast<const NotifyPlayerList&>(*pMsg).Players.size()); break;
        case NotifyPlayerJoined::Opcode: Report("online", static_cast<const NotifyPlayerJoined&>(*pMsg).PlayerId); break;
        case NotifyPlayerLeft::Opcode: Report("offline", static_cast<const NotifyPlayerLeft&>(*pMsg).PlayerId); break;
        case NotifyPartyInvite::Opcode:
        {
            const auto& msg = static_cast<const NotifyPartyInvite&>(*pMsg);
            Report("invited", msg.InviterId, msg.Token, msg.ExpiryTick, msg.Returns);
            break;
        }
        case NotifyPartyJoined::Opcode:
        {
            const auto& msg = static_cast<const NotifyPartyJoined&>(*pMsg);
            m_membership = msg.MembershipId;
            Report("joined", msg.LeaderPlayerId, msg.IsLeader, msg.PlayerIds.size(), msg.MembershipId);
            break;
        }
        case NotifyPartyInfo::Opcode:
        {
            const auto& msg = static_cast<const NotifyPartyInfo&>(*pMsg);
            Report("party", msg.LeaderPlayerId, msg.IsLeader, msg.PlayerIds.size());
            break;
        }
        case NotifyPartyReturn::Opcode: Report("returned", static_cast<const NotifyPartyReturn&>(*pMsg).PlayerId); break;
        case NotifyWeatherChange::Opcode: Report("weather", static_cast<const NotifyWeatherChange&>(*pMsg).Id.BaseId); break;
        case NotifyPartyLeft::Opcode:
            m_membership = 0;
            ResetJournal(m_session.Policy, false);
            Report("left");
            break;
        case NotifySceneOffer::Opcode:
        {
            const auto& key = static_cast<const NotifySceneOffer&>(*pMsg).Key;
            Report("scene_offer", key.Actor, key.Epoch, key.Sequence, key.Scene.BaseId, key.Phase);
            break;
        }
        case NotifyBounty::Opcode:
        {
            const auto& msg = static_cast<const NotifyBounty&>(*pMsg);
            Report("bounty", static_cast<unsigned>(msg.Action), static_cast<unsigned>(msg.Claim.Rule), msg.Claim.Actor,
                   msg.Receipt, static_cast<unsigned>(msg.Detail), msg.Claim.Instance, msg.Claim.Target.BaseId);
            if (m_dropGrants && msg.Action == Gardner::Reply::Grant)
                Report("suppressed", msg.Claim.Actor, msg.Receipt);
            else
                Dispatch(m_session.Receive(Time(), msg, m_membership));
            break;
        }
        case NotifyQuestUpdate::Opcode: Report("legacy"); break;
        case NotifySyncExperience::Opcode: Report("xp"); break;
        case NotifyActionEvents::Opcode:
        {
            const auto& msg = static_cast<const NotifyActionEvents&>(*pMsg);
            for (const auto& [id, actions] : msg.Actions)
                if (msg.OwnershipEpochs.contains(id))
                    Report("actions", id, msg.OwnershipEpochs.at(id), actions.size());
            break;
        }
        case NotifyFactionsChanges::Opcode:
        {
            const auto& msg = static_cast<const NotifyFactionsChanges&>(*pMsg);
            for (const auto& [id, factions] : msg.Changes)
                Report("sides", id, msg.OwnershipEpochs.contains(id) ? msg.OwnershipEpochs.at(id) : 0, Sides(factions));
            break;
        }
        case AssignCharacterResponse::Opcode:
        {
            const auto& msg = static_cast<const AssignCharacterResponse&>(*pMsg);
            if (msg.Elsewhere)
            {
                if (msg.IsDead)
                    Report("fallen", msg.Cookie, msg.DiedInSession, msg.KillerPlayerId);
                Report("apart", msg.Cookie, msg.Owner, msg.OwnershipEpoch, msg.ServerId); // The last one is only for what they say.
                break;
            }
            if (msg.Cookie == 1 && msg.Owner)
                m_assigned = true;
            ReportValues(msg.ServerId, msg.AllActorValues);
            Report("assigned", msg.Cookie, msg.ServerId, msg.Owner, msg.OwnershipEpoch, msg.IsDead, Health(msg.AllActorValues));
            Report("pose", msg.Cookie, msg.ActionsToReplay.ResetAnimationGraph, msg.ActionsToReplay.Actions.size());
            for (const auto& action : msg.ActionsToReplay.Actions)
                Report("idle", msg.Cookie, action.EventName.c_str(), static_cast<int>(Gardner::ReadPose(action.Variables)));
            Report("assigned_death", msg.Cookie, msg.IsDead, msg.DiedInSession, msg.KillerPlayerId);
            if (msg.Fell)
                Report("fell", msg.Cookie, msg.KillerPlayerId);
            if (msg.Beside)
                Report("assigned_beside", msg.Cookie, msg.ServerId);
            Report("position", msg.Cookie, msg.Position.x, msg.CellId.BaseId);
            Report("bag", msg.Cookie, msg.CurrentInventory.LocalOnly, msg.CurrentInventory.Entries.size());
            for (const auto& item : msg.CurrentInventory.Entries)
                Report("assigned_item", msg.Cookie, item.BaseId.BaseId, item.Count);
            for (const auto& item : msg.Taken.Entries)
                Report("assigned_taken", msg.Cookie, item.BaseId.BaseId, item.Count);
            break;
        }
        case CharacterSpawnRequest::Opcode:
        {
            const auto& msg = static_cast<const CharacterSpawnRequest&>(*pMsg);
            ReportValues(msg.ServerId, msg.InitialActorValues);
            Report("spawn", msg.ServerId, msg.PlayerId, msg.FormId.BaseId, msg.OwnershipEpoch, msg.IsDead, Health(msg.InitialActorValues));
            Report("arrival", msg.ServerId, msg.OwnershipEpoch, msg.CellId.BaseId, int(msg.Position.x));
            if (msg.WorldSpaceId)
                Report("outdoors", msg.ServerId, msg.WorldSpaceId.BaseId);
            if (!(msg.FactionsContent == Factions{}))
                Report("spawn_sides", msg.ServerId, Sides(msg.FactionsContent));
            if (msg.StandIn)
                Report("standin", msg.ServerId, msg.BaseId.BaseId);
            if (msg.StandsFor)
                Report("stands_for", msg.ServerId, msg.StandsFor.BaseId, msg.BaseId.BaseId);
            if (msg.IsDragon)
                Report("dragon", msg.ServerId);
            if (msg.Beside)
                Report("beside", msg.ServerId, msg.StandsFor.BaseId);
            if (msg.MadeFrom)
                Report("made_from", msg.ServerId, msg.MadeFrom.BaseId);
            for (const auto& action : msg.ActionsToReplay.Actions)
                Report("spawn_idle", msg.ServerId, action.EventName.c_str(), static_cast<int>(Gardner::ReadPose(action.Variables)));
            Report("spawn_death", msg.ServerId, msg.IsDead, msg.DiedInSession);
            if (msg.RiderId)
                Report("rider", msg.ServerId, msg.RiderId);
            if (msg.IsPlayerSummon)
                Report("summon", msg.ServerId, msg.PlayerId);
            Report("spawn_bag", msg.ServerId, msg.InventoryContent.LocalOnly, msg.InventoryContent.Entries.size());
            for (const auto& item : msg.InventoryContent.Entries)
                Report("spawn_item", msg.ServerId, item.BaseId.BaseId, item.Count, item.IsWorn());
            break;
        }
        case ServerReferencesMoveRequest::Opcode:
        {
            const auto& msg = static_cast<const ServerReferencesMoveRequest&>(*pMsg);
            for (const auto& [id, sample] : msg.Updates)
                Report("move", id, sample.OwnershipEpoch, sample.Position.x, sample.CellId.BaseId);
            break;
        }
        case NotifyOwnershipTransfer::Opcode:
        {
            const auto& msg = static_cast<const NotifyOwnershipTransfer&>(*pMsg);
            if (msg.GuardHit)
                Report("guard", msg.ServerId, msg.OwnerPlayerId, msg.OwnershipEpoch);
            if (msg.Attacks)
                Report("attacks", msg.ServerId, msg.OwnerPlayerId, msg.OwnershipEpoch, msg.Victim);
            ReportValues(msg.ServerId, msg.CurrentActorData.InitialActorValues);
            Report("owner", msg.ServerId, msg.OwnerPlayerId, msg.OwnershipEpoch, msg.CurrentActorData.IsDead,
                   Health(msg.CurrentActorData.InitialActorValues), msg.CurrentActorData.InitialInventory.Entries.size());
            for (const auto& item : msg.CurrentActorData.InitialInventory.Entries)
                Report("owner_item", msg.ServerId, msg.OwnershipEpoch, item.BaseId.BaseId, item.Count);
            break;
        }
        case NotifyNpcApart::Opcode: Report("parted", static_cast<const NotifyNpcApart&>(*pMsg).ServerId); break;
        case NotifyQuestStep::Opcode:
        {
            const auto& msg = static_cast<const NotifyQuestStep&>(*pMsg);
            std::string stages;
            for (const auto* pList : {&msg.Step.Before, &msg.Step.Since})
            {
                stages += pList == &msg.Step.Since ? " |" : "";
                for (const auto stage : *pList)
                    stages += ' ' + std::to_string(stage);
            }
            Report("step", msg.PlayerId, msg.Step.Quest.BaseId, msg.Step.Speaker.BaseId, msg.Step.Accepted + 2 * msg.Far + 4 * msg.Old + 8 * msg.Step.Loaded + 16 * msg.Again + 32 * msg.Step.Round, stages);
            break;
        }
        case NotifyOwnWords::Opcode:
        {
            const auto& msg = static_cast<const NotifyOwnWords&>(*pMsg);
            Report("words", msg.PlayerId, msg.Talk.Quest.BaseId, msg.Talk.Speaker.BaseId, msg.Talk.Before, msg.Talk.Stage, msg.Talk.Said.empty() ? "-" : msg.Talk.Said.c_str());
            break;
        }
        case NotifyMissionSync::Opcode:
        {
            const auto& msg = static_cast<const NotifyMissionSync&>(*pMsg);
            for (const auto& row : msg.Frame.Rows)
            {
                std::string text;
                for (const auto* pList : {&row.Done, &row.Goals})
                {
                    text += pList == &row.Goals ? " |" : "";
                    for (const auto value : *pList)
                        text += ' ' + std::to_string(value);
                }
                Report("journal", msg.PlayerId, msg.Recipient, msg.Frame.Epoch, msg.Frame.Sequence, row.Quest.BaseId, row.Current, row.Flags, text);
            }
            break;
        }
        case NotifyMissionRecall::Opcode:
        {
            const auto& msg = static_cast<const NotifyMissionRecall&>(*pMsg);
            Report("recalled", msg.PlayerId, msg.Nonce, msg.Step.Quest.BaseId, msg.Step.Speaker.BaseId, msg.Step.Since.empty() ? 0 : msg.Step.Since.front(), msg.Step.Before.size());
            break;
        }
        case NotifyPlayerRespawn::Opcode: Report("debit", static_cast<const NotifyPlayerRespawn&>(*pMsg).GoldLost); break;
        case NotifyRespawn::Opcode:
        {
            const auto& msg = static_cast<const NotifyRespawn&>(*pMsg);
            Report("visual", msg.ActorId, msg.Recovered);
            break;
        }
        case NotifyDialogue::Opcode:
        {
            const auto& msg = static_cast<const NotifyDialogue&>(*pMsg);
            Report("line", msg.ServerId, msg.SceneId.BaseId, msg.ScenePhase, msg.MenuSpeaker, msg.Apart);
            break;
        }
        case NotifySubtitle::Opcode:
        {
            const auto& msg = static_cast<const NotifySubtitle&>(*pMsg);
            Report("subtitle", msg.ServerId, msg.SceneId.BaseId, msg.ScenePhase, msg.MenuSpeaker, msg.Apart);
            break;
        }
        case NotifyDrawWeapon::Opcode:
        {
            const auto& msg = static_cast<const NotifyDrawWeapon&>(*pMsg);
            Report("draw", msg.Id, msg.OwnershipEpoch, msg.IsWeaponDrawn);
            break;
        }
        case AssignObjectsResponse::Opcode:
        {
            const auto& msg = static_cast<const AssignObjectsResponse&>(*pMsg);
            Report("objects", msg.Objects.size());
            for (const auto& obj : msg.Objects)
            {
                if (obj.TreasureBase)
                    Report("object_base", obj.Id.BaseId, obj.TreasureBase);
                Report("object", obj.Id.BaseId, obj.ServerId, obj.IsSenderFirst, obj.IsContainer, obj.CellId.BaseId, obj.CurrentInventory.LocalOnly, obj.CurrentInventory.Entries.size());
                for (const auto& item : obj.CurrentInventory.Entries)
                    Report("object_item", obj.Id.BaseId, item.BaseId.BaseId, item.Count);
            }
            break;
        }
        case NotifyInventoryChanges::Opcode:
        {
            const auto& msg = static_cast<const NotifyInventoryChanges&>(*pMsg);
            Report(msg.Conflict ? "conflict" : "delta", msg.ServerId, msg.OwnershipEpoch, msg.Item.BaseId.BaseId, msg.Item.Count, msg.ExpectedCount, msg.Drop, msg.Sequence);
            break;
        }
        case NotifyEquipmentChanges::Opcode:
        {
            const auto& msg = static_cast<const NotifyEquipmentChanges&>(*pMsg);
            Report("equipment", msg.ServerId, msg.OwnershipEpoch, msg.ItemId.BaseId, msg.Count, msg.Unequip, msg.Sequence);
            break;
        }
        case NotifyTableware::Opcode:
        {
            const auto& state = static_cast<const NotifyTableware&>(*pMsg).PositionData;
            Report("dish", state.Reference.BaseId, state.Base.BaseId, state.Membership, int(state.Before.z), int(state.After.z));
            break;
        }
        case NotifyRideSeat::Opcode:
        {
            const auto& msg = static_cast<const NotifyRideSeat&>(*pMsg);
            const auto& r = msg.Seat;
            Report("seat", unsigned(msg.Op), r.Id, r.DriverMember, r.PassengerMember, r.Horse, r.Authority,
                   r.Driver, r.DriverActor, r.DriverEpoch, r.Passenger, r.PassengerActor, r.PassengerEpoch);
            break;
        }
        case NotifySetWaypoint::Opcode:
        {
            const auto& msg = static_cast<const NotifySetWaypoint&>(*pMsg);
            for (const auto& p : msg.Peers)
                if (p.Player)
                    Report("mappeer", p.Player, p.Membership, unsigned(p.Slot), p.Pin.Space.BaseId, p.Pin.Space ? int(p.Pin.Position.x) : 0,
                           p.Live.Space.BaseId, p.Live.Space ? int(p.Live.Position.x) : 0, msg.Sequence);
            Report("mapframe", msg.Membership, msg.Sequence);
            break;
        }
        case NotifyPartyTrade::Opcode:
        {
            const auto& msg = static_cast<const NotifyPartyTrade&>(*pMsg);
            const auto& t = msg.Terms;
            Report("trade", unsigned(msg.Phase), msg.Sequence, unsigned(msg.Ready), t.Id, t.Revision, t.Players[0],
                   t.Players[1], t.Members[0], t.Members[1], unsigned(t.Items[0]), unsigned(t.Items[1]));
            break;
        }
        case NotifyRescue::Opcode:
        {
            const auto& r = static_cast<const NotifyRescue&>(*pMsg).Data;
            Report("rescue", unsigned(r.Action), r.Target, r.Actor, r.Epoch, r.Cycle, r.Membership,
                   r.Helper, r.HelperActor, r.HelperEpoch, r.HelperMembership, r.Consent, r.Deadline);
            break;
        }
        case NotifyGroundDrop::Opcode:
        {
            const auto& drop = static_cast<const NotifyGroundDrop&>(*pMsg).Drop;
            Report("ground", unsigned(drop.Action), drop.Owner, drop.Token, drop.Base.BaseId, drop.Cell.BaseId, int(drop.Position.x));
            break;
        }
        case NotifyInventorySnapshot::Opcode:
        {
            const auto& msg = static_cast<const NotifyInventorySnapshot&>(*pMsg);
            Report("inventory", msg.ServerId, msg.OwnershipEpoch, msg.CurrentInventory.Entries.size(), msg.CurrentInventory.LocalOnly, msg.Sequence);
            for (const auto& item : msg.CurrentInventory.Entries)
                Report("item", msg.ServerId, msg.OwnershipEpoch, item.BaseId.BaseId, item.Count);
            break;
        }
        case NotifyActivate::Opcode:
        {
            const auto& msg = static_cast<const NotifyActivate&>(*pMsg);
            Report("activated", msg.Id.BaseId, msg.ActivatorId, unsigned(msg.PreActivationOpenState));
            break;
        }
        case NotifyLockChange::Opcode: Report("picked", static_cast<const NotifyLockChange&>(*pMsg).Id.BaseId); break;
        case NotifyScriptAnimation::Opcode: Report("script_animation", static_cast<const NotifyScriptAnimation&>(*pMsg).FormID); break;
        case NotifyAddTarget::Opcode:
        {
            const auto& msg = static_cast<const NotifyAddTarget&>(*pMsg);
            Report("effect", msg.TargetId, msg.CasterId, msg.SpellId.BaseId);
            break;
        }
        case NotifyRemoveSpell::Opcode:
        {
            const auto& msg = static_cast<const NotifyRemoveSpell&>(*pMsg);
            Report("dispelled", msg.TargetId, msg.SpellId.BaseId);
            break;
        }
        case NotifySpellCast::Opcode:
        {
            const auto& msg = static_cast<const NotifySpellCast&>(*pMsg);
            Report("cast", msg.CasterId, msg.SpellFormId.BaseId, msg.DesiredTarget);
            break;
        }
        case NotifyInterruptCast::Opcode: Report("cast_ended", static_cast<const NotifyInterruptCast&>(*pMsg).CasterId); break;
        case NotifyProjectileLaunch::Opcode: Report("arrow", static_cast<const NotifyProjectileLaunch&>(*pMsg).ShooterID); break;
        case NotifyTeleport::Opcode:
        {
            const auto& msg = static_cast<const NotifyTeleport&>(*pMsg);
            Report("destination", msg.Ticket, msg.CellId.BaseId, msg.WorldSpaceId.BaseId, int(msg.Position.x));
            break;
        }
        case TeleportCommandResponse::Opcode: Report("destination_by_name", static_cast<const TeleportCommandResponse&>(*pMsg).CellId.BaseId); break;
        case NotifyActorValueChanges::Opcode:
        {
            const auto& msg = static_cast<const NotifyActorValueChanges&>(*pMsg);
            if (msg.Condition != Gardner::NpcCondition::Unknown)
                Report("posture", msg.Id, msg.OwnershipEpoch, static_cast<unsigned>(msg.Condition));
            for (const auto& [key, value] : msg.Values)
                Report("value", msg.Id, msg.OwnershipEpoch, key, value);
            break;
        }
        case NotifyActorMaxValueChanges::Opcode:
        {
            const auto& msg = static_cast<const NotifyActorMaxValueChanges&>(*pMsg);
            for (const auto& [key, value] : msg.Values)
                Report("most", msg.Id, msg.OwnershipEpoch, key, value);
            break;
        }
        case NotifyRemoveCharacter::Opcode:
        {
            const auto& msg = static_cast<const NotifyRemoveCharacter&>(*pMsg);
            Report("removed", msg.ServerId, msg.Retired);
            break;
        }
        case NotifyActorTeleport::Opcode:
        {
            const auto& msg = static_cast<const NotifyActorTeleport&>(*pMsg);
            Report("teleport", msg.ServerId, msg.OwnershipEpoch, msg.FormId.BaseId, msg.CellId.BaseId);
            break;
        }
        case NotifyMount::Opcode:
        {
            const auto& msg = static_cast<const NotifyMount&>(*pMsg);
            Report("mount", msg.RiderId, msg.MountId, msg.RiderOwnershipEpoch, msg.MountOwnershipEpoch);
            break;
        }
        case NotifyPlayerHealthUpdate::Opcode:
        {
            const auto& msg = static_cast<const NotifyPlayerHealthUpdate&>(*pMsg);
            Report("vitals", msg.PlayerId, msg.Percentage);
            break;
        }
        case NotifyHealthChangeBroadcast::Opcode:
        {
            const auto& msg = static_cast<const NotifyHealthChangeBroadcast&>(*pMsg);
            if (msg.DirectPlayerHit)
                Report("struck", msg.Id, msg.OwnershipEpoch, msg.AttackerPlayerId);
            Report("health", msg.Id, msg.DeltaHealth, msg.OwnershipEpoch, msg.Sequence);
            break;
        }
        case NotifyBodyRest::Opcode:
        {
            const auto& rest = static_cast<const NotifyBodyRest&>(*pMsg).Rest;
            Report("body_rest", rest.Id, rest.OwnershipEpoch, int(rest.Position.x), int(rest.Position.y), int(rest.Position.z));
            break;
        }
        case NotifyDeathStateChange::Opcode:
        {
            const auto& msg = static_cast<const NotifyDeathStateChange&>(*pMsg);
            SeeDeath(msg.Id, msg.OwnershipEpoch, msg.IsDead);
            if (msg.RaiserPlayerId)
                Report("raised", msg.Id, msg.RaiserPlayerId);
            Report("death", msg.Id, msg.OwnershipEpoch, msg.IsDead, msg.KillerPlayerId);
            for (const auto& item : msg.DeathItems.Entries)
                Report("death_item", msg.Id, item.BaseId.BaseId, item.Count);
            break;
        }
        default: break;
        }
    }

    void Execute(const std::string& acLine)
    {
        std::istringstream in(acLine);
        std::string op;
        in >> op;
        if (op == "close_link")
        {
            if (IsConnected())
                Close();
        }
        else if (op == "reopen_link")
        {
            if (IsConnected() || !OpenLab())
                Report("error", "cannot_reopen");
        }
        else if (op == "swap_save")
        {
            const auto pending = Gardner::g_boundary.Capture();
            Gardner::g_boundary.SignalLoad();
            if (!Gardner::g_boundary.Current(pending))
                Close(false);
            ResetJournal(Session::Mode::Observe, true);
            Report("swapped", static_cast<unsigned>(m_session.Policy), m_assigned);
        }
        else if (op == "load_save")
        {
            ResetJournal(Session::Mode::Observe, true);
            Report("loaded", static_cast<unsigned>(m_session.Policy));
        }
        else if (op == "mode")
        {
            unsigned mode{};
            in >> mode;
            if (mode <= 2)
                ResetJournal(static_cast<Session::Mode>(mode), false);
            else
                Report("error", "unknown_mode");
        }
        else if (op == "drop_grants")
            in >> m_dropGrants;
        else if (op == "track")
        {
            unsigned rule{};
            TestObjective sim;
            auto& view = sim.Observation;
            auto& local = view.Local;
            local.Known = local.Running = local.Prerequisite = local.Displayed = true;
            local.Stage = Gardner::kKillObjective;
            in >> rule >> local.Target.BaseId >> view.Actor >> view.Epoch >> local.Instance >> sim.Vanilla >> sim.Confirm >> local.Dead;
            if (in && rule > 0 && rule <= m_observations.size())
            {
                m_observations[rule - 1] = sim;
                Report("tracking", rule, view.Actor, local.Instance, static_cast<unsigned>(m_session.Policy));
            }
            else
                Report("error", "unknown_objective");
        }
        else if (op == "review")
        {
            unsigned rule{};
            in >> rule;
            if (rule > 0 && rule <= m_observations.size())
            {
                const auto& slot = m_session.Slots[rule - 1];
                const auto& view = m_observations[rule - 1].Observation;
                Report("review", rule, view.Actor, view.Local.Instance, view.Local.Dead, view.Local.KillDone,
                       static_cast<unsigned>(slot.Journal.State), static_cast<unsigned>(slot.Journal.Outcome), m_calls, slot.Settled);
            }
            else
                Report("error", "unknown_objective");
        }
        else if (op == "clock") // The own clock of this game. It is told at the next login as well.
        {
            RequestPlayerTimeUpdate msg;
            bool late{}; // It was sent before the last word of the server had arrived.
            in >> m_time.Time >> m_time.Day >> m_time.Month >> m_time.Year;
            if (!in.eof())
                in >> late;
            msg.PlayerTime = m_time;
            msg.Tick = m_timeAt - late;
            Emit(msg);
        }
        else if (op == "wait") // OK in the sleep and wait menu. Zero hours stand for leaving it.
        {
            RequestTimeSkip msg;
            bool late{}; // OK was pressed again before the game had heard that the wait begins.
            in >> msg.Hours;
            if (!in.eof())
                in >> late;
            msg.Tick = m_skippedAt - late;
            Emit(msg);
        }
        else if (op == "settime")
        {
            SetTimeCommandRequest msg;
            unsigned hours{}, minutes{};
            in >> hours >> minutes;
            msg.Hours = static_cast<uint8_t>(hours);
            msg.Minutes = static_cast<uint8_t>(minutes);
            Emit(msg);
        }
        else if (op == "create")
            Emit(PartyCreateRequest{});
        else if (op == "leave")
            Emit(PartyLeaveRequest{});
        else if (op == "invite")
        {
            PartyInviteRequest msg;
            in >> msg.PlayerId;
            Emit(msg);
        }
        else if (op == "accept")
        {
            PartyAcceptInviteRequest msg;
            in >> msg.InviterId >> msg.Token;
            Emit(msg);
        }
        else if (op == "leader")
        {
            PartyChangeLeaderRequest msg;
            in >> msg.PartyMemberPlayerId;
            Emit(msg);
        }
        else if (op == "kick")
        {
            PartyKickRequest msg;
            in >> msg.PartyMemberPlayerId;
            Emit(msg);
        }
        else if (op == "weather")
        {
            RequestWeatherChange msg;
            in >> msg.Id.BaseId;
            Emit(msg);
        }
        else if (op == "ask_weather")
            Emit(RequestCurrentWeather{});
        else if (op == "bounty")
        {
            RequestBounty msg;
            uint32_t action{}, rule{}, detail{};
            auto& claim = msg.Claim;
            in >> action >> msg.Sequence >> rule >> claim.Target.ModId >> claim.Target.BaseId >> claim.Actor >> claim.Epoch >>
                claim.Instance >> claim.Membership >> claim.Key.Low >> claim.Key.High >> msg.Receipt >> detail;
            claim.Rule = static_cast<Gardner::Bounty>(rule);
            msg.Action = static_cast<Gardner::Intent>(action);
            msg.Detail = static_cast<Gardner::Reason>(detail);
            if (in)
                Emit(msg);
        }
        else if (op == "legacy")
        {
            RequestQuestUpdate msg;
            msg.Id = GameId(0, 0x95125);
            msg.ClientQuestType = 6;
            msg.Stage = 100;
            for (uint8_t i = 0; i <= 2; ++i)
            {
                msg.Status = i;
                Emit(msg);
            }
        }
        else if (op == "xp")
        {
            SyncExperienceRequest msg;
            msg.Experience = 5.f;
            Emit(msg);
        }
        else if (op == "outdoor")
        {
            ShiftGridCellRequest msg;
            in >> msg.PlayerCell.BaseId >> msg.WorldSpaceId.BaseId >> msg.CenterCoords.X;
            msg.CenterCoords.Y = 0;
            msg.Cells.push_back(msg.PlayerCell);
            Emit(msg);
        }
        else if (op == "walk") // The player's own step into another cell. The land around them is loaded later, with "outdoor".
        {
            EnterExteriorCellRequest msg;
            in >> msg.CellId.BaseId >> msg.WorldSpaceId.BaseId >> msg.CurrentCoords.X;
            msg.CurrentCoords.Y = 0;
            Emit(msg);
        }
        else if (op == "cell")
        {
            EnterInteriorCellRequest msg;
            in >> msg.CellId.BaseId;
            // Whether it is this player's own home, whom they visit there, and whether they have done so since before this room
            if (!in.eof())
                in >> msg.Own;
            if (!in.eof())
                in >> msg.Host;
            if (!in.eof())
                in >> msg.Stays;
            Emit(msg);
        }
        else if (op == "mount")
        {
            MountRequest msg;
            in >> msg.RiderId >> msg.RiderOwnershipEpoch >> msg.MountId >> msg.MountOwnershipEpoch;
            Emit(msg);
        }
        else if (op == "action")
        {
            RequestActionEvents msg;
            uint32_t id{}, epoch{};
            in >> id >> epoch;
            msg.OwnershipEpochs[id] = epoch;
            auto& event = msg.Actions[id].emplace_back();
            event.Tick = GetClock().GetCurrentTick();
            event.EventName = "IdleChairExitToStand";
            Emit(msg);
        }
        else if (op == "scuffle") // As much as the server remembers of somebody in a long fight, 32 blows with all their values.
        {
            RequestActionEvents msg;
            uint32_t id{}, epoch{};
            in >> id >> epoch;
            msg.OwnershipEpochs[id] = epoch;
            const auto& slots = Gardner::Slots();
            for (uint32_t blow = 0; blow < 32; ++blow)
            {
                auto& event = msg.Actions[id].emplace_back();
                event.Tick = GetClock().GetCurrentTick() + blow;
                event.EventName = "attackStart";
                event.Variables.GraphKey = Gardner::HumanGraph::m_key;
                event.Variables.Booleans.resize(slots.Booleans);
                for (size_t i = 0; i < slots.Integers; ++i)
                    event.Variables.Integers.push_back(m_random() % 40);
                for (size_t i = 0; i < slots.Floats; ++i)
                    event.Variables.Floats.push_back(static_cast<float>(m_random() % 60000) / 100.f - 300.f);
            }
            Emit(msg);
        }
        else if (op == "assign" || op == "assign_dead" || op == "assign_pack" || op == "assign_station" || op == "assign_guard" || op == "assign_horse" || op == "assign_leveled" || op == "assign_follower" || op == "assign_patrol" || op == "assign_summon" || op == "assign_temp" || op == "assign_kind" || op == "wildlife" || op == "traveler")
        {
            AssignCharacterRequest msg;
            msg.Position = glm::vec3(0.f);
            msg.Rotation.x = msg.Rotation.y = 0.f;
            in >> msg.Cookie >> msg.ReferenceId.BaseId >> msg.Position.x >> msg.CellId.BaseId;
            if (op == "traveler" || op == "wildlife")
                in >> msg.WorldSpaceId.BaseId;
            if (op == "assign_leveled" || op == "assign_follower" || op == "assign_patrol" || op == "wildlife")
                in >> msg.LeveledNpcPickId.BaseId >> msg.OrdinaryEncounter;
            if (op == "assign_leveled" && !in.eof())
                in >> msg.Returned;
            if (op == "assign_leveled" && !in.eof())
                in >> msg.IsPlayerSummon;
            if (op == "assign_dead" && !in.eof())
                in >> msg.LeveledNpcPickId.BaseId >> msg.OrdinaryEncounter;
            // What lies in the body of this save, as pairs of an item and a count
            if (op == "assign_dead")
            {
                for (Inventory::Entry item{}; in >> item.BaseId.BaseId >> item.Count;)
                    msg.CurrentActorData.InitialInventory.Entries.push_back(item);
                in.clear();
            }
            if (op == "assign_follower" || op == "assign_patrol")
            {
                auto& current = msg.FactionsContent.ExtraFactions.emplace_back();
                current.Id = GameId(0, op == "assign_patrol" ? 0x86EEE : 0x5C84E);
                current.Rank = 0;
            }
            msg.IsMount = op == "assign_horse";
            if (msg.IsMount)
                msg.FormId = GameId(0, 0x68D55);
            if (msg.IsMount && !in.eof())
                in >> msg.Ridden;
            if (msg.IsMount && !in.eof())
                in >> msg.WorldSpaceId.BaseId;
            if (op == "assign_kind")
                in >> msg.FormId.BaseId;
            if (op == "assign_temp")
            {
                msg.ReferenceId.ModId = 0xFFFFFFFFu;
                in >> msg.FormId.BaseId >> msg.LeveledNpcPickId.BaseId;
                if (!in.eof())
                    in >> msg.MadeFrom.BaseId;
            }
            if (op == "assign_summon")
            {
                msg.ReferenceId.ModId = 0xFFFFFFFFu;
                msg.FormId = GameId(0, 0x204c1);
                msg.IsPlayerSummon = true;
            }
            if (op == "assign_guard")
            {
                auto& guard = msg.FactionsContent.NpcFactions.emplace_back();
                guard.Id = GameId(0, 0x86EEE);
                guard.Rank = 0;
                in >> msg.CurrentActorData.IsWeaponDrawn;
            }
            if (op == "assign_station")
            {
                unsigned int choice{};
                in >> choice;
                const auto& slots = Gardner::Slots();
                auto& vars = msg.LatestAction.Variables;
                vars.GraphKey = Gardner::HumanGraph::m_key;
                vars.Booleans.resize(slots.Booleans);
                vars.Floats.resize(slots.Floats);
                vars.Integers.resize(slots.Integers);
                if (!slots.Valid(vars))
                    return;
                vars.Booleans[slots.Furniture] = choice > 0;
                vars.Booleans[slots.Sitting] = choice == 1 || choice == 3;
                if (choice == 1)
                    msg.LatestAction.EventName = "IdleChairFrontEnter";
                else if (choice != 3)
                    msg.LatestAction.EventName = "IdleBlackSmithingEnterStart";
            }
            if (op == "assign_pack")
            {
                auto& bag = msg.CurrentActorData.InitialInventory;
                auto& item = bag.Entries.emplace_back();
                in >> item.BaseId.BaseId >> item.Count >> item.IsQuestItem >> item.ExtraWorn;
                auto& gold = bag.Entries.emplace_back();
                gold.BaseId = GameId(0, 15);
                gold.Count = 777;
            }
            msg.Need = m_need;
            msg.Errand = m_errand;
            msg.Apart = m_apart;
            msg.Settled = m_settled;
            msg.Along = m_along;
            msg.Outlasts = m_outlasts;
            msg.IsDragon = m_dragon;
            msg.CurrentActorData.IsDead = op == "assign_dead";
            msg.CurrentActorData.InitialActorValues.ActorValuesList[24] = msg.CurrentActorData.IsDead ? 0.f : 100.f;
            msg.CurrentActorData.InitialActorValues.ActorMaxValuesList[24] = 100.f;
            for (const auto& [key, value] : m_carried)
                msg.CurrentActorData.InitialActorValues.ActorValuesList[key] = msg.CurrentActorData.InitialActorValues.ActorMaxValuesList[key] = value;
            Emit(msg);
        }
        else if (op == "carries") // Further values that every later assignment brings along, as pairs of a number and a value.
        {
            m_carried.clear();
            uint32_t key{};
            float value{};
            while (in >> key >> value)
                m_carried[key] = value;
            in.clear();
        }
        else if (op == "most") // An owner reports how much of something their NPC can have.
        {
            RequestActorMaxValueChanges msg;
            uint32_t key{};
            float value{};
            in >> msg.Id >> msg.OwnershipEpoch >> key >> value;
            msg.Values[key] = value;
            Emit(msg);
        }
        // "stir" goes out like the poses of a real game: each in a packet of its own, never waiting for an earlier one.
        else if (op == "move" || op == "stir" || op == "travel" || op == "ridermove")
        {
            ClientReferencesMoveRequest msg;
            uint32_t id{}, age{};
            in >> id;
            auto& sample = msg.Updates[id];
            sample.Position = glm::vec3(0.f);
            sample.Rotation.x = sample.Rotation.y = 0.f;
            in >> sample.OwnershipEpoch >> age >> sample.Position.x >> sample.CellId.BaseId;
            if (op == "travel")
                in >> sample.WorldSpaceId.BaseId;
            if (op == "ridermove")
            {
                bool mounted{};
                in >> mounted;
                auto& vars = sample.Variables;
                const auto& slots = Gardner::Slots();
                vars.GraphKey = Gardner::HumanGraph::m_key;
                vars.Booleans.resize(slots.Booleans);
                vars.Integers.resize(slots.Integers);
                vars.Floats.resize(slots.Floats);
                if (slots.Valid(vars))
                    vars.Booleans[slots.Riding] = mounted;
                if (!in.eof())
                    in >> sample.WorldSpaceId.BaseId;
            }
            msg.Tick = GetClock().GetCurrentTick() - age;
            msg.Paused = m_paused;
            Emit(msg, op == "stir" ? kUnreliableNoNagle : kReliable);
        }
        else if (op == "paused") // A map or journal. Every later pose says that nothing else moves here.
            in >> m_paused;
        else if (op == "asking") // What every later assignment says about this player's save.
        {
            unsigned need{};
            in >> need >> m_apart;
            m_need = static_cast<Gardner::Need>(need);
            m_along = false;
            if (!in.eof())
                in >> m_along; // travels with this player
            unsigned outlasts{};
            m_dragon = false;
            if (!in.eof())
                in >> outlasts >> m_dragon;
            m_outlasts = static_cast<Gardner::Outlasts>(outlasts);
        }
        else if (op == "errand") // What the quests of this save want of everybody whom they need from now on: a number, and whether they talk or play a scene.
        {                         // Then, if it matters, whether their own one has been there for a while.
            in >> m_errand.Task >> m_errand.Own;
            m_settled = false;
            if (!in.eof())
                in >> m_settled;
        }
        else if (op == "needs") // Everybody this player's save needs, as pairs of a number and a reason.
        {
            RequestNpcNeeds msg;
            uint32_t id{};
            unsigned need{};
            while (in >> id >> need)
                msg.Needs[id] = static_cast<Gardner::Need>(need);
            in.clear();
            for (const auto& [who, need] : msg.Needs)
                if (need == Gardner::Need::Story && m_errand.Task)
                    msg.Errands[who] = m_errand;
            msg.Attacks = m_attacks;
            msg.Facing = m_facing;
            msg.Along = m_companions;
            Emit(msg);
        }
        else if (op == "stand_in") // This player's own one of an NPC is somewhere else, so they ask for the partner's.
        {
            RequestStandIn msg;
            in >> msg.ServerId;
            if (!in.eof())
                in >> msg.FormId.BaseId; // Instead of the number
            Emit(msg);
        }
        else if (op == "earlier") // What have the others told since the party came together?
            Emit(RequestEarlierSteps{});
        else if (op == "step") // A quest goes on: which, whom the player talked to, accepted 1, late 2, loaded 4 and each new beginning 8, how many old stages, all stages.
        {
            RequestQuestStep msg;
            auto& step = msg.Step;
            size_t before{};
            uint32_t marks{};
            in >> step.Quest.BaseId >> step.Speaker.BaseId >> marks >> before;
            step.Accepted = marks & 1;
            step.Late = marks & 2;
            step.Loaded = marks & 4;
            step.Round = marks / 8;
            uint16_t stage{};
            while (in >> stage)
                (step.Before.size() < before ? step.Before : step.Since).push_back(stage);
            in.clear();
            Emit(msg);
        }
        else if (op == "words") // A talk that counts for nobody else: which quest, with whom, from which stage to which, what was said, - for nothing.
        {
            RequestOwnWords msg;
            std::string said;
            in >> msg.Talk.Quest.BaseId >> msg.Talk.Speaker.BaseId >> msg.Talk.Before >> msg.Talk.Stage >> said;
            msg.Talk.Said = said == "-" ? "" : said.c_str();
            Emit(msg);
        }
        else if (op == "journal") // How far a quest is: own membership, epoch, page, age in ms, quest, flags, how many stages, all of them, open goals.
        {
            RequestMissionSync msg;
            auto& row = msg.Frame.Rows.emplace_back();
            uint64_t age{};
            size_t done{};
            in >> msg.Frame.Membership >> msg.Frame.Epoch >> msg.Frame.Sequence >> age >> row.Quest.BaseId >> row.Flags >> done;
            msg.Frame.Observed = GetClock().GetCurrentTick() - age;
            uint16_t value{};
            while (in >> value)
                (row.Done.size() < done ? row.Done : row.Goals).push_back(value);
            in.clear();
            row.Current = row.Done.empty() ? 0 : row.Done.back();
            Emit(msg);
        }
        else if (op == "recall") // Asks for the words of a friend once more: own membership and epoch, theirs, their number, a new number, quest, stage.
        {
            RequestMissionRecall msg;
            in >> msg.Membership >> msg.Epoch >> msg.PeerMembership >> msg.PeerEpoch >> msg.PlayerId >> msg.Nonce >> msg.Quest.BaseId >> msg.Stage;
            msg.Observed = GetClock().GetCurrentTick();
            Emit(msg);
        }
        else if (op == "companions") // Who of its own ones travels with this player. It goes out with every later list of needs.
        {
            m_companions.clear();
            uint32_t id{};
            while (in >> id)
                m_companions.insert(id);
            in.clear();
        }
        else if (op == "attacks") // Whom this game's own NPCs attack, as pairs. It goes out with every later list of needs.
        {
            m_attacks.clear();
            uint32_t id{}, victim{};
            while (in >> id >> victim)
                m_attacks[id] = victim;
            in.clear();
        }
        else if (op == "facing") // Whom they fight at this moment, if that is somebody else.
        {
            m_facing.clear();
            uint32_t id{}, victim{};
            while (in >> id >> victim)
                m_facing[id] = victim;
            in.clear();
        }
        else if (op == "health")
        {
            RequestHealthChangeBroadcast msg;
            in >> msg.Id >> msg.OwnershipEpoch >> msg.Sequence >> msg.DeltaHealth >> msg.DirectPlayerHit;
            Emit(msg);
        }
        else if (op == "bleed")
        {
            bool bleeding{}, elapsed{};
            in >> bleeding >> elapsed;
            using Step = Gardner::RespawnCycle::Step;
            const auto step = m_assigned && m_settings.DeathSystemEnabled ?
                m_respawn.Advance(bleeding, elapsed) : Step::Idle;
            if (step == Step::Recovered)
            {
                const int32_t fee = Gardner::GoldLoss(m_simulatedGold, m_settings.GoldLossRate);
                m_simulatedGold -= fee;
                PlayerRespawnRequest msg;
                msg.Sequence = m_respawn.Sequence();
                Emit(msg);
            }
            Report("life", static_cast<unsigned>(step), m_respawn.Sequence(), m_simulatedGold);
        }
        else if (op == "line") // What an NPC says, voice and text, for a player's menu or a scene or neither
        {
            DialogueRequest msg{};
            in >> msg.ServerId >> msg.OwnershipEpoch >> msg.MenuSpeaker >> msg.SceneId.BaseId >> msg.ScenePhase;
            msg.SoundFilename = "test-line";
            Emit(msg);
            SubtitleRequest text{};
            text.ServerId = msg.ServerId;
            text.OwnershipEpoch = msg.OwnershipEpoch;
            text.MenuSpeaker = msg.MenuSpeaker;
            text.SceneId = msg.SceneId;
            text.ScenePhase = msg.ScenePhase;
            text.Text = "test-subtitle";
            Emit(text);
        }
        else if (op == "subtitle") // Only the text. Without one it is empty.
        {
            SubtitleRequest msg{};
            in >> msg.ServerId >> msg.OwnershipEpoch >> msg.MenuSpeaker >> msg.SceneId.BaseId >> msg.ScenePhase;
            if (in && (in >> std::ws).eof())
                in.clear();
            else
                in >> msg.Text;
            Emit(msg);
        }
        else if (op == "draw")
        {
            DrawWeaponRequest msg{};
            in >> msg.Id >> msg.OwnershipEpoch >> msg.IsWeaponDrawn;
            Emit(msg);
        }
        else if (op == "sides") // Whose side somebody is on now, as pairs of a faction and a rank.
        {
            RequestFactionsChanges msg;
            uint32_t id{};
            in >> id;
            in >> msg.OwnershipEpochs[id];
            Faction entry;
            int rank{};
            auto& list = msg.Changes[id].ExtraFactions;
            while (in >> entry.Id.BaseId >> rank)
            {
                entry.Rank = static_cast<int8_t>(rank);
                list.push_back(entry);
            }
            in.clear();
            Emit(msg);
        }
        else if (op == "appearance")
        {
            RequestRespawn msg{};
            in >> msg.ActorId;
            Emit(msg);
        }
        else if (op == "repeat_respawn")
        {
            PlayerRespawnRequest msg;
            in >> msg.Sequence;
            Emit(msg);
        }
        else if (op == "pause_scene")
        {
            RequestSceneHandoff msg;
            unsigned intent{};
            in >> intent >> msg.Key.Actor >> msg.Key.Epoch >> msg.Key.Sequence >> msg.Key.Scene.BaseId >> msg.Key.Phase;
            msg.Intent = static_cast<SceneIntent>(intent);
            Emit(msg);
        }
        else if (op == "release" || op == "release_to")
        {
            RequestOwnershipTransfer msg;
            unsigned why{};
            in >> msg.ServerId >> msg.OwnershipEpoch >> why;
            msg.Reason = static_cast<OwnershipReleaseReason>(why);
            if (op == "release_to")
                in >> msg.CellId.BaseId;
            msg.Position = glm::vec3(0.f);
            Emit(msg);
        }
        else if (op == "raise")
        {
            AddTargetRequest msg;
            in >> msg.TargetId;
            msg.Raises = true;
            Emit(msg);
        }
        else if (op == "dish")
        {
            RequestTableware msg;
            auto& state = msg.PositionData;
            float before{}, after{}, x{};
            in >> state.Reference.BaseId >> state.Base.BaseId >> state.Membership >> state.Moved >> before >> after >> x;
            state.Before = glm::vec3(x, 0.f, before);
            state.After = glm::vec3(x, 0.f, after);
            Emit(msg);
        }
        else if (op == "seat")
        {
            RequestRideSeat msg;
            unsigned action{};
            auto& r = msg.Seat;
            in >> action >> msg.Sequence >> r.Id >> r.DriverMember >> r.PassengerMember >> r.Horse >> r.Authority >>
                r.Driver >> r.DriverActor >> r.DriverEpoch >> r.Passenger >> r.PassengerActor >> r.PassengerEpoch;
            msg.Op = static_cast<Gardner::RideOp>(action);
            Emit(msg);
        }
        else if (op == "map")
        {
            RequestRemoveWaypoint msg;
            unsigned mode{};
            in >> msg.Sequence >> mode;
            msg.Mode = static_cast<uint8_t>(mode);
            // An omitted membership means the current one. Reaching the end of the
            // line must not mark the command as malformed. A bad number still does.
            if (in && (in >> std::ws).eof())
            {
                in.clear();
                msg.Membership = m_membership;
            }
            else
                in >> msg.Membership;
            Emit(msg);
        }
        else if (op == "pin")
        {
            RequestSetWaypoint msg;
            msg.Membership = m_membership;
            in >> msg.Sequence >> msg.WorldSpaceFormID.BaseId >> msg.Position.x >> msg.Position.y >> msg.Position.z;
            Emit(msg);
        }
        else if (op == "trade")
        {
            RequestPartyTrade msg;
            auto& t = msg.Terms;
            unsigned action{}, item{}, a{}, b{};
            in >> action >> msg.Sequence >> item >> t.Id >> t.Revision >> t.Players[0] >> t.Players[1] >>
                t.Members[0] >> t.Members[1] >> a >> b;
            msg.Action = static_cast<TradeAction>(action);
            msg.Item = static_cast<TradeItem>(item);
            t.Items = {static_cast<TradeItem>(a), static_cast<TradeItem>(b)};
            Emit(msg);
        }
        else if (op == "rescue")
        {
            RequestRescue msg;
            auto& r = msg.Data;
            unsigned action{};
            in >> action >> r.Target >> r.Actor >> r.Epoch >> r.Cycle >> r.Membership >>
                r.Helper >> r.HelperActor >> r.HelperEpoch >> r.HelperMembership >> r.Consent >> r.Deadline;
            r.Action = static_cast<Gardner::RescueAction>(action);
            Emit(msg);
        }
        else if (op == "ground")
        {
            RequestGroundDrop msg;
            auto& drop = msg.Drop;
            unsigned action{};
            float x{};
            in >> action >> drop.Owner >> drop.Token >> drop.Base.BaseId >> drop.Cell.BaseId >> x;
            drop.Position = glm::vec3(x, 0.f, 0.f);
            drop.Action = static_cast<GroundAction>(action);
            Emit(msg);
        }
        else if (op == "snapshot")
        {
            RequestInventorySnapshot msg;
            msg.Sequence = ++m_inventorySequence;
            auto& item = msg.CurrentInventory.Entries.emplace_back();
            in >> msg.ServerId >> msg.OwnershipEpoch >> item.BaseId.BaseId >> item.Count >> item.IsQuestItem;
            Emit(msg);
        }
        else if (op == "bag")
        {
            RequestInventorySnapshot msg;
            auto& item = msg.CurrentInventory.Entries.emplace_back();
            in >> msg.ServerId >> msg.OwnershipEpoch >> msg.Sequence >> item.BaseId.BaseId >> item.Count >> item.IsQuestItem >> item.ExtraWorn;
            Emit(msg);
        }
        else if (op == "delta")
        {
            RequestInventoryChanges msg;
            in >> msg.ServerId >> msg.OwnershipEpoch >> msg.Sequence >> msg.Item.BaseId.BaseId >> msg.Item.Count >>
                msg.ExpectedCount >> msg.Item.IsQuestItem >> msg.Drop >> msg.Item.ExtraWorn;
            unsigned update{}, own{};
            if (!in.eof() && in >> update)
                msg.UpdateClients = update != 0;
            if (!in.eof() && in >> own)
                msg.Private = own != 0;
            Emit(msg);
        }
        else if (op == "equip")
        {
            RequestEquipmentChanges msg;
            in >> msg.ServerId >> msg.OwnershipEpoch >> msg.Sequence >> msg.ItemId.BaseId >> msg.Count >> msg.Unequip;
            if (!msg.Unequip)
            {
                auto& item = msg.CurrentInventory.Entries.emplace_back();
                item.BaseId = msg.ItemId;
                item.ExtraWorn = true;
                item.Count = msg.Count;
            }
            Emit(msg);
        }
        else if (op == "object")
        {
            AssignObjectsRequest msg;
            ObjectData obj;
            Inventory::Entry item;
            unsigned count{};
            in >> obj.Id.BaseId >> obj.CellId.BaseId >> obj.IsContainer >> item.BaseId.BaseId >> item.Count >> item.IsQuestItem >> count;
            if (in >> obj.TreasureBase && !obj.IsContainer)
                obj.TreasureBase = 0;
            if (item.Count)
                obj.CurrentInventory.Entries.push_back(item);
            while (!in.eof() && in >> item.BaseId.BaseId >> item.Count) // more stacks in the same chest
                obj.CurrentInventory.Entries.push_back(item);
            for (unsigned i = 0; i < count && i < 250; ++i)
            {
                msg.Objects.push_back(obj);
                ++obj.Id.BaseId;
            }
            Emit(msg);
        }
        else if (op == "activate")
        {
            ActivateRequest msg;
            unsigned state{};
            in >> msg.Id.BaseId >> msg.CellId.BaseId >> msg.ActivatorId;
            if (!in.eof())
                in >> state; // open or closed before
            msg.PreActivationOpenState = static_cast<uint8_t>(state);
            Emit(msg);
        }
        else if (op == "pick")
        {
            LockChangeRequest msg;
            in >> msg.Id.BaseId >> msg.CellId.BaseId;
            Emit(msg);
        }
        else if (op == "script_animation")
        {
            ScriptAnimationRequest msg;
            in >> msg.FormID;
            msg.EventName = "Open";
            Emit(msg);
        }
        else if (op == "effect")
        {
            AddTargetRequest msg;
            in >> msg.TargetId >> msg.CasterId >> msg.SpellId.BaseId;
            msg.EffectId.BaseId = 1;
            Emit(msg);
        }
        else if (op == "dispel")
        {
            RemoveSpellRequest msg;
            in >> msg.TargetId >> msg.SpellId.BaseId;
            Emit(msg);
        }
        else if (op == "cast")
        {
            SpellCastRequest msg;
            in >> msg.CasterId >> msg.SpellFormId.BaseId >> msg.DesiredTarget;
            Emit(msg);
            InterruptCastRequest end;
            end.CasterId = msg.CasterId;
            Emit(end);
        }
        else if (op == "arrow")
        {
            ProjectileLaunchRequest msg;
            in >> msg.ShooterID;
            Emit(msg);
        }
        else if (op == "vitals")
        {
            RequestPlayerHealthUpdate msg;
            in >> msg.Percentage;
            Emit(msg);
        }
        else if (op == "destination")
        {
            TeleportRequest msg{};
            in >> msg.PlayerId >> msg.Ticket;
            Emit(msg);
        }
        else if (op == "destination_by_name")
        {
            TeleportCommandRequest msg;
            in >> msg.TargetPlayer;
            Emit(msg);
        }
        else if (op == "value")
        {
            RequestActorValueChanges msg;
            unsigned key{};
            float value{};
            in >> msg.Id >> msg.OwnershipEpoch >> key >> value;
            in >> msg.LastHealthSequence;
            unsigned state{};
            if (!in.eof() && in >> state && state <= 2)
                msg.Condition = static_cast<Gardner::NpcCondition>(state);
            msg.Values[key] = value;
            Emit(msg);
        }
        else if (op == "death" || op == "death_loot")
        {
            RequestDeathStateChange msg;
            in >> msg.Id >> msg.OwnershipEpoch >> msg.IsDead;
            if (op == "death" && !in.eof())
                in >> msg.Raised;
            if (op == "death_loot")
            {
                auto& item = msg.DeathItems.Entries.emplace_back();
                in >> item.BaseId.BaseId >> item.Count >> item.IsQuestItem;
            }
            SeeDeath(msg.Id, msg.OwnershipEpoch, msg.IsDead);
            Emit(msg);
        }
        else if (op == "body_rest")
        {
            RequestBodyRest msg;
            glm::vec3 place{};
            in >> msg.Rest.Id >> msg.Rest.OwnershipEpoch >> place.x >> place.y >> place.z;
            msg.Rest.Position = place;
            Emit(msg);
        }
        else if (op == "impair")
        {
            auto* pUtils = SteamNetworkingUtils();
            const bool ok = pUtils->SetGlobalConfigValueInt32(k_ESteamNetworkingConfig_FakePacketLag_Send, 60) &&
                            pUtils->SetGlobalConfigValueInt32(k_ESteamNetworkingConfig_FakePacketLag_Recv, 40) &&
                            pUtils->SetGlobalConfigValueFloat(k_ESteamNetworkingConfig_FakePacketLoss_Send, 6.f) &&
                            pUtils->SetGlobalConfigValueFloat(k_ESteamNetworkingConfig_FakePacketDup_Send, 8.f) &&
                            pUtils->SetGlobalConfigValueFloat(k_ESteamNetworkingConfig_FakePacketReorder_Send, 12.f);
            Report("impaired", ok);
        }
        else
            Report("error", "unknown_command");
        if (!in)
            Report("error", "bad_test_input");
    }

private:
    using Session = Gardner::BountySession;

    static uint64_t Time() noexcept
    {
        using namespace std::chrono;
        return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
    }

    // Synthetic inputs are local observations only. The shared client code must create and consume
    // the real packets. No game, persisted journal or real identity is used by this executable.
    void ResetJournal(Session::Mode aMode, bool aLoad)
    {
        m_session.Cancel(aMode, aLoad, [this](const auto& command) { Dispatch(command); });
        m_observations = {};
        m_dropGrants = false;
        m_nextPoll = 0;
    }

    void SeeDeath(uint32_t aActor, uint32_t aEpoch, bool aDead)
    {
        for (auto& sim : m_observations)
        {
            auto& observed = sim.Observation;
            if (observed.Actor != aActor || observed.Epoch != aEpoch || !observed.Local.Known)
                continue;
            observed.Local.Dead = aDead;
            if (aDead && sim.Vanilla)
            {
                observed.Local.KillDone = true;
                observed.Local.ObjectiveDone = true;
                observed.Local.Stage = Gardner::kAfterKill;
                Report("vanilla", aActor, observed.Local.Instance);
            }
        }
    }

    void Dispatch(const Session::Command& acCommand)
    {
        if (acCommand.Action == Session::Task::None)
            return;
        const auto& claim = acCommand.Claim;
        Report("choice", static_cast<unsigned>(acCommand.Action), static_cast<unsigned>(claim.Rule), claim.Actor,
               acCommand.Receipt, static_cast<unsigned>(acCommand.Outcome));
        if (acCommand.Action == Session::Task::Apply)
        {
            auto& sim = m_observations[static_cast<size_t>(claim.Rule) - 1];
            if (!m_session.TakeWrite(acCommand, sim.Observation, m_membership, m_settings.ApplyBounties))
            {
                Dispatch(m_session.SkipWrite(Time(), acCommand, sim.Observation.Local));
                return;
            }
            Report("simulated_call", claim.Actor, claim.Instance, ++m_calls);
            if (sim.Confirm)
            {
                sim.Observation.Local.KillDone = true;
                sim.Observation.Local.ObjectiveDone = true;
                sim.Observation.Local.Stage = Gardner::kAfterKill;
            }
            return;
        }
        RequestBounty packet;
        if (acCommand.Packet(m_serial, packet))
            Emit(packet);
    }

    struct TestObjective
    {
        Session::Observation Observation{};
        bool Vanilla{};
        bool Confirm{};
    };

    Session m_session{};
    ServerSettings m_settings{};
    TimeModel m_time{};
    uint64_t m_timeAt{};
    uint64_t m_skippedAt{};
    std::array<TestObjective, Gardner::kRules> m_observations{};
    uint64_t m_membership{};
    uint64_t m_inventorySequence{};
    uint64_t m_serial{};
    uint64_t m_linkLoad{};
    Gardner::RespawnCycle m_respawn{};
    int32_t m_simulatedGold{1000};
    uint64_t m_key{};
    uint64_t m_nextPoll{};
    uint32_t m_calls{};
    bool m_assigned{}, m_paused{};
    Gardner::Need m_need{};
    Gardner::Errand m_errand{};
    bool m_settled{};
    TiltedPhoques::Map<uint32_t, uint32_t> m_attacks{};
    TiltedPhoques::Map<uint32_t, uint32_t> m_facing{};
    TiltedPhoques::Map<uint32_t, float> m_carried{};
    TiltedPhoques::Set<uint32_t> m_companions{};
    bool m_apart{}, m_along{}, m_dragon{};
    Gardner::Outlasts m_outlasts{};
    std::minstd_rand m_random;
    bool m_dropGrants{};
    char m_name;
};
}

int main(int argc, char** argv)
{
    if (argc != 2 || std::string_view(argv[1]).size() != 1 || std::string_view("ABCDEFGHX").find(argv[1][0]) == std::string_view::npos)
        return 2;

    std::mutex lock;
    std::deque<std::string> lines;
    std::jthread pump([&](std::stop_token aStop)
    {
        Peer peer(argv[1][0]);
        if (!peer.OpenLab())
        {
            Report("error", "connect");
            return;
        }
        while (!aStop.stop_requested())
        {
            peer.Update();
            std::deque<std::string> pending;
            {
                std::scoped_lock guard(lock);
                pending.swap(lines);
            }
            for (const auto& line : pending)
                peer.Execute(line);
            std::this_thread::sleep_for(*argv[1] == 'X' ? 60ms : 3ms); // X has a slow computer
        }
        peer.Close();
        std::this_thread::sleep_for(100ms);
    });
    std::string command;
    while (std::getline(std::cin, command) && command != "quit")
    {
        std::scoped_lock guard(lock);
        lines.push_back(command);
    }
    return 0;
}
