#pragma once

#include "Message.h"
#include <Structs/GameId.h>
#include <algorithm>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace Gardner
{
// A row is a complete observation of one local quest. An omitted row says nothing.
// These values carry no entitlement to a quest update, a reward or a decision.
struct MissionRow
{
    static constexpr size_t kMaxDone = 256;
    static constexpr size_t kMaxGoals = 64;
    static constexpr uint32_t kFlagMask = 0x7F;

    GameId Quest{};
    uint16_t Current{};
    uint32_t Round{};
    uint32_t Flags{};
    TiltedPhoques::Vector<uint16_t> Done{};
    TiltedPhoques::Vector<uint16_t> Goals{};

    bool operator==(const MissionRow&) const noexcept = default;

    [[nodiscard]] bool Valid() const noexcept
    {
        const auto ordered = [](const auto& acValues)
        {
            return std::adjacent_find(acValues.begin(), acValues.end(), [](uint16_t a, uint16_t b) { return a >= b; }) == acValues.end();
        };
        // Match PluginTable's persistent server slots. A temporary form is local to a process.
        return Quest.BaseId && Quest.ModId <= 0xFFFFu && Quest.BaseId <= 0xFFFFFFu && Flags <= kFlagMask &&
               Done.size() <= kMaxDone && Goals.size() <= kMaxGoals && ordered(Done) && ordered(Goals);
    }
};

struct MissionFrame
{
    static constexpr size_t kMaxRows = 12;
    static constexpr uint64_t kMaxAge = 2600;
    static constexpr uint64_t kMaxLead = 1000;

    uint64_t Membership{}; // sender's party membership, checked on the server
    uint64_t Epoch{};      // increases on save change within that membership
    uint64_t Sequence{};   // increases for each page in that epoch
    uint64_t Observed{};   // synchronized server clock, in milliseconds
    TiltedPhoques::Vector<MissionRow> Rows{};

    bool operator==(const MissionFrame&) const noexcept = default;

    // Check the original observation on both hops. Queueing never renews a sample.
    [[nodiscard]] static bool Timely(uint64_t aNow, uint64_t aObserved) noexcept
    {
        if (!aNow || !aObserved)
            return false;
        return aObserved > aNow ? aObserved - aNow <= kMaxLead : aNow - aObserved <= kMaxAge;
    }

    [[nodiscard]] bool Timely(uint64_t aNow) const noexcept { return Timely(aNow, Observed); }

    [[nodiscard]] bool Valid() const noexcept
    {
        if (!Membership || !Epoch || !Sequence || !Observed || Rows.empty() || Rows.size() > kMaxRows)
            return false;
        for (auto it = Rows.begin(); it != Rows.end(); ++it)
            if (!it->Valid() || std::any_of(Rows.begin(), it, [&](const MissionRow& acRow) { return acRow.Quest == it->Quest; }))
                return false;
        return true;
    }

    // Exact frame bytes, excluding the outer opcode and notification envelope.
    [[nodiscard]] size_t PayloadBytes() const noexcept
    {
        size_t bytes = 33;
        for (const auto& row : Rows)
            bytes += 15 + 2 * (row.Done.size() + row.Goals.size());
        return bytes;
    }

    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
    {
        if (!Valid())
        {
            aWriter.WriteBits(0, 8);
            return;
        }
        aWriter.WriteBits(Rows.size(), 8);
        aWriter.WriteBits(Membership, 64);
        aWriter.WriteBits(Epoch, 64);
        aWriter.WriteBits(Sequence, 64);
        aWriter.WriteBits(Observed, 64);
        for (const auto& row : Rows)
        {
            aWriter.WriteBits(row.Quest.BaseId, 24);
            aWriter.WriteBits(row.Quest.ModId, 16);
            aWriter.WriteBits(row.Current, 16);
            aWriter.WriteBits(row.Round, 32);
            aWriter.WriteBits(row.Flags, 8);
            aWriter.WriteBits(row.Done.size(), 16);
            aWriter.WriteBits(row.Goals.size(), 8);
            for (const uint16_t step : row.Done)
                aWriter.WriteBits(step, 16);
            for (const uint16_t goal : row.Goals)
                aWriter.WriteBits(goal, 16);
        }
    }

    // Decode atomically. A truncated or malformed packet cannot leave a plausible partial snapshot.
    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
    {
        *this = {};
        MissionFrame pending;
        uint64_t count{};
        if (!aReader.ReadBits(count, 8) || !count || count > kMaxRows ||
            !aReader.ReadBits(pending.Membership, 64) || !aReader.ReadBits(pending.Epoch, 64) || !aReader.ReadBits(pending.Sequence, 64) ||
            !aReader.ReadBits(pending.Observed, 64))
            return;
        const auto read = [&](auto& aField, size_t aBits)
        {
            uint64_t value{};
            if (!aReader.ReadBits(value, aBits))
                return false;
            aField = static_cast<std::remove_reference_t<decltype(aField)>>(value);
            return true;
        };
        pending.Rows.resize(static_cast<size_t>(count));
        for (auto& row : pending.Rows)
        {
            uint64_t steps{}, goals{};
            if (!read(row.Quest.BaseId, 24) || !read(row.Quest.ModId, 16) || !read(row.Current, 16) ||
                !read(row.Round, 32) || !read(row.Flags, 8) || !aReader.ReadBits(steps, 16) || steps > MissionRow::kMaxDone ||
                !aReader.ReadBits(goals, 8) || goals > MissionRow::kMaxGoals)
                return;
            row.Done.resize(static_cast<size_t>(steps));
            row.Goals.resize(static_cast<size_t>(goals));
            for (auto& step : row.Done)
                if (!read(step, 16))
                    return;
            for (auto& goal : row.Goals)
                if (!read(goal, 16))
                    return;
        }
        if (pending.Valid())
            *this = std::move(pending);
    }
};
}
