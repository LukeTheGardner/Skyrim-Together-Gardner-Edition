#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>
#include <TiltedCore/Platform.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <optional>
#include <limits>
#include <catch2/catch.hpp>
#include <Messages/ClientMessageFactory.h>
#include <Messages/ServerMessageFactory.h>
#include <Gardner/BountySession.h>
#include <Gardner/Encounter.h>
#include <Gardner/Conversation.h>
#include <Gardner/Guard.h>
#include <Gardner/LastRide.h>
#include <Gardner/SessionBoundary.h>
#include <Gardner/Respawn.h>
#include "../server/Services/BountyLedger.h"

using namespace Gardner;
using namespace TiltedPhoques;
using Task = BountyJournal::Task;

TEST_CASE("Only sustained pursuit after a witnessed ride and finished fight can end", "[gardner.mount]")
{
    LastRide ride;
    ride.Horse = 120;
    ride.Began = 1000;
    ride.Struck(12, 18, 2000);
    ride.Observe(false, 2100);
    REQUIRE_FALSE(ride.ShouldDisengage(7500, 10, true));
    REQUIRE(ride.Expired(22000));
    ride.Observe(true, 8000);
    REQUIRE_FALSE(ride.ShouldDisengage(8500, 10, true));
    ride.Observe(false, 9000);
    REQUIRE_FALSE(ride.ShouldDisengage(9500, 10, false));
    REQUIRE_FALSE(ride.ShouldDisengage(9500, 10, true));
    REQUIRE_FALSE(ride.ShouldDisengage(13999, 10, true));
    REQUIRE(ride.ShouldDisengage(14000, 10, true));
    REQUIRE_FALSE(ride.ShouldDisengage(15000, 11, true));
    REQUIRE_FALSE(ride.ShouldDisengage(20000, 0, true));
    REQUIRE_FALSE(ride.ShouldDisengage(20001, 10, true));
    ride.Struck(13, 19, 21500);
    REQUIRE_FALSE(ride.ShouldDisengage(24500, 10, true));
    REQUIRE_FALSE(ride.ShouldDisengage(27000, 10, true));
    REQUIRE_FALSE(ride.ShouldDisengage(30000, 10, false));
    ride.Observe(true, 31000);
    REQUIRE_FALSE(ride.ShouldDisengage(34000, 10, true));
    ride.Observe(false, 36000);
    REQUIRE(ride.Expired(216001));
    REQUIRE_FALSE(ride.ShouldDisengage(216001, 10, true));
}

TEST_CASE("Guard decisions require current membership and a recent local strike", "[gardner.guard]")
{
    Factions factions;
    REQUIRE_FALSE(GuardMember(factions));
    auto& guard = factions.NpcFactions.emplace_back();
    guard.Id = GameId(1, 0x86EEE);
    guard.Rank = 0;
    REQUIRE_FALSE(GuardMember(factions));
    guard.Id = GameId(0, 0x86EEE);
    REQUIRE(GuardMember(factions));
    factions.ExtraFactions.push_back(guard);
    factions.ExtraFactions.back().Rank = -1;
    REQUIRE_FALSE(GuardMember(factions));
    const GuardStrike strike{31, 4100};
    REQUIRE(strike.Recent(31, 4200, 122));
    REQUIRE_FALSE(strike.Recent(31, 7200, 122));
    REQUIRE_FALSE(strike.Recent(32, 4200, 122));
    REQUIRE_FALSE(strike.Recent(31, 4200, 400.f * 400.f));
    REQUIRE_FALSE(strike.Recent(31, 4200, std::numeric_limits<float>::quiet_NaN()));
    REQUIRE_FALSE(Arresting(0, 50000));
    REQUIRE(Arresting(50000, 50000));
    REQUIRE(Arresting(50000, 139999));
    REQUIRE_FALSE(Arresting(50000, 140000));
    REQUIRE_FALSE(Arresting(50001, 50000));
    GuardEncounter encounter{91, 5000};
    REQUIRE(encounter.Active(91, 5100, false));
    REQUIRE_FALSE(encounter.Active(92, 5100, true));
    REQUIRE_FALSE(encounter.Active(91, 13500, false));
    REQUIRE(encounter.Active(91, 13500, true));
    REQUIRE_FALSE(encounter.Active(91, 65500, true));
}

TEST_CASE("The Companions and the Orcs of a stronghold are no town guards", "[gardner.guard]")
{
    // As the game's records have them. Raven Rock's guards miss the faction for the dialogue of the others.
    const auto person = [](std::initializer_list<GameId> aFactions)
    {
        Factions factions;
        for (const auto& id : aFactions)
        {
            auto& entry = factions.NpcFactions.emplace_back();
            entry.Id = id;
            entry.Rank = 0;
        }
        return factions;
    };
    const GameId guard(0, 0x86EEE), dialogue(0, 0x2BE3B), companions(0, 0x48362), orcs(0, 0x28713);
    REQUIRE(GuardMember(person({guard, dialogue, GameId(0, 0x267EA)})));  // Whiterun
    REQUIRE(GuardMember(person({guard, GameId(2, 0x18279)})));            // Raven Rock
    REQUIRE_FALSE(GuardMember(person({guard, companions, GameId(0, 0x72834)})));
    REQUIRE_FALSE(GuardMember(person({orcs, guard})));
    // Another plugin's faction with the same number is somebody else's.
    REQUIRE(GuardMember(person({guard, GameId(3, 0x48362), GameId(3, 0x28713)})));
    // Neither does it count when somebody was only allowed to join.
    auto sworn = person({guard, companions});
    sworn.NpcFactions.back().Rank = -1;
    REQUIRE(GuardMember(sworn));
}

