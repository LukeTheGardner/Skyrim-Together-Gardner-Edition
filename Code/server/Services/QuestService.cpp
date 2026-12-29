#include <GameServer.h>
#include <Components.h>
#include <Services/QuestService.h>
#include <Events/UpdateEvent.h>
#include <Messages/RequestQuestUpdate.h>
#include <Messages/RequestBounty.h>
#include <Messages/NotifyBounty.h>
#include <Messages/RequestQuestStep.h>
#include <Messages/NotifyQuestStep.h>
#include <Messages/RequestEarlierSteps.h>
#include <Messages/RequestBossWound.h>
#include <Messages/NotifyBossWound.h>

using namespace Gardner;

namespace
{
void SendResult(Player* apPlayer, Reply aAction, const Attempt& acClaim, uint64_t aId, Reason aDetail = Reason::None) noexcept
{
    if (!apPlayer)
        return;
    NotifyBounty result;
    result.Action = aAction;
    result.Claim = acClaim;
    result.Receipt = aId;
    result.Detail = aDetail;
    apPlayer->Send(result);
}

Location Position(World& aWorld, entt::entity aEntity) noexcept
{
    if (!aWorld.valid(aEntity) || !aWorld.all_of<CellIdComponent, MovementComponent>(aEntity))
        return {};
    const auto& cell = aWorld.get<CellIdComponent>(aEntity);
    const auto& move = aWorld.get<MovementComponent>(aEntity);
    return {cell.Cell, cell.WorldSpaceId, move.Position.x, move.Position.y, move.Position.z, move.ReceivedAt};
}

// Whether two places are the same building or cave, or pieces of land beside each other
bool Beside(const CellIdComponent& acA, const CellIdComponent& acB) noexcept
{
    if (!acA || !acB || acA.WorldSpaceId != acB.WorldSpaceId)
        return false;
    if (acA.IsInInteriorCell())
        return acA.Cell == acB.Cell;
    return std::abs(acA.CenterCoords.X - acB.CenterCoords.X) <= 1 && std::abs(acA.CenterCoords.Y - acB.CenterCoords.Y) <= 1;
}

// Whether two players are in the same building or cave, or outside within reach of each other. The door that
// somebody went through last is certain, while the last pose can still be one from before it. A pose may also be old
// because a menu has stopped the game.
constexpr float kEarshot = 4096.f, kVillage = 8192.f;
bool Together(World& aWorld, const Player* apA, const Player* apB, const float aReach) noexcept
{
    if (!apA->GetCharacter() || !apB->GetCharacter())
        return false;
    const auto &here = apA->GetCellComponent(), &there = apB->GetCellComponent();
    if (!here || !there || here.WorldSpaceId != there.WorldSpaceId || here.IsInInteriorCell())
        return Beside(here, there);
    const auto a = Position(aWorld, *apA->GetCharacter()), b = Position(aWorld, *apB->GetCharacter());
    const auto fits = [](const Location& acPose, const CellIdComponent& acCell)
    {
        return acPose.World == acCell.WorldSpaceId &&
               GridCellCoords::IsCellInGridCell(GridCellCoords::CalculateGridCellCoords(acPose.X, acPose.Y), acCell.CenterCoords, false);
    };
    if (!fits(a, here) || !fits(b, there))
        return Beside(here, there);
    const float x = a.X - b.X, y = a.Y - b.Y, z = a.Z - b.Z;
    return x * x + y * y + z * z <= aReach * aReach;
}

Reason CheckPlayer(World& aWorld, Player* apPlayer, uint64_t aMembership, entt::entity aTarget, uint64_t aNow) noexcept
{
    if (!apPlayer || !aMembership || apPlayer->GetParty().MembershipId != aMembership ||
        !aWorld.GetPartyService().GetPlayerParty(apPlayer))
        return Reason::NoParty;

    const auto character = apPlayer->GetCharacter();
    if (!character || !aWorld.valid(*character) || !aWorld.all_of<CharacterComponent, OwnerComponent>(*character))
        return Reason::NoCharacter;
    const auto& actor = aWorld.get<CharacterComponent>(*character);
    if (!actor.IsPlayer() || static_cast<uint32_t>(actor.PlayerId) != apPlayer->GetId() || actor.IsDead() ||
        aWorld.get<OwnerComponent>(*character).GetOwner() != apPlayer)
        return Reason::NoCharacter;

    const auto where = Position(aWorld, *character);
    const auto& declared = apPlayer->GetCellComponent();
    if (!declared || where.Cell != declared.Cell || where.World != declared.WorldSpaceId)
        return Reason::WrongCell;
    return InRange(where, Position(aWorld, aTarget), aNow);
}
}

