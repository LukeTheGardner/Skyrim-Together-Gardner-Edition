#pragma once

#include "Message.h"
#include <Structs/GameId.h>

// A paused owner remains responsible until a nearby party peer confirms
// exactly the same scene on the same placed reference and generation.
enum class SceneIntent : uint8_t
{
    Offer,
    Accept,
    Withdraw
};

struct SceneKey
{
    uint32_t Actor{};
    uint32_t Epoch{};
    uint32_t Sequence{};
    GameId Scene{};
    uint32_t Phase{};

    bool operator==(const SceneKey&) const noexcept = default;
    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;
    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;
};

struct RequestSceneHandoff final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestSceneHandoff;
    RequestSceneHandoff() : ClientMessage(Opcode) {}

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;
    bool operator==(const RequestSceneHandoff& acOther) const noexcept { return Intent == acOther.Intent && Key == acOther.Key; }
    SceneIntent Intent{};
    SceneKey Key{};
};

struct NotifySceneOffer final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifySceneOffer;
    NotifySceneOffer() : ServerMessage(Opcode) {}

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;
    bool operator==(const NotifySceneOffer& acOther) const noexcept { return Key == acOther.Key; }
    SceneKey Key{};
};