namespace
{
Attempt MakeClaim(uint32_t aPlayer = 1)
{
    return Attempt{Bounty::BQ02, GameId(0, 0x1234), 100, 7, 23, 1000ull + aPlayer, {42ull + aPlayer, 0xF010203040506070ull}};
}

Snapshot MakeSnapshot()
{
    Snapshot state;
    state.Known = state.Running = state.Prerequisite = state.Displayed = true;
    state.Target = GameId(0, 0x1234);
    state.Instance = 23;
    state.Stage = 10;
    return state;
}

template <class Factory, class T> void RoundTrip(const T& acMessage)
{
    Buffer buffer(128);
    Buffer::Writer writer(&buffer);
    acMessage.Serialize(writer);
    REQUIRE(writer.Size() < 80);
    Buffer::Reader reader(&buffer);
    const Factory factory;
    auto message = factory.Extract(reader);
    REQUIRE(message);
    REQUIRE(message->GetOpcode() == acMessage.GetOpcode());
    auto result = CastUnique<T>(std::move(message));
    REQUIRE(*result == acMessage);
}

uint64_t Offer(BountyLedger& aBook, const Attempt& acClaim)
{
    bool changed = false;
    REQUIRE(aBook.Register(100, 1, 0, acClaim, changed) == Reason::None);
    REQUIRE(changed);
    aBook.RecordImpact(150, 100, 7, [](const auto&) { return Reason::None; });
    REQUIRE(aBook.Register(200, 1, 0, acClaim, changed) == Reason::None);
    REQUIRE_FALSE(changed);
    uint64_t id = 0;
    aBook.Resolve(300, 100, 7, 150, [](const auto&) { return Reason::None; },
                  [&](const auto&, uint64_t aId, Reason) { id = aId; });
    REQUIRE(id != 0);
    return id;
}
}

TEST_CASE("Only reviewed records and exact active objectives qualify", "[gardner.quest]")
{
    REQUIRE(QuestBase(Bounty::None) == 0);
    REQUIRE(QuestBase(static_cast<Bounty>(255)) == 0);
    REQUIRE(QuestBase(Bounty::BQ04) == 0xCBA9A);
    const Attempt claim = MakeClaim();
    REQUIRE(claim.Valid());
    const Snapshot initial = MakeSnapshot();
    REQUIRE(initial.Eligible());
    for (auto field : {&Snapshot::Known, &Snapshot::Running, &Snapshot::Prerequisite, &Snapshot::Displayed,
                       &Snapshot::Completed, &Snapshot::Failed, &Snapshot::Busy, &Snapshot::ObjectiveDone,
                       &Snapshot::ObjectiveFailed, &Snapshot::KillDone, &Snapshot::TurnedIn})
    {
        Snapshot state = initial;
        state.*field = !(state.*field);
        REQUIRE_FALSE(state.Eligible());
        BountyJournal book;
        REQUIRE(book.Enroll(1, claim, state) == Task::None);
    }
    auto state = initial;
    state.Stage = 100;
    REQUIRE_FALSE(state.Eligible());
    state = initial;
    ++state.Instance;
    REQUIRE_FALSE(state.Matches(claim));
    state = initial;
    ++state.Target.BaseId;
    REQUIRE_FALSE(state.Matches(claim));
    state.Target.ModId = UINT32_MAX;
    REQUIRE_FALSE(state.Eligible());
}

TEST_CASE("Participation requires finite fresh positions in one space", "[gardner.quest]")
{
    Location a{GameId(0, 1), {}, 0.f, 0.f, 0.f, 10};
    Location b = a;
    REQUIRE(InRange(a, b, 100) == Reason::None);
    b.Cell.BaseId = 2;
    REQUIRE(InRange(a, b, 100) == Reason::WrongCell);
    b.World = a.World = GameId(0, 60);
    b.Z = kParticipationRadius;
    REQUIRE(InRange(a, b, 100) == Reason::None);
    b.X = 1.f;
    REQUIRE(InRange(a, b, 100) == Reason::TooFar);
    b.X = std::numeric_limits<float>::quiet_NaN();
    REQUIRE(InRange(a, b, 100) == Reason::TooFar);
    b = a;
    REQUIRE(InRange(a, b, 10 + kLocationMs) == Reason::Stale);
    REQUIRE(InRange(a, b, 9) == Reason::Stale);
    b.World.BaseId = 61;
    REQUIRE(InRange(a, b, 100) == Reason::WrongCell);
}