QuestService::QuestService(World& aWorld, entt::dispatcher& aDispatcher)
    : m_world(aWorld)
    , m_legacyConnection(aDispatcher.sink<PacketEvent<RequestQuestUpdate>>().connect<&QuestService::OnLegacyUpdate>(this))
    , m_bountyConnection(aDispatcher.sink<PacketEvent<RequestBounty>>().connect<&QuestService::OnBounty>(this))
    , m_stepConnection(aDispatcher.sink<PacketEvent<RequestQuestStep>>().connect<&QuestService::OnQuestStep>(this))
    , m_earlierConnection(aDispatcher.sink<PacketEvent<RequestEarlierSteps>>().connect<&QuestService::OnEarlierSteps>(this))
    , m_woundConnection(aDispatcher.sink<PacketEvent<RequestBossWound>>().connect<&QuestService::OnBossWound>(this))
    , m_updateConnection(aDispatcher.sink<UpdateEvent>().connect<&QuestService::OnUpdate>(this))
{
}

void QuestService::OnLegacyUpdate(const PacketEvent<RequestQuestUpdate>&) noexcept
{
    if (!m_reportedLegacyUpdate)
    {
        m_reportedLegacyUpdate = true;
        spdlog::warn("Dropped a legacy quest update. The server does not distribute character journals.");
    }
}

void QuestService::OnQuestStep(const PacketEvent<RequestQuestStep>& acEvent) noexcept
{
    const auto& step = acEvent.Packet.Step;
    auto* pParty = m_world.GetPartyService().GetPlayerParty(acEvent.pPlayer);
    if (!pParty || !GameServer::Get()->SharesPartyQuests() || !step.Valid())
        return;

    // Two members with the same name can't be told apart later.
    const bool unique = std::ranges::count_if(pParty->Members, [&](const Player* apMember) { return apMember->GetUsername() == acEvent.pPlayer->GetUsername(); }) == 1;
    if (unique)
        pParty->Told.Add(acEvent.pPlayer->GetUsername().c_str(), step);
    NotifyQuestStep notify;
    notify.PlayerId = acEvent.pPlayer->GetId();
    notify.Step = step;
    uint32_t there = 0;
    // Some talks end with a journey, and a game that loads can't tell of anything. Whoever has stayed behind has heard them too.
    // Their own game still asks whether the person who spoke is there.
    const auto stayed = [&](const Player* apMember)
    { return step.Late && apMember->GetCharacter() && Beside(acEvent.pPlayer->GetLeftCell(), apMember->GetCellComponent()); };
    for (auto* pMember : pParty->Members)
    {
        if (pMember == acEvent.pPlayer)
            continue;
        notify.Far = !Together(m_world, acEvent.pPlayer, pMember, kVillage) && !stayed(pMember);
        pMember->Send(notify);
        there += !notify.Far;
    }
    spdlog::debug("Quest {:X} of player {:X} went on by {} stages, {} others were there", step.Quest.LogFormat(), acEvent.pPlayer->GetId(),
                  step.Since.size(), there);
}

// Somebody has just decided that the steps of others count for them from any distance, or they are back. Their own game asks
// for each of them whether it fits.
void QuestService::OnEarlierSteps(const PacketEvent<RequestEarlierSteps>& acEvent) noexcept
{
    const auto* pParty = m_world.GetPartyService().GetPlayerParty(acEvent.pPlayer);
    if (!pParty || !GameServer::Get()->SharesPartyQuests())
        return;
    NotifyQuestStep notify;
    notify.Far = notify.Again = true;
    for (size_t i = 0; i < pParty->Told.Entries.size(); ++i)
    {
        const auto& entry = pParty->Told.Entries[i];
        const auto teller = std::find_if(pParty->Members.begin(), pParty->Members.end(), [&](const Player* apMember)
        { return apMember != acEvent.pPlayer && entry.Name == apMember->GetUsername().c_str(); });
        if (teller == pParty->Members.end() || entry.Name == acEvent.pPlayer->GetUsername().c_str())
            continue;
        notify.PlayerId = (*teller)->GetId();
        notify.Old = pParty->Told.HasLater(i);
        notify.Step = entry.What;
        acEvent.pPlayer->Send(notify);
    }
}

