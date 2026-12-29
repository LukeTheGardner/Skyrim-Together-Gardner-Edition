#include <TiltedOnlinePCH.h>

#include <Services/DiscoveryService.h>
#include <Services/ObjectService.h>
#include <Services/PapyrusService.h>
#include <Services/PartyService.h>
#include <Services/PassageService.h>
#include <Services/TransportService.h>

#include <Events/ActivateEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/ActivateRequest.h>
#include <Messages/NotifyActivate.h>

#include <Games/References.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESQuest.h>
#include <Forms/TESWorldSpace.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <Components.h>
#include <World.h>

namespace
{
bool InGame() noexcept
{
    const auto* pPlayer = PlayerCharacter::Get();
    auto* pUI = UI::Get();
    return pPlayer && pPlayer->parentCell && !pPlayer->IsStillLoading() && pUI && !pUI->GetMenuOpen(BSFixedString("Loading Menu")) &&
           !pUI->GetMenuOpen(BSFixedString("Main Menu"));
}

// It is here and can move. A quest that has given it a role decides about it alone. Only a door that takes a claw is there for
// its own quest in any case, and moves that quest on by itself, for whoever comes with the claw.
TESObjectREFR* FindThing(uint32_t aId) noexcept
{
    const auto* pPassage = Gardner::FindPassage(aId);
    auto* pThing = Cast<TESObjectREFR>(TESForm::GetById(aId));
    const bool ready = pThing && pThing->baseForm && !pThing->IsDisabled() && !pThing->IsDeleted() && !pThing->IsStillLoading() && pThing->GetNiNode();
    const bool held = ready && !(pPassage && pPassage->Keyhole()) &&
                      (pThing->extraData.HasQuestObjectAlias() || pThing->extraData.Contains(ExtraDataType::AliasInstanceArray));
    return ready && !held ? pThing : nullptr;
}

uint8_t StateOf(TESObjectREFR* apThing, uint8_t aScript, const char** apWhyNot = nullptr) noexcept
{
    if (aScript)
        return ObjectService::LookAtGate(apThing, aScript, apWhyNot);
    const auto state = apThing->GetOpenState();
    return state == TESObjectREFR::kOpen || state == TESObjectREFR::kOpening ? Gardner::OpenWay : state ? Gardner::ClosedDoor : 0;
}

uint32_t CellOf(const TESObjectREFR* apThing) noexcept
{
    const auto* pCell = apThing ? apThing->GetParentCellEx() : nullptr;
    return pCell ? pCell->formID : 0;
}

// The claw stands for the step of a quest. Whoever is past that step can't get a claw any more and has nothing left to earn at this
// door. A door without a quest is only a riddle, and the party has solved it.
bool NeedsNoClaw(const Gardner::ClawDoor& acDoor) noexcept
{
    if (!acDoor.Quest)
        return true;
    auto* pQuest = Cast<TESQuest>(TESForm::GetById(acDoor.Quest));
    return pQuest && ((pQuest->flags & TESQuest::Completed) || pQuest->currentStage >= acDoor.Stage || pQuest->IsStageDone(acDoor.Stage));
}

// The function that the scripts of the game call for this. It may let go of the name itself, so nobody does that here.
bool Play(TESObjectREFR* apThing, const char* acpAnimation) noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(bool, ObjectReference, PlayAnimation, BSFixedString*);

    alignas(BSFixedString) std::byte place[sizeof(BSFixedString)];
    return s_pPlayAnimation(apThing, new (place) BSFixedString(acpAnimation));
}
}

PassageService::PassageService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&PassageService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&PassageService::OnDisconnected>(this);
    m_activateConnection = aDispatcher.sink<ActivateEvent>().connect<&PassageService::OnActivate>(this);
    m_notifyConnection = aDispatcher.sink<NotifyActivate>().connect<&PassageService::OnActivateNotify>(this);
}

void PassageService::Forget() noexcept
{
    m_ways.Reset();
    m_questions.Reset();
    m_tellAt = 0;
    m_told.clear();
    m_moved.clear();
    m_silent.clear();
}

bool PassageService::Ready() const noexcept
{
    // A mod can give a gate another script.
    return m_transport.IsOnline() && m_world.GetPartyService().IsInParty() && DiscoveryService::UsesDefaultModlist();
}