TEST_CASE("Scene handoffs identify both a precise phase and a single pending offer", "[gardner.wire]")
{
    RequestSceneHandoff request;
    request.Key = {0x10203040u, 13, 42, GameId{27, 0x321u}, 8};
    for (auto intent : {SceneIntent::Offer, SceneIntent::Accept, SceneIntent::Withdraw})
    {
        request.Intent = intent;
        RoundTrip<ClientMessageFactory>(request);
    }
    NotifySceneOffer reply;
    reply.Key = request.Key;
    RoundTrip<ServerMessageFactory>(reply);
    ++reply.Key.Phase;
    REQUIRE(reply.Key != request.Key);
}

TEST_CASE("Bounty control packets preserve capabilities and settings", "[gardner.wire]")
{
    RequestBounty req;
    req.Action = Intent::Witness;
    req.Claim = MakeClaim();
    req.Sequence = 0xABCDEF0011223344ull;
    req.Receipt = 0xFFEECCBBAAull;
    req.Claim.Membership = 0x1111111100000000ull;
    RoundTrip<ClientMessageFactory>(req);
    NotifyBounty msg;
    msg.Action = Reply::Grant;
    msg.Receipt = req.Receipt;
    msg.Detail = Reason::Natural;
    msg.Claim = req.Claim;
    RoundTrip<ServerMessageFactory>(msg);

    NotifySettingsChange settings;
    settings.Settings.CooperativeBounties = true;
    settings.Settings.RecoverBounties = true;
    settings.Settings.SyncPlayerCalendar = true;
    RoundTrip<ServerMessageFactory>(settings);
    ServerSettings other = settings.Settings;
    other.ApplyBounties = true;
    REQUIRE(other != settings.Settings);
    other = settings.Settings;
    other.SyncPlayerCalendar = false;
    REQUIRE(other != settings.Settings);
}

TEST_CASE("A disconnect before confirmation cannot be recovered", "[gardner.quest]")
{
    BountyLedger book;
    const auto claim = MakeClaim();
    const uint64_t id = Offer(book, claim);
    REQUIRE(book.Count(1, 301).Offered == 1);
    REQUIRE_FALSE(book.Confirm(302, 2, 0, claim.Membership, claim, id));
    REQUIRE_FALSE(book.Confirm(302, 1, 3, claim.Membership, claim, id));
    REQUIRE_FALSE(book.Confirm(302, 1, 0, claim.Membership + 1, claim, id));
    REQUIRE_FALSE(book.Recover(302, 2, claim, id));
    book.Depart(1, true);
    REQUIRE_FALSE(book.Confirm(310, 1, 0, claim.Membership, claim, id));
    REQUIRE_FALSE(book.Recover(311, 1, claim, id));
    REQUIRE_FALSE(book.Recover(311, 3, claim, id));
}

TEST_CASE("Only the matching live attempt recovers an earned undelivered receipt", "[gardner.quest]")
{
    BountyLedger book;
    const auto claim = MakeClaim();
    const uint64_t id = Offer(book, claim);
    REQUIRE(book.Confirm(302, 1, 0, claim.Membership, claim, id));
    REQUIRE_FALSE(book.Confirm(303, 1, 0, claim.Membership, claim, id));
    REQUIRE_FALSE(book.Recover(304, 3, claim, id));
    book.Depart(1, true);
    auto wrong = claim;
    ++wrong.Key.High;
    REQUIRE_FALSE(book.Recover(305, 3, wrong, id));
    wrong = claim;
    ++wrong.Instance;
    REQUIRE_FALSE(book.Recover(305, 3, wrong, id));
    REQUIRE_FALSE(book.Recover(305, 3, claim, id + 1));
    REQUIRE(book.Recover(305, 3, claim, id));
    REQUIRE_FALSE(book.Recover(306, 3, claim, id));
    REQUIRE_FALSE(book.Finish(306, 1, claim, id, Reason::Natural));
    REQUIRE(book.Finish(306, 3, claim, id, Reason::Natural));
    REQUIRE_FALSE(book.Finish(307, 3, claim, id, Reason::Natural));
    REQUIRE(book.Count(3, 307).Settled == 1);
    book.Depart(3, true);
    REQUIRE_FALSE(book.Recover(308, 3, claim, id));
    REQUIRE(book.Count(3, kRecoveryMs + 302).Settled == 0);
}

TEST_CASE("Late enrollment, stale positions, replay and overflow do not grant credit", "[gardner.quest]")
{
    BountyLedger book;
    bool changed = false;
    for (uint32_t i = 1; i <= 64; ++i)
        REQUIRE(book.Register(200, i, i, MakeClaim(i), changed) == Reason::None);
    REQUIRE(book.Register(200, 65, 65, MakeClaim(65), changed) == Reason::NoSpace);
    uint32_t denied = 0;
    const auto reject = [&](const auto&, uint64_t aId, Reason aReason)
    {
        if (!aId && aReason == Reason::NoImpact)
            ++denied;
    };
    book.Resolve(220, 100, 7, 199, [](const auto&) { return Reason::None; }, reject);
    REQUIRE(denied == 64);
    book.Resolve(230, 100, 7, 201, [](const auto&) { return Reason::None; }, reject);
    REQUIRE(denied == 64);
    REQUIRE(book.Count(1, 230).Offered == 0);
    REQUIRE(book.Register(300, 1, 1, MakeClaim(), changed) == Reason::None);
    book.Resolve(300 + kWatchMs, 100, 7, 303, [](const auto&) { return Reason::None; }, reject);
    REQUIRE(book.Count(1, 300 + kWatchMs).Offered == 0);
}