// Each member fights a boss of their own. The others hear what theirs has lost.
void QuestService::OnBossWound(const PacketEvent<RequestBossWound>& acEvent) noexcept
{
    const auto* pParty = m_world.GetPartyService().GetPlayerParty(acEvent.pPlayer);
    if (!pParty || !acEvent.Packet.Wound.Valid())
        return;
    NotifyBossWound notify;
    notify.Wound = acEvent.Packet.Wound;
    for (auto* pMember : pParty->Members)
        if (pMember != acEvent.pPlayer && Together(m_world, acEvent.pPlayer, pMember, kEarshot))
            pMember->Send(notify);
}

Reason QuestService::Validate(Player* apPlayer, const Attempt& acClaim, bool aDead, uint64_t aNow) noexcept
{
    if (!acClaim.Valid())
        return Reason::Unreviewed;
    const auto& mods = m_world.ctx().at<ModsComponent>().GetStandardMods();
    const auto skyrim = mods.find("Skyrim.esm");
    if (skyrim == mods.end() || skyrim->second.id != acClaim.Target.ModId)
        return Reason::Unreviewed;

    const auto target = static_cast<entt::entity>(acClaim.Actor);
    if (!m_world.valid(target) || !m_world.all_of<FormIdComponent, CharacterComponent, OwnerComponent, ActorValuesComponent>(target) ||
        !m_world.Shares(apPlayer, target))
        return Reason::NoTarget;
    const auto& actor = m_world.get<CharacterComponent>(target);
    const auto& owner = m_world.get<OwnerComponent>(target);
    if (actor.IsPlayer() || actor.IsMount() || actor.IsPlayerSummon() || !owner.GetOwner() ||
        m_world.get<FormIdComponent>(target).Id != acClaim.Target || owner.OwnershipEpoch != acClaim.Epoch)
        return Reason::Mismatch;
    if (actor.IsDead() != aDead)
        return Reason::NotAlive;

    return CheckPlayer(m_world, apPlayer, acClaim.Membership, target, aNow);
}

void QuestService::Depart(Player* apPlayer, bool aDisconnected) noexcept
{
    if (apPlayer)
        m_ledger.Depart(apPlayer->GetId(), aDisconnected && GameServer::Get()->AllowsBountyRecovery());
}

BountyLedger::Counts QuestService::GetCounts(uint32_t aPlayer) const noexcept
{
    return m_ledger.Count(aPlayer, GameServer::Get()->GetTick());
}

void QuestService::OnBounty(const PacketEvent<RequestBounty>& acEvent) noexcept
{
    auto* pServer = GameServer::Get();
    Player* pPlayer = acEvent.pPlayer;
    const auto& request = acEvent.Packet;
    const auto& claim = request.Claim;
    const uint32_t player = pPlayer->GetId();
    const uint64_t now = pServer->GetTick();

    if (!pPlayer->AcceptBountySequence(request.Sequence))
        return;
    auto reject = [&](Reason aWhy)
    {
        SendResult(pPlayer, Reply::Rejected, claim, request.Receipt, aWhy);
    };

    if (!pServer->AllowsBounties())
        return reject(Reason::Disabled);
    if (!claim.Valid())
        return reject(Reason::Unreviewed);

    switch (request.Action)
    {
    case Intent::Watch:
    {
        if (request.Receipt)
            return reject(Reason::Mismatch);
        const Reason result = Validate(pPlayer, claim, false, now);
        if (result != Reason::None)
        {
            m_ledger.Withdraw(player, claim);
            return reject(result);
        }
        bool changed = false;
        const Reason registered = m_ledger.Register(now, player, World::ToInteger(*pPlayer->GetCharacter()), claim, changed);
        if (registered != Reason::None)
            return reject(registered);
        if (changed)
            SendResult(pPlayer, Reply::Watching, claim, 0);
        break;
    }
    case Intent::Withdraw:
        m_ledger.Withdraw(player, claim);
        break;
    case Intent::Witness:
    {
        const Reason result = Validate(pPlayer, claim, true, now);
        if (result != Reason::None)
            return reject(result);
        if (m_ledger.Confirm(now, player, World::ToInteger(*pPlayer->GetCharacter()), pPlayer->GetParty().MembershipId,
                             claim, request.Receipt))
            SendResult(pPlayer, Reply::Grant, claim, request.Receipt);
        else
            reject(Reason::NotEarned);
        break;
    }
    case Intent::Recover:
        if (!pServer->AllowsBountyRecovery())
            return reject(Reason::Disabled);
        if (!pPlayer->GetCharacter() || !m_world.valid(*pPlayer->GetCharacter()))
            return reject(Reason::NotReady);
        if (m_ledger.Recover(now, player, claim, request.Receipt))
            SendResult(pPlayer, Reply::Grant, claim, request.Receipt);
        else
            reject(Reason::NotEarned);
        break;
    case Intent::Acknowledge:
    case Intent::Decline:
    {
        const Reason outcome = request.Action == Intent::Decline ? Reason::Declined : request.Detail;
        if (outcome != Reason::Natural && outcome != Reason::Observed && outcome != Reason::Applied &&
            outcome != Reason::Unconfirmed && outcome != Reason::Declined)
            return reject(Reason::Mismatch);
        if (m_ledger.Finish(now, player, claim, request.Receipt, outcome))
            SendResult(pPlayer, Reply::Settled, claim, request.Receipt, outcome);
        break;
    }
    default: reject(Reason::Unreviewed); break;
    }
}

