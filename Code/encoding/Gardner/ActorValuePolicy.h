#pragma once

#include <Gardner/Combat.h>
#include <TiltedCore/Serialization.hpp>
#include <cmath>
#include <cstdint>

namespace Gardner::ActorValuePolicy
{
inline constexpr uint32_t Count = 164;
using List = TiltedPhoques::Map<uint32_t, float>;

inline bool Valid(const List& values) noexcept
{
    if (values.size() > Count)
        return false;
    for (const auto& [key, value] : values)
        if (key >= Count || !std::isfinite(value))
            return false;
    return true;
}

// All entry points that carry one of these maps must drop an invalid
// enclosing message before it can change ownership or apply any inventory.
template <class Message>
bool Decoded(const Message& message) noexcept
{
    if constexpr (requires { message.ValuesDecoded; })
        return message.ValuesDecoded;
    else if constexpr (requires { message.CurrentActorData.InitialActorValues.Valid(); })
        return message.CurrentActorData.InitialActorValues.Valid();
    else if constexpr (requires { message.InitialActorValues.Valid(); })
        return message.InitialActorValues.Valid();
    else if constexpr (requires { message.AllActorValues.Valid(); })
        return message.AllActorValues.Valid();
    else
        return true;
}

// The existing serializer has no error return. An impossible count rejects
// the entire enclosing message without substituting a valid empty sample.
inline void Write(TiltedPhoques::Buffer::Writer& writer, const List& values) noexcept
{
    using TiltedPhoques::Serialization;
    if (!Valid(values))
    {
        Serialization::WriteVarInt(writer, Count + 1);
        return;
    }
    Serialization::WriteVarInt(writer, values.size());
    for (const auto& [key, value] : values)
    {
        Serialization::WriteVarInt(writer, key);
        Serialization::WriteFloat(writer, value);
    }
}

inline bool Read(TiltedPhoques::Buffer::Reader& reader, List& values) noexcept
{
    using TiltedPhoques::Serialization;
    values.clear();
    List pending;
    const auto readIndex = [&reader](uint64_t& index)
    {
        const auto byte = reader.GetBytePosition();
        const auto bit = reader.GetBitPosition();
        if (reader.Eof())
            return false;
        index = Serialization::ReadVarInt(reader);
        return reader.GetBytePosition() != byte || reader.GetBitPosition() != bit;
    };
    uint64_t count{};
    if (!readIndex(count))
        return false;
    if (count > Count)
        return false;
    for (uint64_t i = 0; i < count; ++i)
    {
        uint64_t key{};
        if (!readIndex(key) || key >= Count)
            return false;
        // Test the actual bit capacity, including the two-bit posture prefix.
        auto probe = reader;
        uint64_t raw{};
        if (!probe.ReadBits(raw, 32))
            return false;
        const float value = Serialization::ReadFloat(reader);
        if (!std::isfinite(value) || !pending.emplace(static_cast<uint32_t>(key), value).second)
            return false;
    }
    // No list brings along what belongs to one save, so the server cannot keep it for a later owner either.
    for (uint32_t key = 0; key < Count; ++key)
        if (LocalDisposition(key))
            pending.erase(key);
    values = std::move(pending);
    return true;
}
}