TEST_CASE("Retries back off and end independently of acknowledgement", "[gardner.quest]")
{
    BountyLedger book;
    const auto claim = MakeClaim();
    const uint64_t id = Offer(book, claim);
    REQUIRE(book.Confirm(302, 1, 0, claim.Membership, claim, id));
    uint32_t sends = 0;
    for (uint64_t t = 303; t < 130000; t += 50)
        book.Tick(t, [&](const auto&) { ++sends; });
    REQUIRE(sends == 4);
    REQUIRE(book.Count(1, 130000).Earned == 0);
    REQUIRE_FALSE(book.Recover(130000, 3, claim, id));
}

TEST_CASE("No local action is inferred from receiving a grant alone", "[gardner.journal]")
{
    const auto claim = MakeClaim();
    auto state = MakeSnapshot();
    BountyJournal slot;
    REQUIRE(slot.Grant(1, claim, 5) == Task::None);
    REQUIRE(slot.Enroll(10, claim, state) == Task::Watch);
    REQUIRE(slot.Grant(11, claim, 5) == Task::None);
    slot.Offer(12, claim, 5, claim.Membership + 1);
    REQUIRE(slot.State == BountyJournal::Stage::Watching);
    slot.Offer(13, claim, 5, claim.Membership);
    REQUIRE(slot.Step(50, state, true, true) == Task::None);
    state.Dead = true;
    REQUIRE(slot.Step(60, state, true, true) == Task::Witness);
    REQUIRE(slot.Grant(70, claim, 5) == Task::None);
    REQUIRE(slot.Step(2069, state, true, true) == Task::None);
    REQUIRE(slot.Step(2070, state, true, true) == Task::Apply);
    for (int i = 0; i < 30; ++i)
    {
        REQUIRE(slot.Grant(2071 + i, claim, 5) == Task::None);
        REQUIRE(slot.Step(2071 + i, state, true, true) == Task::None);
    }
    state.KillDone = true;
    REQUIRE(slot.Step(2200, state, true, true) == Task::Acknowledge);
    REQUIRE(slot.Outcome == Reason::Applied);
    REQUIRE(slot.Grant(2300, claim, 5) == Task::Acknowledge);
    REQUIRE(slot.Step(2400, state, true, true) == Task::None);
}

TEST_CASE("Default, vanilla, repeat, different save and branch changes are fail-closed", "[gardner.journal]")
{
    const auto claim = MakeClaim();
    auto state = MakeSnapshot();
    BountyJournal slot;
    REQUIRE(slot.Enroll(10, claim, state) == Task::Watch);
    state.Dead = true;
    slot.Offer(20, claim, 10, claim.Membership);
    REQUIRE(slot.Step(30, state, true, true) == Task::Witness);
    slot.Disconnected(true);
    REQUIRE(slot.Step(40, state, true, false) == Task::Recover);
    REQUIRE(slot.Grant(50, claim, 10) == Task::None);

    SECTION("Observation default")
    {
        REQUIRE(slot.Step(2050, state, false, false) == Task::Acknowledge);
        REQUIRE(slot.Outcome == Reason::Observed);
    }
    SECTION("Vanilla progression")
    {
        state.ObjectiveDone = true;
        REQUIRE(slot.Step(51, state, true, false) == Task::Acknowledge);
        REQUIRE(slot.Outcome == Reason::Natural);
    }
    SECTION("Repeatable")
    {
        state.Repeatable = true;
        REQUIRE(slot.Step(2050, state, true, false) == Task::Acknowledge);
        REQUIRE(slot.Outcome == Reason::Observed);
    }
    SECTION("Changed quest instance")
    {
        ++state.Instance;
        REQUIRE(slot.Step(2050, state, true, false) == Task::Decline);
    }
    SECTION("Save load clears every pending receipt")
    {
        slot = {};
        REQUIRE(slot.Grant(2060, claim, 10) == Task::None);
        REQUIRE(slot.Step(2061, state, true, true) == Task::None);
    }
    SECTION("Changed branch or prerequisite")
    {
        state.Prerequisite = false;
        REQUIRE(slot.Step(2050, state, true, false) == Task::Decline);
    }
    SECTION("Unconfirmed local write cannot be repeated")
    {
        REQUIRE(slot.Step(2050, state, true, false) == Task::Apply);
        REQUIRE(slot.Step(8050, state, true, false) == Task::Acknowledge);
        REQUIRE(slot.Outcome == Reason::Unconfirmed);
        REQUIRE(slot.Step(8051, state, true, false) == Task::None);
    }
}

namespace
{
struct LoadedCharacter
{
    BountySession Session{};
    Bounty Rule{Bounty::BQ02};
    BountySession::Observation View{MakeSnapshot(), 100, 7};
    uint64_t Membership{1001};
    bool Write{true};
    uint64_t KeyCounter{10};

    BountySession::Command Tick(uint64_t aNow)
    {
        return Session.Poll(aNow, Rule, View, Membership, Write, [&] { return Capability{++KeyCounter, 5}; });
    }

    NotifyBounty Event(Reply aType, uint64_t aReceipt = 42)
    {
        NotifyBounty message;
        message.Action = aType;
        message.Claim = Session.Lookup(Rule)->Journal.Claim;
        message.Receipt = aReceipt;
        return message;
    }