Reason QuestService::CheckEncounter(const BountyLedger::Watch& acWatch, const Impact& acImpact,
                                    bool aDead, uint64_t aNow) noexcept
{
    const auto target = static_cast<entt::entity>(acWatch.Claim.Actor);
    auto& players = m_world.GetPlayerManager();
    Player* pStriker = players.GetById(acImpact.Player);
    Player* pRecipient = players.GetById(acWatch.Player);
    if (!pStriker || !pRecipient || acImpact.Epoch != acWatch.Claim.Epoch ||
        CheckPlayer(m_world, pStriker, acImpact.Membership, target, aNow) != Reason::None)
        return Reason::NoImpact;

    auto* pParty = m_world.GetPartyService().GetPlayerParty(pStriker);
    if (!pParty || pParty->Members.size() < 2 || pParty != m_world.GetPartyService().GetPlayerParty(pRecipient))
        return Reason::NoParty;
    if (!pRecipient->GetCharacter() || World::ToInteger(*pRecipient->GetCharacter()) != acWatch.Character)
        return Reason::NoCharacter;
    return Validate(pRecipient, acWatch.Claim, aDead, aNow);
}

void QuestService::OnImpact(uint32_t aActor, const Impact& acImpact) noexcept
{
    if (GameServer::Get()->AllowsBounties())
    {
        m_ledger.RecordImpact(acImpact.Tick, aActor, acImpact.Epoch, [&](const BountyLedger::Watch& acWatch)
        {
            return CheckEncounter(acWatch, acImpact, false, acImpact.Tick);
        });
    }
}

void QuestService::OnDeath(uint32_t aActor, uint32_t aEpoch) noexcept
{
    if (!GameServer::Get()->AllowsBounties())
        return;
    const uint64_t now = GameServer::Get()->GetTick();
    const auto target = static_cast<entt::entity>(aActor);
    const auto* pValues = m_world.try_get<ActorValuesComponent>(target);
    if (!pValues)
        return;
    const Impact impact = pValues->LastImpact;
    auto& players = m_world.GetPlayerManager();

    m_ledger.Resolve(now, aActor, aEpoch, impact.Tick, [&](const BountyLedger::Watch& acWatch)
    {
        return CheckEncounter(acWatch, impact, true, now);
    }, [&](const BountyLedger::Watch& acWatch, uint64_t aId, Reason aWhy)
    {
        SendResult(players.GetById(acWatch.Player), aId ? Reply::Offer : Reply::Rejected, acWatch.Claim, aId, aWhy);
    });
}

void QuestService::OnUpdate(const UpdateEvent&) noexcept
{
    auto* pServer = GameServer::Get();
    const uint64_t now = pServer->GetTick();
    if (!pServer->AllowsBounties() || now < m_nextUpdate)
        return;
    m_nextUpdate = now + 250;
    m_ledger.Tick(now, [&](const BountyLedger::Receipt& acReceipt)
    {
        const Reply action = acReceipt.State == BountyLedger::Phase::Earned ? Reply::Grant : Reply::Offer;
        SendResult(m_world.GetPlayerManager().GetById(acReceipt.Player), action, acReceipt.Claim, acReceipt.Id);
    });
}
