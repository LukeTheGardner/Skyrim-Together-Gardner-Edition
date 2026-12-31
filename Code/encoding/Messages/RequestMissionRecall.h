#pragma once

#include "MissionRecallWire.h"

struct RequestMissionRecall final : ClientMessage, Gardner::RecallAddress
{
    static constexpr ClientOpcode Opcode = kRequestMissionRecall;
    RequestMissionRecall() : ClientMessage(Opcode) {}

    [[nodiscard]] bool Valid() const noexcept { return Addressed() && Persistent(Quest) && Stage; }

    void SerializeRaw(Writer& aWriter) const noexcept override
    {
        if (!Valid())
        {
            aWriter.WriteBits(0, 64);
            return;
        }
        WriteAddress(aWriter);
        WriteForm(aWriter, Quest);
        aWriter.WriteBits(Stage, 16);
    }

    void DeserializeRaw(Reader& aReader) noexcept override
    {
        ClientMessage::DeserializeRaw(aReader);
        *this = {};
        RequestMissionRecall pending;
        if (pending.ReadAddress(aReader) && ReadForm(aReader, pending.Quest) &&
            Read(aReader, pending.Stage, 16) && pending.Valid())
            *this = pending;
    }

    bool operator==(const RequestMissionRecall& acRhs) const noexcept
    {
        return RecallAddress::operator==(acRhs) && GetOpcode() == acRhs.GetOpcode() && Quest == acRhs.Quest && Stage == acRhs.Stage;
    }

    GameId Quest{};
    uint16_t Stage{};
};