    void Earn()
    {
        REQUIRE(Tick(10).Action == Task::Watch);
        Session.Receive(15, Event(Reply::Watching, 0), Membership);
        REQUIRE(Session.Lookup(Rule)->Accepted);
        View.Local.Dead = true;
        Session.Receive(20, Event(Reply::Offer), Membership);
        REQUIRE(Tick(25).Action == Task::Witness);
        Session.Receive(30, Event(Reply::Grant), Membership);
    }
};
}

TEST_CASE("A client consumes at most one local write for a witnessed attempt", "[gardner.session]")
{
    LoadedCharacter player;
    player.Session.Policy = BountySession::Mode::Allow;
    player.Earn();
    const auto command = player.Tick(2030);
    REQUIRE(command.Action == Task::Apply);
    auto& session = player.Session;
    auto& view = player.View;
    using Mode = BountySession::Mode;

    SECTION("A local call is never serialized and survives a lost acknowledgement")
    {
        RequestBounty packet;
        uint64_t serial = 0;
        REQUIRE_FALSE(command.Packet(serial, packet));
        REQUIRE(serial == 0);
        REQUIRE(session.TakeWrite(command, view, player.Membership, true));
        REQUIRE_FALSE(session.TakeWrite(command, view, player.Membership, true));
        session.Disconnected(true);
        player.Membership = 0;
        ++view.Actor;
        ++view.Epoch;
        view.Local.KillDone = true;
        const auto recover = player.Tick(3000);
        REQUIRE(recover.Action == Task::Recover);
        REQUIRE(recover.Packet(serial, packet));
        REQUIRE(packet.Action == Intent::Recover);
        REQUIRE(packet.Sequence == 1);
        REQUIRE(packet.Claim == command.Claim);
        REQUIRE(player.Tick(3010).Action == Task::None);
        session.Receive(3020, player.Event(Reply::Grant), 0);
        const auto result = player.Tick(3021);
        REQUIRE(result.Action == Task::Acknowledge);
        REQUIRE(result.Outcome == Reason::Applied);
        REQUIRE_FALSE(session.TakeWrite(command, view, player.Membership, true));
        REQUIRE(session.Receive(3022, player.Event(Reply::Grant), 0).Action == Task::Acknowledge);
        auto settled = player.Event(Reply::Settled);
        settled.Detail = result.Outcome;
        session.Receive(3030, settled, 0);
        REQUIRE(session.Lookup(player.Rule)->Settled);
    }
    SECTION("Local completion between checks wins")
    {
        view.Local.ObjectiveDone = true;
        REQUIRE_FALSE(session.TakeWrite(command, view, player.Membership, true));
        REQUIRE(session.SkipWrite(2031, command, view.Local).Outcome == Reason::Natural);
    }
    SECTION("A transient ownership change consumes the opportunity")
    {
        ++view.Epoch;
        REQUIRE_FALSE(session.TakeWrite(command, view, player.Membership, true));
        --view.Epoch;
        REQUIRE_FALSE(session.TakeWrite(command, view, player.Membership, true));
        REQUIRE(session.SkipWrite(2031, command, view.Local).Action == Task::Decline);
    }
    SECTION("A new save revokes a prepared call and all prior authority")
    {
        const auto old = player.Event(Reply::Grant);
        int cancellations = 0;
        session.Cancel(Mode::Allow, true, [&](const auto& cmd) {
            REQUIRE(cmd.Action == Task::Decline);
            ++cancellations;
        });
        REQUIRE(cancellations == 1);
        REQUIRE(session.Policy == Mode::Observe);
        REQUIRE_FALSE(session.TakeWrite(command, view, player.Membership, true));
        REQUIRE(session.Receive(2040, old, player.Membership).Action == Task::None);
        REQUIRE(player.Tick(2050).Action == Task::None);
        view.Local.Dead = false;
        REQUIRE(player.Tick(2060).Claim.Key != old.Claim.Key);
        session.Receive(2070, old, player.Membership);
        REQUIRE(session.Lookup(player.Rule)->Journal.State == BountySession::Stage::Watching);
    }
    SECTION("Leaving the party cannot clear the one-call limit")
    {
        REQUIRE(session.TakeWrite(command, view, player.Membership, true));
        session.Cancel(Mode::Allow, false, [](const auto&) {});
        view.Local.Dead = false;
        ++player.Membership;
        REQUIRE(player.Tick(3000).Action == Task::None);
        ++view.Local.Instance;
        REQUIRE(player.Tick(3001).Action == Task::Watch);
    }
}