void PassageService::OnUpdate(const UpdateEvent&) noexcept
{
    // The time of a pause doesn't count.
    const auto time = m_world.GetTick();
    const auto last = std::exchange(m_tick, time);
    if (ObjectService::StandsStill())
        return;
    m_now += time > last ? std::min<uint64_t>(time - last, 1'000) : 0;
    const auto now = m_now;
    if (now < m_nextLook)
        return;
    m_nextLook = now + 250;

    if (!Ready() || !InGame())
        return;
    // Another save has other gates, and another party has opened others.
    const auto membership = m_world.GetPartyService().GetMembershipId();
    if (!Gardner::g_boundary.Current(m_session) || membership != m_membership)
    {
        Forget();
        m_session = Gardner::g_boundary.Capture();
        m_membership = membership;
    }
    // The server only listens to somebody whom it knows to be there, and the news of that is just on its way.
    if (const uint32_t cell = PlayerCharacter::Get()->parentCell->formID; cell != std::exchange(m_cell, cell))
    {
        m_cameAt = now;
        // Friends can have opened more while this player was behind a door, however short that was. Outdoors the land around
        // stays as it is from one cell to the next, also a gate that this player has shut again.
        const auto* pLand = PlayerCharacter::Get()->GetWorldSpace();
        const uint32_t land = pLand ? pLand->formID : 0;
        if (land != std::exchange(m_land, land) || !land)
            m_questions.Reset();
    }
    if (now - m_cameAt >= 2'000)
        Look(now);
}

void PassageService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    Forget();
    m_nextLook = 0;
    m_cell = m_land = 0;
}

std::optional<uint32_t> PassageService::OwnId() const noexcept
{
    const auto view = m_world.view<FormIdComponent>();
    const auto own = std::find_if(view.begin(), view.end(), [view](entt::entity entity) { return view.get<FormIdComponent>(entity).Id == 0x14; });
    return own != view.end() ? Utils::GetServerId(*own) : std::nullopt;
}

bool PassageService::Tell(TESObjectREFR* apThing, uint8_t aSign) noexcept
{
    const auto server = OwnId();
    const auto* pCell = apThing->GetParentCellEx();
    ActivateRequest request;
    if (!server || !pCell || !m_world.GetModSystem().GetServerModId(apThing->formID, request.Id) ||
        !m_world.GetModSystem().GetServerModId(pCell->formID, request.CellId))
        return false;
    request.ActivatorId = *server;
    request.PreActivationOpenState = aSign;
    if (!m_transport.Send(request))
        return false;
    if (aSign != Gardner::WayAsk)
        spdlog::info("Told the party that {:X} is at {:X}", apThing->formID, aSign);
    return true;
}

// The server passes nothing on for somebody whom it doesn't know to be there. Once it has answered a question about the place, it
// does. Before that nothing is told, and nothing opens either, as the answer can say more.
bool PassageService::Reaches(uint32_t aCell, uint64_t aNow) const noexcept
{
    return m_questions.Answered(aCell) && aNow >= m_tellAt;
}

void PassageService::Look(uint64_t aNow) noexcept
{
    for (const auto& picture : Gardner::Pictures)
        LookAt(picture, aNow);
    std::set<uint32_t> cells;
    uint32_t last = 0;
    for (const auto& passage : Gardner::Passages())
        if (std::exchange(last, passage.Thing) != passage.Thing)
            LookAt(passage, aNow, cells);
    // Outdoors a cell goes and comes back without a door. The next visit asks again.
    m_questions.Keep([&cells](uint32_t aCell) { return cells.contains(aCell); });
}

// The place behind a door that this player has just gone through stays loaded for a while. The server does not answer for it.
TESObjectREFR* PassageService::FindHere(uint32_t aId) const noexcept
{
    auto* pThing = FindThing(aId);
    return pThing && (m_land || CellOf(pThing) == m_cell) ? pThing : nullptr;
}

// Everything here rests on what the scripts say. If one says nothing for ten seconds, nobody can share that thing, and the log
// has to name the reason.
uint8_t PassageService::Read(TESObjectREFR* apThing, uint8_t aScript, uint64_t aNow) noexcept
{
    const char* pWhyNot = "it has no open state";
    const uint8_t state = StateOf(apThing, aScript, &pWhyNot);
    if (state)
        return state;
    auto& since = m_silent.try_emplace(apThing->formID, aNow).first->second;
    if (since && aNow - since >= 10'000)
    {
        spdlog::warn("{:X} does not say where it stands, {}. It can't be shared with the party", apThing->formID, pWhyNot);
        since = 0;
    }
    return 0;
}

void PassageService::LookAt(const Gardner::Passage& acPassage, uint64_t aNow, std::set<uint32_t>& aCells) noexcept
{
    auto* pThing = FindHere(acPassage.Thing);
    const uint8_t state = pThing ? Read(pThing, acPassage.Gate, aNow) : 0;
    const uint32_t cell = state ? CellOf(pThing) : 0;
    if (!cell)
        return;
    aCells.insert(cell);
    if (m_questions.IsNew(cell))
        m_moved.clear(), m_ways.Drop([cell](uint32_t aThing) { return CellOf(Cast<TESObjectREFR>(TESForm::GetById(aThing))) == cell; }, m_cameAt);
    if (m_questions.Due(cell, acPassage.Thing, aNow))
    {
        if (Tell(pThing, Gardner::WayAsk))
            spdlog::info("Asking the party what is open in {:X}, {:X} stands at {} here", cell, acPassage.Thing, state);
        else
            m_questions.Unsent(cell);
    }
    // What happens before the answer is there is seen all the same, or nobody would ever hear of blades that are stopped then.
    const bool reaches = Reaches(cell, aNow);
    if (const auto sign = m_ways.See(acPassage, state, aNow); sign && !(reaches && Tell(pThing, *sign)))
    {
        m_ways.Unsaid(acPassage, aNow);
        if (reaches)
            m_tellAt = aNow + 2'000;
    }
    if (!reaches)
        return;
    if (!m_ways.Wants(acPassage.Thing))
        return;
    if (acPassage.Keyhole() && state != Gardner::OpenWay)
    {
        // With a claw its script does everything, as if this player had put the claw in alone.
        const auto* pDoor = Gardner::FindClawDoor(acPassage.Thing);
        auto* pClaw = TESForm::GetById(acPassage.Opener);
        const bool claw = pClaw && PlayerCharacter::Get()->GetItemCountInInventory(pClaw) > 0;
        if (!claw && !(pDoor && NeedsNoClaw(*pDoor)))
        {
            if (m_told.insert(acPassage.Thing).second)
                Utils::ShowHudMessage("Your friend has opened the claw door. Here it opens as soon as you carry the claw as well.");
            return;
        }
        if (!RingsFit(acPassage.Thing, aNow))
            return;
        if (!claw)
        {
            Unlock(acPassage, *pDoor, state, aNow);
            return;
        }
    }

    // A gate can have more than one lever. Not every one of them is always there.
    TESObjectREFR* pOpener = nullptr;
    if (acPassage.Keyhole())
        pOpener = PlayerCharacter::Get();
    else if (!acPassage.Pulled)
        pOpener = Cast<TESObjectREFR>(TESForm::GetById(acPassage.Opener));
    else
        for (const auto* pLever = &acPassage; !pOpener && pLever != Gardner::Passages().data() + Gardner::Passages().size() && pLever->Thing == acPassage.Thing; ++pLever)
        {
            pOpener = FindThing(pLever->Opener);
            if (pOpener && state != Gardner::OpenWay && !Gardner::MovesTogether(ObjectService::Look(pOpener)))
                pOpener = nullptr;
        }
    if (!pOpener)
    {
        if (state != Gardner::OpenWay && m_told.insert(acPassage.Thing).second)
            spdlog::info("The party has opened {:X}, but {:X} can't open it here yet", acPassage.Thing, acPassage.Opener);
        return;
    }

    const auto step = m_ways.Next(acPassage, state, aNow);
    if (step == Gardner::WayKeeper::Step::Wait)
        return;
    const bool act = step == Gardner::WayKeeper::Step::Act;
    spdlog::info("The party has opened {:X}, {} it here with {:X}", acPassage.Thing, act ? "opening" : "could not open", pOpener->formID);
    if (!act)
        return;
    // These are the parameters of the papyrus Activate fn. A gate hears of its lever or of the puzzle as it always does.
    if (acPassage.Pulled)
        pOpener->Activate(pOpener, 0, nullptr, 1, 0);
    else
        pThing->Activate(pOpener, 0, nullptr, 1, 0);
}

void PassageService::LookAt(const Gardner::Picture& acPicture, uint64_t aNow) noexcept
{
    auto* pThing = FindHere(acPicture.Thing);
    const uint8_t state = pThing ? Read(pThing, acPicture.Gate, aNow) : 0;
    if (!state)
        return;
    auto* pWay = FindThing(acPicture.Way);
    const auto* pPassage = Gardner::FindPassage(acPicture.Way);
    // As long as nobody can be told, its gate says nothing either.
    const bool reaches = Reaches(CellOf(pThing), aNow);
    const uint8_t way = pWay && pPassage && reaches ? StateOf(pWay, pPassage->Gate) : 0;
    if (const auto sign = m_ways.See(acPicture, state, way, aNow); sign && !Tell(pThing, *sign))
    {
        m_ways.Unsaid(acPicture);
        m_tellAt = aNow + 2'000;
    }
    if (!way && reaches && m_ways.Wants(acPicture.Thing) && m_told.insert(acPicture.Thing).second)
        spdlog::info("The party has turned {:X}, but {:X} does not say here whether it is open. Nothing turns before that", acPicture.Thing, acPicture.Way);
    const auto step = m_ways.Next(acPicture, way, aNow);
    if (step == Gardner::WayKeeper::Step::Wait)
        return;
    const bool act = step == Gardner::WayKeeper::Step::Act;
    spdlog::info("{} {:X} as the party did", act ? "Turning" : "Could not turn", acPicture.Thing);
    if (!act)
        return;
    m_ways.Turn(acPicture, aNow, true);
    pThing->Activate(PlayerCharacter::Get(), 0, nullptr, 1, 0); // a ring only listens to a player
}

// A door with rings only opens once they show what they shall. They turn there by themselves.
bool PassageService::RingsFit(uint32_t aKeyhole, uint64_t aNow) noexcept
{
    bool ready = true;
    for (const auto& ring : Gardner::Pictures)
    {
        if (ring.Way != aKeyhole)
            continue;
        auto* pRing = FindThing(ring.Thing);
        const bool right = pRing && StateOf(pRing, ring.Gate) == Gardner::OpenWay;
        if (!right && !m_ways.Wants(ring.Thing))
            m_ways.Hear(ring.Thing, Gardner::Turned, aNow);
        ready &= right && !m_ways.Turns(ring, aNow);
    }
    return ready;
}

// The same movements that the script of the door makes. The script itself hears nothing, so no quest does either.
void PassageService::Unlock(const Gardner::Passage& acPassage, const Gardner::ClawDoor& acDoor, const uint8_t aState, const uint64_t aNow) noexcept
{
    std::vector<TESObjectREFR*> leaves{FindThing(acDoor.Base), FindThing(acDoor.Keyhole)};
    for (const auto& ring : Gardner::Pictures)
        if (ring.Way == acDoor.Keyhole)
            leaves.push_back(FindThing(ring.Thing));
    // All or none, or half a door would stand in the way.
    if (std::ranges::count(leaves, nullptr) || m_ways.Next(acPassage, aState, aNow) != Gardner::WayKeeper::Step::Act)
        return;
    const auto moved = [&](TESObjectREFR* apLeaf) { return m_moved.contains(apLeaf->formID); };
    if (auto* pDust = std::ranges::none_of(leaves, moved) ? FindThing(acDoor.Dust) : nullptr)
        Play(pDust, "FXDoorOpen");
    for (auto* pLeaf : leaves)
        if (!moved(pLeaf) && Play(pLeaf, "Open"))
            m_moved.insert(pLeaf->formID);
    const auto open = std::ranges::count_if(leaves, moved);
    spdlog::info("The party has opened {:X}, opening it here without its claw, {} of {} parts moved", acDoor.Keyhole, open, leaves.size());
    // Whatever stands in the way gets another try. What has moved never moves twice.
    if (open != std::ssize(leaves))
        return;
    m_ways.Done(acDoor.Keyhole);
    for (const auto* pLeaf : leaves)
        m_moved.erase(pLeaf->formID);
}

void PassageService::OnActivate(const ActivateEvent& acEvent) noexcept
{
    if (const auto* pPicture = Gardner::FindPicture(acEvent.Object.Reference))
        m_ways.Turn(*pPicture, m_now, false);
    else
        m_ways.Pulled(acEvent.Object.Reference, m_now);
}

void PassageService::OnActivateNotify(const NotifyActivate& acMessage) noexcept
{
    const uint8_t sign = acMessage.PreActivationOpenState;
    const uint32_t thing = m_world.GetModSystem().GetGameId(acMessage.Id);
    // Only a door that a friend uses by hand can have stood open before that, as levers only count while their door is shut.
    // ObjectService shuts it here if it is open as well. If not, as after a pause, the older news must not open it.
    if (sign == TESObjectREFR::kOpen)
        m_ways.Shut(thing);
    if (!Gardner::ValidWaySign(sign) || !Ready())
        return;
    if (sign >= Gardner::Turned ? !Gardner::FindPicture(thing) : !Gardner::FindPassage(thing))
        return;
    if (sign == Gardner::WayAsk)
    {
        spdlog::info("The server has said all that it knows about the place of {:X}", thing);
        m_questions.Answer(thing);
        return;
    }
    const bool own = OwnId() == acMessage.ActivatorId;
    spdlog::info("The {} says that {:X} is at {:X}, {}", own ? "server" : "party", thing, sign,
                 FindThing(thing) ? "and it can move here" : "but it is not here or a quest holds it");
    m_ways.Hear(thing, sign, m_now, own);
}
