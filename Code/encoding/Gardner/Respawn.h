#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace Gardner
{
// Gold is character state. Only the rate is sent to the client. One part per
// million keeps the arithmetic deterministic for every positive int32 amount.
inline constexpr uint32_t kLossScale = 1000000u;

[[nodiscard]] inline uint32_t GoldRate(float aFactor) noexcept
{
    if (!std::isfinite(aFactor) || aFactor <= 0.f || aFactor > 1.f)
        return 0;
    return static_cast<uint32_t>(std::llround(static_cast<double>(aFactor) * kLossScale));
}

[[nodiscard]] constexpr int32_t GoldLoss(int32_t aOnHand, uint32_t aRate) noexcept
{
    if (aOnHand <= 0 || aRate > kLossScale)
        return 0;
    return static_cast<int32_t>(static_cast<int64_t>(aOnHand) * aRate / kLossScale);
}

// What keeps a player from dying during a session. Skyrim stores all three marks with the character, so every save made
// then still has them, and nothing in the game takes them off again.
struct DeathMarks
{
    bool Reference{};  // on the player in the world, where a quest that protects its player sets it too
    bool Record{};     // on the player's own record, where the game itself never sets it
    bool NoRecovery{}; // whoever kneels down stays there

    // Another plugin may use one of them for a purpose of its own. Only all three together are surely left from a session.
    [[nodiscard]] constexpr bool FromSession(bool aPlainGame) const noexcept
    {
        return aPlainGame ? Reference || Record || NoRecovery : Reference && Record && NoRecovery;
    }
};

class RespawnCycle
{
public:
    enum class Step : uint8_t { Idle, Begin, Interrupted, Respawn, Recovered };

    Step Advance(bool aBleeding, bool aDelayElapsed) noexcept
    {
        if (!aBleeding)
        {
            const Step step = m_state == State::Waiting ? Step::Interrupted : m_state == State::Handled ? Step::Recovered : Step::Idle;
            m_state = State::Ready;
            return step;
        }
        if (m_state == State::Ready)
        {
            m_state = State::Waiting;
            return Step::Begin;
        }
        if (m_state != State::Waiting || !aDelayElapsed)
            return Step::Idle;
        // Latch before calling the engine. A prolonged bleedout cannot start another timer.
        m_state = State::Handled;
        ++m_sequence;
        return Step::Respawn;
    }

    bool Waiting() const noexcept { return m_state == State::Waiting; }
    bool Handled() const noexcept { return m_state == State::Handled; }
    uint64_t Sequence() const noexcept { return m_sequence; }

private:
    enum class State : uint8_t { Ready, Waiting, Handled };
    State m_state{State::Ready};
    uint64_t m_sequence{};
};

// A brawl, the Companions' rampage and Apocrypha end a defeat in a script of their own. Somebody who goes down in one of them
// is left to it until they stand again. Only if it lets go of them unhealed is that a defeat like any other. If it takes far
// too long, they get up without it, and losing there still costs nothing.
class QuestDefeat
{
public:
    using Time = std::chrono::steady_clock::time_point;

    // Once a frame. A script gets nowhere while the game is paused or loading, so that time does not count against it.
    bool Advance(Time aNow, bool aPaused, bool aDown, bool aHeld, bool aHealed) noexcept
    {
        const Span passed = aPaused ? Span{} : std::min(aNow - m_last, kFrame);
        m_last = aNow;
        if (!aDown)
            m_state = State::Up;
        else if (m_state == State::Up)
        {
            m_state = aHeld ? State::Left : State::Ordinary;
            m_down = m_healed = m_alone = {};
            m_late = false;
        }
        else if (m_state == State::Left)
        {
            m_down += passed;
            m_healed = aHealed ? m_healed + passed : Span{};
            m_alone = aHeld || aHealed ? Span{} : m_alone + passed;
            // Whoever was healed needs a moment to get back on their feet.
            m_late = m_alone < kMoment && m_down >= kPatience && (!aHealed || m_healed >= kRise);
            if (m_late || m_alone >= kMoment)
                m_state = State::Ordinary;
        }
        return Left();
    }

    bool Left() const noexcept { return m_state == State::Left; }
    // It took too long. That stays so until the player goes down again.
    bool Late() const noexcept { return m_late; }

private:
    using Span = Time::duration;
    enum class State : uint8_t { Up, Left, Ordinary };

    static constexpr Span kPatience = std::chrono::seconds{12}, kRise = std::chrono::seconds{3}, kMoment = std::chrono::seconds{1},
                          kFrame = std::chrono::milliseconds{250};

    State m_state{State::Up};
    Time m_last{};
    Span m_down{}, m_healed{}, m_alone{};
    bool m_late{};
};

// The way a player came through the place they are in, looked at once a second while the game runs. Somebody who was struck
// down gets up somewhere on it. The game's own markers were set for its developers. They can lie behind a gate or shut a
// player out.
class RespawnTrail
{
public:
    struct Point
    {
        float X{}, Y{}, Z{};

        float To(const Point& acOther) const noexcept { return std::hypot(X - acOther.X, Y - acOther.Y, Z - acOther.Z); }
    };

    // The place is a cell indoors and a worldspace outdoors. On foot is whoever stands or walks and may go where they like.
    void Look(uint32_t aPlace, const Point& acHere, bool aOnFoot) noexcept
    {
        const float flat = std::hypot(acHere.X - m_last.X, acHere.Y - m_last.Y);
        // A lift or a fall goes up or down more than along. Nobody can stand on the way of it.
        bool carried = std::abs(acHere.Z - m_last.Z) > flat;
        // A script that sets a player down elsewhere in the same place leaves no way back either.
        if (aPlace != m_place || flat > kLeap)
        {
            *this = {};
            m_place = aPlace;
            carried = false;
        }
        m_last = acHere;
        ++m_looks;
        if (!aOnFoot || carried)
            return;
        if (!m_steps.empty() && m_steps.back().To(acHere) < kApart)
        {
            m_steps.back().Left = m_looks;
            return;
        }
        if (!m_entry)
            m_entry = acHere;
        if (m_steps.size() == kMost)
            m_steps.erase(m_steps.begin());
        m_steps.push_back({acHere, m_looks, m_looks});
    }

    // Where to get up, if any of the way is left. aLoaded tells whether the ground around a point is there right now and
    // aRoom how far the nearest enemy is from it. Struck down again at once, the player goes further back.
    template <class Loaded, class Room> std::optional<Point> Return(uint32_t aPlace, Loaded&& aLoaded, Room&& aRoom) noexcept
    {
        if (aPlace != m_place)
            return std::nullopt;
        size_t best = m_steps.size();
        float most{};
        for (size_t i = m_steps.size(); i-- > 0 && most < kRoom;)
        {
            const Step& step = m_steps[i];
            // Only a short detour around the enemies. What somebody left long ago may be closed by now.
            if (best != m_steps.size() && m_looks - step.Left > kDetour)
                break;
            if (m_looks - step.Came < kRest || !aLoaded(step))
                continue;
            if (const float room = aRoom(step); best == m_steps.size() || room > most)
            {
                best = i;
                most = room;
            }
        }
        std::optional<Point> found;
        if (best != m_steps.size())
        {
            found = m_steps[best];
            m_steps.resize(best);
        }
        else if (m_entry && aLoaded(*m_entry))
        {
            found = m_entry;
            m_steps.clear();
        }
        if (found)
            m_last = *found;
        return found;
    }

private:
    struct Step : Point
    {
        uint32_t Came{}, Left{}; // the first and the last look at the player there
    };

    static constexpr uint32_t kRest = 10, kDetour = 20; // in looks
    static constexpr float kApart = 128.f, kLeap = 1500.f, kRoom = 400.f;
    static constexpr size_t kMost = 64;

    uint32_t m_place{}, m_looks{};
    Point m_last{};
    std::optional<Point> m_entry;
    std::vector<Step> m_steps;
};

struct RespawnObserver
{
    uint64_t Last{};

    [[nodiscard]] bool Accept(uint64_t aSequence) noexcept
    {
        if (!aSequence || aSequence <= Last)
            return false;
        Last = aSequence;
        return true;
    }
};
}
