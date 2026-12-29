#pragma once

#include "Message.h"
#include <Gardner/Boss.h>

namespace Gardner
{
inline void WriteBossWound(TiltedPhoques::Buffer::Writer& aWriter, const BossWound& acWound) noexcept
{
    Serialization::WriteVarInt(aWriter, acWound.Fight);
    Serialization::WriteFloat(aWriter, acWound.Share);
}

inline void ReadBossWound(TiltedPhoques::Buffer::Reader& aReader, BossWound& aWound) noexcept
{
    aWound.Fight = static_cast<uint8_t>(std::min<uint64_t>(Serialization::ReadVarInt(aReader), 0xFF));
    aWound.Share = Serialization::ReadFloat(aReader);
}
}
