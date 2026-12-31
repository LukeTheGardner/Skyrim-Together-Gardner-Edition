#pragma once

#include "MissionSyncWire.h"
#include "QuestStepWire.h"

namespace Gardner
{
// Address a single original report from a named stream. Replies echo the
// requester's address and observation time, so waiting never renews a request.
struct RecallAddress
{
    uint64_t Membership{}, Epoch{}, Nonce{}, PeerMembership{}, PeerEpoch{}, Observed{};
    uint32_t PlayerId{};

    bool operator==(const RecallAddress&) const noexcept = default;

    [[nodiscard]] bool Addressed() const noexcept
    {
        return Membership && Epoch && Nonce && PeerMembership && PeerEpoch && Observed && PlayerId && Membership != PeerMembership;
    }

    [[nodiscard]] bool Timely(uint64_t aNow) const noexcept
    {
        return MissionFrame::Timely(aNow, Observed);
    }

    static bool Persistent(const GameId& acForm) noexcept
    {
        return acForm.BaseId && acForm.BaseId <= 0xFFFFFFu && acForm.ModId <= 0xFFFFu;
    }

    // There is no representation here for acceptance, a new job, a late
    // observation, role targets or multi-stage steps. Never trim one to fit.
    static bool Single(const QuestStep& acStep) noexcept
    {
        return acStep.Valid() && Persistent(acStep.Quest) && Persistent(acStep.Speaker) &&
               !acStep.Loaded && !acStep.Accepted && !acStep.Late && !acStep.Round && acStep.Goals.empty() &&
               acStep.Since.size() == 1 && acStep.Since.front() &&
               !std::binary_search(acStep.Before.begin(), acStep.Before.end(), acStep.Since.front());
    }

protected:
    using Reader = TiltedPhoques::Buffer::Reader;
    using Writer = TiltedPhoques::Buffer::Writer;

    void WriteAddress(Writer& aWriter) const noexcept
    {
        aWriter.WriteBits(Membership, 64);
        aWriter.WriteBits(Epoch, 64);
        aWriter.WriteBits(Nonce, 64);
        aWriter.WriteBits(PeerMembership, 64);
        aWriter.WriteBits(PeerEpoch, 64);
        aWriter.WriteBits(Observed, 64);
        aWriter.WriteBits(PlayerId, 32);
    }

    static void WriteForm(Writer& aWriter, const GameId& acId) noexcept
    {
        aWriter.WriteBits(acId.ModId, 16);
        aWriter.WriteBits(acId.BaseId, 24);
    }

    template <class T> static bool Read(Reader& aReader, T& aField, size_t aBits) noexcept
    {
        uint64_t value{};
        if (!aReader.ReadBits(value, aBits))
            return false;
        aField = static_cast<T>(value);
        return true;
    }

    static bool ReadForm(Reader& aReader, GameId& aId) noexcept
    {
        return Read(aReader, aId.ModId, 16) && Read(aReader, aId.BaseId, 24) && Persistent(aId);
    }

    bool ReadAddress(Reader& aReader) noexcept
    {
        return Read(aReader, Membership, 64) && Read(aReader, Epoch, 64) && Read(aReader, Nonce, 64) &&
               Read(aReader, PeerMembership, 64) && Read(aReader, PeerEpoch, 64) && Read(aReader, Observed, 64) &&
               Read(aReader, PlayerId, 32) && Addressed();
    }
};
}
