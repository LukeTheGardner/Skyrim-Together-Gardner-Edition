#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Gardner
{
// Whether what somebody has told of a quest is undone by what they tell of it now. Whoever loads an older save does some things anew, and
// what their quest has not done any more counts no longer. All lists are in ascending order.
template <class Now, class Earlier> [[nodiscard]] bool Undoes(const Now& acNow, const Earlier& acEarlier) noexcept
{
    if (std::includes(acNow.Before.begin(), acNow.Before.end(), acEarlier.Since.begin(), acEarlier.Since.end()))
        return false;
    // Whoever has only gone back a little will say the same again soon. If they have done something else since then, they won't.
    const auto had = [](const auto& acStages, const auto aStage) { return std::binary_search(acStages.begin(), acStages.end(), aStage); };
    return !acNow.Loaded || std::any_of(acNow.Before.begin(), acNow.Before.end(),
                                        [&](const auto aStage) { return !had(acEarlier.Before, aStage) && !had(acEarlier.Since, aStage); });
}

// The same for a step that already waits in somebody's game. A job that has ended and begun anew has forgotten everything as well, but what
// was done in it before is done. That still counts for whoever was at the same one, until the friend tells the same once more.
template <class Now, class Earlier> [[nodiscard]] bool Replaces(const Now& acNow, const Earlier& acEarlier) noexcept
{
    return acNow.Round > acEarlier.Round ? acNow.Since == acEarlier.Since : Undoes(acNow, acEarlier);
}

// What the members of a party have told of their quests since it came together. Somebody may want to hear of it later.
template <class Step> struct StepLog
{
    static constexpr size_t kMost = 256;

    struct Entry
    {
        std::string Name; // A member may leave and come back under another number.
        Step What;
        // Only the live report path may stamp these. Legacy name matching can
        // still serve its original purpose, but never authorizes a recall.
        uint64_t RecallMembership{}, RecallEpoch{};
    };

    void Add(std::string_view aName, const Step& acStep) noexcept
    {
        // Whoever asks later may be at the next job already, and words about the last one would hand that in as well. So the words for a job
        // end with it, those of the others as soon as somebody has taken on the next one.
        const bool next = acStep.Accepted && acStep.Round;
        std::erase_if(Entries, [&](const Entry& acEntry)
        {
            return acEntry.What.Quest == acStep.Quest && (acEntry.Name == aName ? Undoes(acStep, acEntry.What) : next);
        });
        if (acStep.Loaded)
            return;
        if (Entries.size() >= kMost)
            Entries.erase(Entries.begin());
        Entries.push_back({std::string(aName), acStep});
    }

    // Whether the same member has told something newer of the same quest
    [[nodiscard]] bool HasLater(size_t aEntry) const noexcept
    {
        const Entry& entry = Entries[aEntry];
        return std::any_of(Entries.begin() + aEntry + 1, Entries.end(),
                           [&](const Entry& acLater) { return acLater.Name == entry.Name && acLater.What.Quest == entry.What.Quest; });
    }

    std::vector<Entry> Entries{}; // the oldest one first
};
}