TEST_CASE("Quest proof is scoped to one active character, lease and permission", "[gardner.session]")
{
    LoadedCharacter player;
    auto& session = player.Session;

    SECTION("An observer never upgrades an earlier receipt")
    {
        player.Earn();
        session.Policy = BountySession::Mode::Allow;
        REQUIRE(player.Tick(2030).Outcome == Reason::Observed);
    }
    SECTION("Server permission is required before and after the kill")
    {
        session.Policy = BountySession::Mode::Allow;
        player.Write = false;
        player.Earn();
        player.Write = true;
        REQUIRE(player.Tick(2030).Outcome == Reason::Observed);
    }
    SECTION("The repeatable bounty cannot be forced even under incorrect local metadata")
    {
        session.Policy = BountySession::Mode::Allow;
        player.Rule = Bounty::BQ01;
        player.Earn();
        REQUIRE(player.Tick(2030).Outcome == Reason::Observed);
    }
    SECTION("Loading or stale movement invalidates a watch")
    {
        const auto start = player.Tick(20);
        player.View.Block = Reason::Loading;
        REQUIRE(player.Tick(30).Action == Task::Withdraw);
        player.View.Block = Reason::None;
        REQUIRE(player.Tick(40).Claim.Key != start.Claim.Key);
        REQUIRE(player.Tick(40 + kWatchMs).Action == Task::Withdraw);
    }
    SECTION("No claim starts from a corpse or an unresolved actor")
    {
        player.View.Local.Dead = true;
        REQUIRE(player.Tick(2).Action == Task::None);
        player.View.Local.Dead = false;
        player.View.Epoch = 0;
        REQUIRE(player.Tick(3).Action == Task::None);
        REQUIRE(player.KeyCounter == 10);
    }
    SECTION("Recovering cannot extend the original confirmation window")
    {
        session.Policy = BountySession::Mode::Allow;
        player.Earn();
        session.Disconnected(true);
        player.Membership = 0;
        REQUIRE(player.Tick(119999).Action == Task::Recover);
        session.Receive(120000, player.Event(Reply::Grant), 0);
        REQUIRE(player.Tick(120020).Action == Task::Decline);
    }
    SECTION("An unknown reply and stale heartbeat cannot alter delivery")
    {
        player.Earn();
        auto late = player.Event(Reply::Rejected, 0);
        late.Detail = Reason::NotAlive;
        session.Receive(45, late, player.Membership);
        late.Claim.Rule = static_cast<Bounty>(255);
        session.Receive(50, late, player.Membership);
        REQUIRE(session.Lookup(player.Rule)->Last == Reason::None);
        REQUIRE(player.Tick(2030).Outcome == Reason::Observed);
    }
}

TEST_CASE("Only candidates present at the strike can qualify at death, including in the same tick", "[gardner.proof]")
{
    BountyLedger book;
    bool changed{};
    auto first = MakeClaim(1);
    REQUIRE(book.Register(100, 1, 1, first, changed) == Reason::None);
    REQUIRE(book.Register(100, 2, 2, MakeClaim(2), changed) == Reason::None);
    REQUIRE(book.Register(100, 3, 3, MakeClaim(3), changed) == Reason::None);
    book.RecordImpact(150, 100, 7, [](const auto& watch) {
        return watch.Player == 2 ? Reason::TooFar : Reason::None;
    });
    REQUIRE(book.Register(150, 4, 4, MakeClaim(4), changed) == Reason::None);
    auto swap = MakeClaim(3);
    ++swap.Key.High;
    REQUIRE(book.Register(150, 3, 3, swap, changed) == Reason::None);
    REQUIRE(changed);
    REQUIRE(book.Register(150, 1, 1, first, changed) == Reason::None);
    REQUIRE_FALSE(changed);
    std::array<Reason, 5> reasons{};
    unsigned offered{};
    book.Resolve(150, 100, 7, 150, [](const auto&) { return Reason::None; },
                 [&](const auto& watch, uint64_t id, Reason why) {
                     reasons[watch.Player] = why;
                     if (id)
                         ++offered;
                 });
    REQUIRE(offered == 1);
    REQUIRE(book.Count(1, 151).Offered == 1);
    REQUIRE(reasons[2] == Reason::TooFar);
    REQUIRE(reasons[3] == Reason::NoImpact);
    REQUIRE(reasons[4] == Reason::NoImpact);
}

TEST_CASE("Nearby conversations expire and repeated scene audio is coalesced", "[scene]")
{
    const Conversation hold{7, 500};
    REQUIRE(hold.Active(7, 500));
    REQUIRE(hold.Active(7, 90499));
    REQUIRE_FALSE(hold.Active(7, 90500));
    REQUIRE_FALSE(hold.Active(7, 450));
    REQUIRE_FALSE(hold.Active(8, 501));
    REQUIRE_FALSE(Conversation{}.Active(0, 501));
    REQUIRE(InTalkingRange(6000, 1000, 1000, 768.f * 768.f));
    REQUIRE_FALSE(InTalkingRange(6001, 1000, 6000, 0.f));
    REQUIRE_FALSE(InTalkingRange(100, 101, 100, 0.f));
    REQUIRE_FALSE(InTalkingRange(100, 100, 100, 769.f * 769.f));
    REQUIRE_FALSE(InTalkingRange(100, 100, 100, std::numeric_limits<float>::quiet_NaN()));
    SceneLine line{};
    REQUIRE(line.Accept(GameId(0, 1), 3, 1, 1000));
    REQUIRE_FALSE(line.Accept(GameId(0, 1), 3, 2, 1001));
    REQUIRE(line.Accept(GameId(0, 1), 4, 2, 1001));
    REQUIRE(line.Accept(GameId(0, 1), 4, 1, 16001));
    REQUIRE(line.Accept({}, 0, 1, 16010));
    REQUIRE(line.Accept({}, 0, 2, 16011));
}

