#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <vector>

namespace Gardner
{
enum class GearPlace : uint8_t
{
    Body,
    BothHands,
    RightHand,
    LeftHand,
    Quiver
};

// One thing that an avatar shows, by the form it has in this game. A spell lies in a hand like a weapon does.
struct GearPiece
{
    uint32_t Form{};
    GearPlace Place{};

    bool operator==(const GearPiece&) const noexcept = default;

    // The game keeps a two-handed weapon in both hands, whichever of them it was given to.
    bool Shows(const GearPiece& acOther) const noexcept
    {
        const auto hand = [](GearPlace aPlace) { return aPlace != GearPlace::Body && aPlace != GearPlace::Quiver; };
        return Form == acOther.Form && (Place == acOther.Place || (hand(Place) && hand(acOther.Place) &&
               (Place == GearPlace::BothHands || acOther.Place == GearPlace::BothHands)));
    }
};

struct GearStep
{
    GearPiece Piece{};
    bool PutOn{};

    bool operator==(const GearStep&) const noexcept = default;
};

// Dresses one avatar piece by piece. What this game refuses, changes or takes off again is tried a few times with growing
// pauses and then left as it is. It never holds up another piece, and what is right already is not touched.
struct GearWatch
{
    using Clock = std::chrono::steady_clock;
    static constexpr uint8_t kTries = 6, kCalm = 3;
    static constexpr std::chrono::milliseconds kPause{500}, kRest{10000};

    struct Task
    {
        GearStep Step{};
        Clock::time_point Due{};
        uint8_t Tries{};
        bool Done{};
    };

    // Pieces that stay in the display keep their count of tries. Other gear may leave more room, so what was given up gets a
    // single new try with it.
    void Want(const std::vector<GearPiece>& acPieces)
    {
        std::vector<Task> next;
        bool other = false;
        for (const auto& piece : acPieces)
        {
            if (std::any_of(next.begin(), next.end(), [&](const Task& acTask) { return acTask.Step.Piece == piece; }))
                continue;
            const auto known = std::find_if(Tasks.begin(), Tasks.end(), [&](const Task& acTask) { return acTask.Step.PutOn && acTask.Step.Piece == piece; });
            other |= known == Tasks.end();
            next.push_back(known == Tasks.end() ? Task{{piece, true}} : *known);
        }
        for (const auto& task : Tasks)
        {
            const bool wanted = Wanted(next, task.Step.Piece);
            other |= task.Step.PutOn && !wanted;
            if (!task.Step.PutOn && !task.Done && !wanted)
                next.push_back(task);
        }
        for (auto& task : next)
            if (other && task.Tries >= kTries)
                task = {task.Step, {}, kTries - 1};
        Tasks = std::move(next);
        Next = {};
        Calm = 0;
    }

    // What to do now, judged by what the avatar really wears. Hands and slots are cleared before something goes into them.
    std::vector<GearStep> Look(const std::vector<GearPiece>& acWorn, Clock::time_point aNow)
    {
        for (const auto& piece : acWorn)
            if (!Wanted(Tasks, piece) && std::none_of(Tasks.begin(), Tasks.end(), [&](const Task& acTask) { return acTask.Step.Piece == piece; }))
                Tasks.push_back({{piece, false}});

        std::vector<GearStep> steps;
        bool open = false;
        for (auto& task : Tasks)
        {
            const auto& step = task.Step;
            const bool worn = std::any_of(acWorn.begin(), acWorn.end(), [&](const GearPiece& acPiece)
            {
                return step.PutOn ? acPiece.Shows(step.Piece) : acPiece == step.Piece;
            });
            task.Done = worn == step.PutOn;
            if (task.Done || task.Tries >= kTries)
                continue;
            open = true;
            if (aNow < task.Due)
                continue;
            task.Due = aNow + kPause * (1 << task.Tries);
            ++task.Tries;
            steps.push_back(step);
        }
        std::stable_sort(steps.begin(), steps.end(), [](const GearStep& acFirst, const GearStep& acSecond)
        {
            return acFirst.PutOn != acSecond.PutOn ? acSecond.PutOn : acFirst.Piece.Place < acSecond.Piece.Place;
        });
        Calm = open ? 0 : std::min<uint8_t>(Calm + 1, kCalm);
        Next = Settled() ? aNow + kRest : aNow;
        return steps;
    }

    // Everything is right or given up, and nothing changed for a moment. From then on a look now and then is enough.
    bool Settled() const noexcept { return Calm == kCalm; }

    static bool Wanted(const std::vector<Task>& acTasks, const GearPiece& acPiece) noexcept
    {
        return std::any_of(acTasks.begin(), acTasks.end(), [&](const Task& acTask) { return acTask.Step.PutOn && acPiece.Shows(acTask.Step.Piece); });
    }

    std::vector<Task> Tasks{};
    Clock::time_point Next{};
    uint8_t Calm{};
};
}
