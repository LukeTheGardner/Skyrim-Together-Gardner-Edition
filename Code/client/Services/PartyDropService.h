#pragma once

#include <Gardner/RecentDrop.h>
#include <Structs/GroundDrop.h>
#include <algorithm>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <vector>

struct World;
struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyGroundDrop;
struct TransportService;
struct TESForm;
namespace Gardner { enum class OnlyYours : uint8_t; }

// No game pointers survive a tick. An offer is a projected label, never a local
// replica. A receiver must explicitly request a physical handoff.
struct PartyDropService
{
    PartyDropService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport);
    TP_NOCOPYMOVE(PartyDropService);
    // This player has just dropped something from their bag.
    void Dropped(uint32_t aHandle, uint32_t aBase, int32_t aCount, bool aByHand) noexcept;
    // Whatever lies on the ground stays this player's own.
    void KeepAll() noexcept;
    // The player's yes, or /take in the chat. The key is on the smallest keyboards as well, and Skyrim leaves it free.
    static constexpr int Key = 'G';
    void Take(bool aTyped) noexcept;
    static bool Supports(TESForm* apItem) noexcept;
    uint64_t RequestTradeItem(uint32_t aOwner, uint32_t aBase, std::chrono::steady_clock::time_point aSince) noexcept;
    // What this player has walked away from doesn't count.
    bool IsBusy() const noexcept { return m_held.Handle || m_claim.Drop.Token || m_offer.Drop.Token || m_watching; }
    // An unclaimed offer can be withdrawn at any time. Only a claim or a hidden item is a handoff in progress.
    bool IsExchanging() const noexcept { return m_held.Handle || m_claim.Drop.Token; }
    // A friend is just getting it, or may have it already.
    bool Holds(const Gardner::RecentDrop& acDrop) const noexcept
    {
        // The number stays when the game makes a new object of the hidden thing, the handle does not.
        const auto same = [&acDrop](const Gardner::RecentDrop& acOwn)
        { return acOwn.Handle && (acOwn.Handle == acDrop.Handle || (acOwn.Reference && acOwn.Reference == acDrop.Reference)); };
        return same(m_held) || std::any_of(m_open.begin(), m_open.end(), [&same](const auto& acOpen) { return acOpen.End != GroundAction::Cancel && same(acOpen.Original); });
    }
    // Something of this player's is hidden until the server says who has it.
    bool Waits() const noexcept
    {
        return m_held.Handle || std::any_of(m_open.begin(), m_open.end(), [](const auto& acOpen) { return acOpen.Original.Handle && !acOpen.End; });
    }
    // This player takes it back. Whoever has asked for it in this very moment hears that the handoff is over.
    void Keep(uint32_t aHandle) noexcept
    {
        std::erase_if(m_drops, [aHandle](const auto& acDrop) { return acDrop.Handle == aHandle; });
        if (aHandle && aHandle == m_watching)
            Withdraw();
    }
    // Nobody knows any more how a handoff ended, for example because the server was started again in the middle of it. Then only
    // the giver can say that the friend has nothing.
    bool TakeBack() noexcept
    {
        const auto forgotten = std::find_if(m_open.begin(), m_open.end(), [](const auto& acOpen) { return acOpen.End == GroundAction::None; });
        if (forgotten == m_open.end())
            return false;
        forgotten->End = GroundAction::Cancel;
        return true;
    }

private:
    using Clock = std::chrono::steady_clock;
    struct Seen
    {
        GroundDrop Drop{};
        Clock::time_point SeenAt{};
        uint64_t Membership{};
        Clock::time_point FirstSeen{};
    };
    // A handoff that the server has not ended for this game yet. It decides that once and for both sides. Until then the giver's
    // original stays hidden and the receiver has nothing, so a connection that breaks never leaves the thing in both games.
    struct Handoff
    {
        GroundDrop Drop{};
        Gardner::RecentDrop Original{}; // Whoever receives has none, only the session it belongs to.
        std::optional<GroundAction> End{};
        Clock::time_point Next{};
        bool Told{};
    };
    struct Marker
    {
        float X{}, Y{};
        std::string Text;
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDraw() noexcept;
    static constexpr float kMarkerRange = 1280.f;
    // Whether a drop is on its way now, lies where the player can see its marker, or neither
    enum class Nearest { Asked, InSight, None };
    Nearest RequestNearest() noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnGroundDrop(const NotifyGroundDrop&) noexcept;
    bool Send(const GroundDrop& acDrop, GroundAction aAction) noexcept;
    void MaintainOffer() noexcept;
    void Withdraw() noexcept;
    void Forget() noexcept;
    void Receive(const GroundDrop& acDrop) noexcept;
    void AdvanceHold() noexcept;
    void Unconfirmed(bool aEnded = false) noexcept;
    void Settle(bool aDelivered) noexcept;
    void Reset() noexcept;

    World& m_world;
    TransportService& m_transport;
    Gardner::SessionBoundary::Stamp m_stamp{};
    // What this player dropped lately, the newest last. One of them is on offer, the others wait until it is gone.
    std::vector<Gardner::RecentDrop> m_drops;
    uint32_t m_watching{};
    // When this player was last told why something stays theirs
    std::map<Gardner::OnlyYours, Clock::time_point> m_told;
    // What the log knows already about things that are not on offer just now, by handle and reason
    std::set<std::pair<uint32_t, const char*>> m_noted;
    bool m_keyDown{};
    Clock::time_point m_nextPulse{};
    Seen m_offer{}, m_claim{};
    Gardner::RecentDrop m_held{};
    Clock::time_point m_holdStarted{}, m_arrived{};
    bool m_readySent{};
    std::vector<Handoff> m_open;
    std::map<uint32_t, Seen> m_nearby;
    std::mutex m_lock;
    Marker m_marker;
    entt::scoped_connection m_update, m_draw, m_notify, m_disconnect;
};
