#pragma once

#include "Message.h"
#include <Gardner/Need.h>

// Everybody whom this player's save can't leave to others right now, by server number. Whoever is missing is not needed.
// It also says whom the NPCs that this game runs attack, which copies go for this player, and who of its own ones travels with them.
struct RequestNpcNeeds final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestNpcNeeds;

    RequestNpcNeeds()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestNpcNeeds& acRhs) const noexcept
    {
        return Needs == acRhs.Needs && Errands == acRhs.Errands && Attacks == acRhs.Attacks && Facing == acRhs.Facing && Along == acRhs.Along && GetOpcode() == acRhs.GetOpcode();
    }

    TiltedPhoques::Map<uint32_t, Gardner::Need> Needs{};
    // What this save's quests want of some of them. For everybody else only their own one will do.
    TiltedPhoques::Map<uint32_t, Gardner::Errand> Errands{};
    TiltedPhoques::Map<uint32_t, uint32_t> Attacks{};
    // Whom one of them fights at this moment, if that is somebody else. Attacks only follows after ten seconds, so that nobody changes
    // hands with every blow.
    TiltedPhoques::Map<uint32_t, uint32_t> Facing{};
    TiltedPhoques::Set<uint32_t> Along{};
};
