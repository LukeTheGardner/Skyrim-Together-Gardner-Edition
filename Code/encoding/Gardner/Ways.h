#pragma once

#include <Gardner/Activation.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <iterator>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace Gardner
{
// What a game tells the others about a gate, a bridge, a puzzle or blades. It travels in the place of a door's open state,
// which is always smaller.
enum WaySign : uint8_t
{
    WayOpen = 0x10, // friends can go on here
    WayRuns = 0x11, // somebody has set blades going again
    WayAsk = 0x12,  // somebody has just come and doesn't know what is open here. The server sends it back after its answer.
    Turned = 0x20,  // a pillar or a ring, and how many turns it is past the right picture
};

// The scripts of gates whose variables have all been seen in their places. A script keeps them there for as long as the game runs.
inline std::array<std::atomic<bool>, std::size(GateScripts)> g_knownScripts{};

constexpr bool IsWaySign(uint8_t aState) noexcept { return aState >= WayOpen; }
constexpr bool ValidWaySign(uint8_t aState) noexcept
{
    return (aState >= WayOpen && aState <= WayAsk) || (aState >= Turned && aState <= Turned + 2);
}

// Something that lets people through or keeps them out
struct Passage
{
    uint32_t Thing, Opener; // For a door that takes a claw this is the claw.
    uint8_t Gate{};         // its script in GateScripts, or none for a plain door
    bool Starts{};          // open in a new game
    bool Pulled{};          // the opener is a lever, and pulling it is enough

    constexpr bool Blades() const noexcept { return Gate == kBlades; }
    constexpr bool Keyhole() const noexcept { return Gate == kKeyhole; }
};

// All of them, sorted. A gate with two levers is in here twice, one after the other.
inline const std::vector<Passage>& Passages() noexcept
{
    static const auto s_all = []
    {
        std::vector<Passage> all;
        for (const auto& mover : Movers)
            if (mover.Part)
                all.push_back({mover.Part, mover.Lever, mover.Gate, mover.Starts, true});
        for (const auto& way : Ways)
            all.push_back({way.Thing, way.Opener, way.Gate, way.Starts, false});
        for (const auto& door : ClawDoors)
            all.push_back({door.Keyhole, door.Claw, kKeyhole, false, false});
        std::sort(all.begin(), all.end(), [](const Passage& a, const Passage& b) { return std::pair(a.Thing, a.Opener) < std::pair(b.Thing, b.Opener); });
        return all;
    }();
    return s_all;
}

inline const Passage* FindPassage(uint32_t aThing) noexcept
{
    const auto& all = Passages();
    const auto it = std::lower_bound(all.begin(), all.end(), aThing, [](const Passage& r, uint32_t id) { return r.Thing < id; });
    return it != all.end() && it->Thing == aThing ? &*it : nullptr;
}

inline const Picture* FindPicture(uint32_t aThing) noexcept
{
    const auto it = std::lower_bound(std::begin(Pictures), std::end(Pictures), aThing, [](const Picture& r, uint32_t id) { return r.Thing < id; });
    return it != std::end(Pictures) && it->Thing == aThing ? it : nullptr;
}

inline const ClawDoor* FindClawDoor(uint32_t aKeyhole) noexcept
{
    const auto it = std::find_if(std::begin(ClawDoors), std::end(ClawDoors), [aKeyhole](const ClawDoor& r) { return r.Keyhole == aKeyhole; });
    return it != std::end(ClawDoors) ? it : nullptr;
}

// The places that this game has asked the server about. It answers with all that it knows and sends the question back after that,
// also if it knows nothing. Towards somebody whom it doesn't know to be there it stays silent, and a question can fail to go out.
// So it is asked again until there is an answer, later each time. From then on nobody asks any more in this visit.
class WayQuestions
{
public:
    static constexpr uint64_t kFirst = 2'000, kLast = 32'000;

    void Reset() noexcept { m_asked.clear(); }
    template <class T> void Keep(T&& aStays) noexcept
    {
        std::erase_if(m_asked, [&](const auto& acPlace) { return !aStays(acPlace.first); });
    }

    // Whether nobody has asked about this place yet in this visit
    bool IsNew(uint32_t aCell) const noexcept { return !m_asked.contains(aCell); }

    // Whether it is time to ask what is open in this place. The question names something that stands there.
    bool Due(uint32_t aCell, uint32_t aThing, uint64_t aNow) noexcept
    {
        auto& question = m_asked[aCell];
        if (question.Answered || aNow < question.Next)
            return false;
        question.Thing = aThing;
        question.Pause = question.Pause ? std::min(2 * question.Pause, kLast) : kFirst;
        question.Next = aNow + question.Pause;
        return true;
    }
    // It did not even get to the server. That costs nobody anything, so it does not have to come later each time.
    void Unsent(uint32_t aCell) noexcept { m_asked[aCell].Pause = 0; }

    void Answer(uint32_t aThing) noexcept
    {
        for (auto& [cell, question] : m_asked)
            question.Answered |= question.Thing == aThing;
    }
    bool Answered(uint32_t aCell) const noexcept
    {
        const auto it = m_asked.find(aCell);
        return it != m_asked.end() && it->second.Answered;
    }

private:
    struct Question
    {
        uint32_t Thing{};
        uint64_t Pause{}, Next{};
        bool Answered{};
    };
    std::map<uint32_t, Question> m_asked;
};

// So long one turns and hears nothing, as its animation reports it. A ring comes to rest only a second later.
constexpr uint64_t TurnTime(const Picture& acPicture) noexcept { return acPicture.Gate == kRing ? 3'000 : 1'000; }

// Keeps one player's game in step with what the party has opened. It never shuts anything, so nobody is locked in or out.
// Each game moves only its own things and through their own scripts. A quest hears of it as if this player had got here alone.
class WayKeeper
{
public:
    static constexpr uint64_t kSettle = 4'000;    // the partner's pull itself is usually quicker than the news of it
    static constexpr uint64_t kPatience = 15'000; // the longest a gate takes, and more
    static constexpr uint64_t kForget = 600'000;
    static constexpr uint64_t kRead = 600;        // so soon the script of a pillar says what a turn leads to
    static constexpr uint64_t kLate = 1'500;      // so late at most
    static constexpr uint64_t kEcho = 5'000;      // the longest that the server takes to send this player's own news back
    static constexpr uint8_t kTries = 3;
    static constexpr size_t kMost = 128;

    void Reset() noexcept
    {
        m_seen.clear();
        m_shown.clear();
        m_wishes.clear();
        m_cameAt = 0;
    }

    // A friend's game or the server says so, or this player's own news comes back from the server.
    void Hear(uint32_t aThing, uint8_t aSign, uint64_t aNow, bool aOwn = false) noexcept
    {
        if (aSign == WayRuns)
        {
            m_wishes.erase(aThing);
            return;
        }
        if (aSign >= Turned)
        {
            // Two friends can turn the same pillar at the same time. The last turn that the server passes on counts in every
            // game. As long as this player's own one has not come back, whatever arrives is older.
            auto& shown = m_shown[aThing];
            if (aOwn && shown.Told)
            {
                --shown.Told;
                return;
            }
            if (shown.Told && aNow - shown.ToldAt < kEcho)
                return;
            shown.Told = 0;
            // An answer of the server is older than what this player has turned in the meantime. That is told next, and then it
            // counts more. Friends can have turned the pillar since a turn from an earlier visit.
            if (!shown.Turning && !(aOwn && shown.UsedAt >= m_cameAt))
                shown.Own = false;
        }
        if (m_wishes.size() >= kMost)
            std::erase_if(m_wishes, [aNow](const auto& acWish) { return aNow - acWish.second.Since > kForget; });
        if (m_wishes.size() >= kMost && !m_wishes.contains(aThing))
            return;
        const auto* pPassage = FindPassage(aThing);
        m_wishes[aThing] = {aSign, 0, aNow, aNow + (pPassage && pPassage->Pulled ? kSettle : 0)};
    }

    bool Wants(uint32_t aThing) const noexcept { return m_wishes.contains(aThing); }

    // A friend has shut by hand what a lever had opened. Then nobody has to open it here any more.
    void Shut(uint32_t aThing) noexcept { m_wishes.erase(aThing); }

    // It has just been opened in a way that its script does not hear of.
    void Done(uint32_t aThing) noexcept { m_wishes.erase(aThing); }

    // This player has come back to a place and asks anew. What the server says from now on counts, and what it no longer says is
    // over. Somebody can have set blades going again in the meantime, or it was too long ago.
    template <class T> void Drop(T&& aStandsThere, uint64_t aCameAt) noexcept
    {
        std::erase_if(m_wishes, [&](const auto& acWish) { return aStandsThere(acWish.first); });
        m_cameAt = aCameAt;
    }

    // Somebody whom this game runs has pulled a lever.
    void Pulled(uint32_t aLever, uint64_t aNow) noexcept
    {
        for (const auto& passage : Passages())
        {
            if (passage.Opener != aLever)
                continue;
            auto& seen = m_seen[passage.Thing];
            seen.UsedAt = aNow;
            // Whoever starts blades again wants them to move. Anything else is on its way now, also if the party says only later
            // that it is open there. A second pull right after it has arrived would shut it.
            if (passage.Blades())
                m_wishes.erase(passage.Thing);
            else if (seen.State != OpenWay)
                seen.Until = aNow + kPatience;
        }
    }

    // A partner's pull has waited for the end of a pause and has just been repeated. The news of it has waited as well, so it says
    // nothing about how long that is ago. Nobody pulls for this thing before it had time to arrive.
    void OnItsWay(uint32_t aThing, uint64_t aNow) noexcept
    {
        // What stood open is about to shut, and whoever opens it again counts.
        if (FindPassage(aThing) && m_seen[aThing].State != OpenWay)
            m_seen[aThing].Until = aNow + kPatience;
    }
    // Whether this game has just used something for a friend that opens it
    bool Moves(uint32_t aThing, uint64_t aNow) const noexcept
    {
        const auto it = m_wishes.find(aThing);
        return it != m_wishes.end() && it->second.UsedAt && aNow < it->second.Next;
    }
    // Whether something is still shut here and about to open, by this player's own pull or by one for a friend. Another pull would
    // reach it right after it has arrived and shut it again.
    bool Opens(uint32_t aThing, uint64_t aNow) const noexcept
    {
        const auto it = m_seen.find(aThing);
        return it != m_seen.end() && it->second.State != OpenWay && (aNow < it->second.Until || Moves(aThing, aNow));
    }

    // What this game sees in its own world, and what the others have to know of it
    std::optional<uint8_t> See(const Passage& acPassage, uint8_t aState, uint64_t aNow) noexcept
    {
        auto& seen = m_seen[acPassage.Thing];
        const uint8_t before = std::exchange(seen.State, aState);
        const bool open = aState == OpenWay;
        if (open)
            seen.Until = 0;
        if (acPassage.Blades())
        {
            // They also start and stop as somebody walks through their box. Only the chain says that they shall stay so.
            if (!before || before == aState || !seen.UsedAt || aNow - seen.UsedAt > kPatience)
                return std::nullopt;
            seen.UsedAt = 0;
            // Whoever sets them going wants that, also if the server has only just said that a friend had stopped them before.
            if (!open)
                m_wishes.erase(acPassage.Thing);
            return open ? WayOpen : WayRuns;
        }
        if (!open || before == OpenWay)
            return std::nullopt;
        // The others have told this game.
        if (m_wishes.erase(acPassage.Thing) || (!before && acPassage.Starts))
            return std::nullopt;
        return WayOpen;
    }

    // What See has just returned did not go out, so it has to say that once more.
    void Unsaid(const Passage& acPassage, uint64_t aNow) noexcept
    {
        auto& seen = m_seen[acPassage.Thing];
        seen.State = seen.State == OpenWay ? ClosedDoor : OpenWay;
        seen.UsedAt = aNow;
    }
    void Unsaid(const Picture& acPicture) noexcept
    {
        auto& shown = m_shown[acPicture.Thing];
        shown.Own = true;
        --shown.Told;
    }

    enum class Step : uint8_t
    {
        Wait,
        Act,
        GiveUp,
    };

    // Whether it is time to open something for this player as well
    Step Next(const Passage& acPassage, uint8_t aState, uint64_t aNow) noexcept
    {
        const auto it = m_wishes.find(acPassage.Thing);
        if (it == m_wishes.end())
            return Step::Wait;
        auto& wish = it->second;
        if (aState == OpenWay)
        {
            wish.Tries = 0;
            if (!acPassage.Blades())
                m_wishes.erase(it);
            // They stand still. If somebody walks into their box again, the chain is only just back up.
            else if (wish.UsedAt)
                wish.Next = std::min(wish.Next, wish.UsedAt + kSettle);
            return Step::Wait;
        }
        if (aNow < std::max(wish.Next, m_seen[acPassage.Thing].Until))
            return Step::Wait;
        if (wish.Tries >= kTries)
        {
            m_wishes.erase(it);
            return Step::GiveUp;
        }
        ++wish.Tries;
        wish.UsedAt = aNow;
        wish.Next = aNow + kPatience;
        return Step::Act;
    }

    // A pillar or a ring has been used. While one turns, its script hears nothing.
    void Turn(const Picture& acPicture, uint64_t aNow, bool aForFriend) noexcept
    {
        auto& shown = m_shown[acPicture.Thing];
        const uint64_t turns = TurnTime(acPicture);
        if (shown.HeardAt && aNow - shown.HeardAt < turns - 100)
            return;
        if (aForFriend)
            shown.Own = false;
        else if (!shown.Own)
        {
            shown.Own = true;
            shown.Before = shown.At;
        }
        // Nobody can tell whether a quick one still counted. Then it shows either this picture or the next one.
        const bool sure = !shown.UsedAt || aNow - shown.UsedAt >= turns + 500;
        const uint8_t next = (shown.At << 1 | shown.At >> 2) & kAny;
        shown.At = sure ? next : shown.At | next;
        shown.UsedAt = aNow;
        if (sure)
            shown.HeardAt = aNow;
        shown.Turning = true;
    }

    // Whether it still moves
    bool Turns(const Picture& acPicture, uint64_t aNow) const noexcept
    {
        const auto it = m_shown.find(acPicture.Thing);
        return it != m_shown.end() && it->second.UsedAt && aNow - it->second.UsedAt < TurnTime(acPicture) + 1'000;
    }

    // The game only says whether the picture is the right one. Together with the turns that is enough, as there are three.
    // Returns what the friends have to know. Once the way behind it is open the pictures don't matter any more. As long as the way
    // says nothing, it can be open as well. Then the turn is kept and told once that is clear.
    std::optional<uint8_t> See(const Picture& acPicture, uint8_t aState, uint8_t aWay, uint64_t aNow) noexcept
    {
        auto& shown = m_shown[acPicture.Thing];
        const uint8_t fits = aState == OpenWay ? kRight : kAny & ~kRight;
        // If none of what it should show fits, its script is late. Later than that it has not heard the turn, or something else
        // has turned the pillar as well.
        if (shown.Turning && aNow - shown.UsedAt < (shown.At & fits ? kRead : kLate))
            return std::nullopt;
        shown.Turning = false;
        shown.At = shown.At & fits ? shown.At & fits : fits;
        if (!shown.Own || !std::has_single_bit(shown.At) || !aWay)
            return std::nullopt;
        shown.Own = false;
        if (shown.At == shown.Before || aWay == OpenWay)
            return std::nullopt;
        // Whoever turned it last decides, so this counts more than what a friend showed before.
        m_wishes.erase(acPicture.Thing);
        ++shown.Told;
        shown.ToldAt = aNow;
        return static_cast<uint8_t>(Turned + std::countr_zero(shown.At));
    }

    // Whether this game has to turn it once more to show what the friend sees. Once the way behind it is open that would only
    // shut it again. A pillar and its gate always stand in the same place, so a gate that says nothing is still loading, or a
    // quest holds it. Until that is over nothing turns.
    Step Next(const Picture& acPicture, uint8_t aWay, uint64_t aNow) noexcept
    {
        const auto it = m_wishes.find(acPicture.Thing);
        const auto& shown = m_shown[acPicture.Thing];
        if (it == m_wishes.end() || shown.Turning || !aWay)
            return Step::Wait;
        auto& wish = it->second;
        // The wish ends as soon as it has come true. This player may turn the pillar on right after that.
        if (aWay == OpenWay || shown.At == 1 << (wish.Sign - Turned))
        {
            m_wishes.erase(it);
            return Step::Wait;
        }
        if (Turns(acPicture, aNow))
            return Step::Wait;
        if (wish.Tries >= 2 * kTries)
        {
            m_wishes.erase(it);
            return Step::GiveUp;
        }
        ++wish.Tries;
        return Step::Act;
    }

private:
    // The three pictures, counted in turns past the right one
    static constexpr uint8_t kRight = 1, kAny = 7;

    struct Seen
    {
        uint8_t State{};
        uint64_t UsedAt{}, Until{}; // Until then it can still be on its way.
    };
    struct Shown
    {
        uint8_t At{kAny};     // the pictures that it can show now
        uint8_t Before{};     // and those from before this player used it
        bool Turning{}, Own{}; // Own as long as this player has turned it and nobody knows how far
        uint8_t Told{};       // news that the server has not sent back yet
        uint64_t UsedAt{}, HeardAt{}, ToldAt{};
    };
    struct Wish
    {
        uint8_t Sign{};
        uint8_t Tries{};
        uint64_t Since{}, Next{}, UsedAt{};
    };
    std::map<uint32_t, Seen> m_seen;
    std::map<uint32_t, Shown> m_shown;
    std::map<uint32_t, Wish> m_wishes;
    uint64_t m_cameAt{}; // when this visit began
};
}