TEST_CASE("A scene is heard from the game that is ahead", "[scene]")
{
    const GameId scene(0, 401);
    SceneLine line{};
    // The first game says two sentences in phase 3 and one in phase 5. The second one is a few seconds behind.
    REQUIRE(line.Accept(scene, 3, 1, 1000));
    REQUIRE(line.Accept(scene, 3, 1, 3000));
    REQUIRE_FALSE(line.Accept(scene, 3, 2, 4000));
    REQUIRE(line.Accept(scene, 5, 1, 6000));
    REQUIRE_FALSE(line.Accept(scene, 3, 2, 7000));
    REQUIRE_FALSE(line.Accept(scene, 5, 2, 13000));
    // The first one stops there. The second one goes on, and the first one has nothing new to say if it follows.
    REQUIRE(line.Accept(scene, 6, 2, 16000));
    REQUIRE_FALSE(line.Accept(scene, 6, 1, 17000));
    // Another scene, or the same one again later
    REQUIRE(line.Accept(GameId(0, 402), 1, 1, 18000));
    REQUIRE(line.Accept(scene, 6, 2, 19000));
    REQUIRE_FALSE(line.Accept(scene, 1, 1, 33999));
    REQUIRE(line.Accept(scene, 1, 1, 34000));
}

TEST_CASE("A final observed death can precede an ownership release exactly once", "[encounter]")
{
    REQUIRE(ReportDepartingKill(true, 11, false, true));
    REQUIRE_FALSE(ReportDepartingKill(false, 11, false, true));
    REQUIRE_FALSE(ReportDepartingKill(true, 0, false, true));
    REQUIRE_FALSE(ReportDepartingKill(true, 11, true, true));
    REQUIRE_FALSE(ReportDepartingKill(true, 11, false, false));
}

TEST_CASE("First association never forces a placed NPC into another save's past", "[encounter]")
{
    for (bool alive : {false, true})
    {
        REQUIRE(FirstAssociation(false, false, !alive, !alive, true, alive ? 47.f : 0.f) == Encounter::Shared);
        REQUIRE(FirstAssociation(true, false, !alive, !alive, false, 0.f) == Encounter::Hidden);
        REQUIRE(FirstAssociation(false, true, !alive, !alive, false, 0.f) == Encounter::Hidden);
    }
    REQUIRE(FirstAssociation(false, false, true, false, true, 100.f) == Encounter::LocalDeath);
    REQUIRE(FirstAssociation(false, false, false, true, true, 0.f) == Encounter::EarlierDeath);
    REQUIRE(FirstAssociation(false, false, false, false, true, 0.f) == Encounter::Unresolved);
    REQUIRE(FirstAssociation(false, false, false, false, true, std::numeric_limits<float>::quiet_NaN()) == Encounter::Unresolved);
    REQUIRE(FirstAssociation(false, false, false, false, false, 0.f) == Encounter::Shared);
    REQUIRE_FALSE(MayApplyHealth(false, 0.f));
    REQUIRE_FALSE(MayApplyHealth(false, -37.f));
    REQUIRE(MayApplyHealth(false, 1.f));
    REQUIRE(MayApplyHealth(true, -37.f));
    REQUIRE_FALSE(ReplicaMayBeDeleted(0xff000012, 0));
    REQUIRE_FALSE(ReplicaMayBeDeleted(0xff000012, 0xff000011));
    REQUIRE_FALSE(ReplicaMayBeDeleted(0x14, 0x14));
    REQUIRE(ReplicaMayBeDeleted(0xff000012, 0xff000012));
}

TEST_CASE("Late entry accepts only confirmed current deaths of ordinary leveled actors", "[encounter]")
{
    REQUIRE(FirstAssociation(false, false, false, true, true, 0.f, true, true) == Encounter::Shared);
    REQUIRE(FirstAssociation(false, false, false, true, true, 0.f, false, true) == Encounter::EarlierDeath);
    REQUIRE(FirstAssociation(false, false, false, true, true, 0.f, true, false) == Encounter::EarlierDeath);
    REQUIRE(FirstAssociation(false, false, true, false, true, 0.f, true, true) == Encounter::LocalDeath);
    REQUIRE(FirstAssociation(false, false, false, true, true, 42.f, true, true) == Encounter::EarlierDeath);
    REQUIRE(FirstAssociation(false, false, false, true, false, 0.f, true, true) == Encounter::EarlierDeath);
    REQUIRE(FirstAssociation(false, false, false, true, true, std::numeric_limits<float>::quiet_NaN(), true, true) == Encounter::EarlierDeath);
    REQUIRE(FirstAssociation(true, false, false, true, true, 0.f, true, true) == Encounter::Hidden);
    REQUIRE(FirstAssociation(false, true, false, true, true, 0.f, true, true) == Encounter::Hidden);
}

TEST_CASE("Visibility loss is distinct from retirement and teleport names an exact binding", "[encounter]")
{
    NotifyRemoveCharacter remove;
    remove.ServerId = 0xf0000042;
    REQUIRE_FALSE(remove.Retired);
    RoundTrip<ServerMessageFactory>(remove);
    remove.Retired = true;
    RoundTrip<ServerMessageFactory>(remove);

    REQUIRE_FALSE(Rediscover(false, true, false, false));
    REQUIRE_FALSE(Rediscover(true, false, false, false));
    REQUIRE_FALSE(Rediscover(true, true, true, false));
    REQUIRE_FALSE(Rediscover(true, true, false, true));
    REQUIRE(Rediscover(true, true, false, false));

    NotifyActorTeleport tp;
    tp.ServerId = remove.ServerId;
    tp.OwnershipEpoch = 256;
    tp.FormId = GameId(1, 96000);
    tp.CellId = GameId(0, 950);
    tp.Position = glm::vec3(-78.f, 128.f, 1.f);
    RoundTrip<ServerMessageFactory>(tp);
}

TEST_CASE("Old character events cannot cross a reconnect or save boundary", "[save]")
{
    SessionBoundary lifetime;
    const auto startup = lifetime.Capture();
    REQUIRE(lifetime.Current(startup));
    lifetime.SignalLoad();
    REQUIRE_FALSE(lifetime.Current(startup));
    const auto local = lifetime.Capture();
    lifetime.ChangeLink();
    REQUIRE_FALSE(lifetime.Current(local));
    const auto assigned = lifetime.Capture();
    REQUIRE(lifetime.Current(assigned)); // Same save and ordinary cell travel.
    lifetime.ChangeLink();
    lifetime.ChangeLink();
    const auto reconnect = lifetime.Capture();
    REQUIRE(reconnect.Load == assigned.Load);
    REQUIRE_FALSE(lifetime.Current(assigned));
    lifetime.SignalLoad();
    lifetime.SignalLoad();
    REQUIRE_FALSE(lifetime.Current(reconnect));
    REQUIRE(lifetime.Load() == reconnect.Load + 2);
    REQUIRE_FALSE(SessionBoundary::MayRestore(false, true, false));
    REQUIRE_FALSE(SessionBoundary::MayRestore(true, false, false));
    REQUIRE_FALSE(SessionBoundary::MayRestore(true, true, true));
    REQUIRE(SessionBoundary::MayRestore(true, true, false));
}

TEST_CASE("Bleedout, recoveries and personal penalties are single-use", "[respawn]")
{
    using Step = RespawnCycle::Step;
    RespawnCycle actor;
    REQUIRE(actor.Advance(false, true) == Step::Idle);
    REQUIRE(actor.Advance(true, true) == Step::Begin);
    REQUIRE(actor.Waiting());
    REQUIRE(actor.Advance(true, false) == Step::Idle);
    REQUIRE(actor.Advance(false, true) == Step::Interrupted);
    REQUIRE(actor.Sequence() == 0);
    REQUIRE(actor.Advance(true, false) == Step::Begin);
    REQUIRE(actor.Advance(true, true) == Step::Respawn);
    REQUIRE_FALSE(actor.Waiting());
    int repeats{};
    for (int i = 0; i != 10000; ++i)
        repeats += actor.Advance(true, true) != Step::Idle;
    REQUIRE(repeats == 0);
    REQUIRE(actor.Sequence() == 1);
    REQUIRE(actor.Advance(false, true) == Step::Recovered);
    REQUIRE(actor.Advance(false, true) == Step::Idle);
    REQUIRE(actor.Advance(true, false) == Step::Begin);
    REQUIRE(actor.Advance(true, true) == Step::Respawn);
    REQUIRE(actor.Sequence() == 2);

    RespawnObserver observer;
    REQUIRE_FALSE(observer.Accept(0));
    REQUIRE(observer.Accept(1));
    REQUIRE_FALSE(observer.Accept(1));
    REQUIRE(observer.Accept(3));
    REQUIRE_FALSE(observer.Accept(2));

    REQUIRE(GoldRate(0.f) == 0);
    REQUIRE(GoldRate(-0.01f) == 0);
    REQUIRE(GoldRate(1.1f) == 0);
    REQUIRE(GoldRate(std::numeric_limits<float>::quiet_NaN()) == 0);
    REQUIRE(GoldRate(std::numeric_limits<float>::infinity()) == 0);
    REQUIRE(GoldRate(0.05f) == 50000);
    REQUIRE(GoldLoss(19, GoldRate(0.05f)) == 0);
    REQUIRE(GoldLoss(1000, GoldRate(0.05f)) == 50);
    REQUIRE(GoldLoss(999, GoldRate(0.05f)) == 49);
    REQUIRE(GoldLoss(1000, kLossScale + 1) == 0);
    REQUIRE(GoldLoss(-500, kLossScale) == 0);
    REQUIRE(GoldLoss(std::numeric_limits<int32_t>::max(), kLossScale) == std::numeric_limits<int32_t>::max());

    PlayerRespawnRequest req;
    req.Sequence = 0x104000002ull;
    RoundTrip<ClientMessageFactory>(req);
    NotifySettingsChange msg;
    REQUIRE_FALSE(msg.Settings.PayAllFinesOnDeath);
    REQUIRE(msg.Settings.GoldLossRate == 0);
    msg.Settings.GoldLossRate = GoldRate(0.05f);
    msg.Settings.PayAllFinesOnDeath = true;
    RoundTrip<ServerMessageFactory>(msg);
}
