#pragma once

#include "MissionRecallWire.h"

struct NotifyMissionRecall final : ServerMessage, Gardner::RecallAddress
{
    static constexpr ServerOpcode Opcode = kNotifyMissionRecall;
    NotifyMissionRecall() : ServerMessage(Opcode) {}

    [[nodiscard]] bool Valid() const noexcept { return Addressed() && Single(Step); }

    void SerializeRaw(Writer& aWriter) const noexcept override
    {
        if (!Valid())
        {
            aWriter.WriteBits(0, 64);
            return;
        }
        WriteAddress(aWriter);
        WriteForm(aWriter, Step.Quest);
        WriteForm(aWriter, Step.Speaker);
        aWriter.WriteBits(Step.Since.front(), 16);
        aWriter.WriteBits(Step.Before.size(), 8);
        for (const uint16_t stage : Step.Before)
            aWriter.WriteBits(stage, 16);
    }

    void DeserializeRaw(Reader& aReader) noexcept override
    {
        ServerMessage::DeserializeRaw(aReader);
        *this = {};
        NotifyMissionRecall pending;
        uint16_t stage{};
        uint64_t count{};
        if (!pending.ReadAddress(aReader) || !ReadForm(aReader, pending.Step.Quest) || !ReadForm(aReader, pending.Step.Speaker) ||
            !Read(aReader, stage, 16) || !stage || !Read(aReader, count, 8) || count > Gardner::QuestStep::kMost)
            return;
        pending.Step.Since.push_back(stage);
        pending.Step.Before.resize(static_cast<size_t>(count));
        for (auto& previous : pending.Step.Before)
            if (!Read(aReader, previous, 16))
                return;
        if (pending.Valid())
            *this = std::move(pending);
    }

    bool operator==(const NotifyMissionRecall& acRhs) const noexcept
    {
        return RecallAddress::operator==(acRhs) && GetOpcode() == acRhs.GetOpcode() && Step == acRhs.Step;
    }

    Gardner::QuestStep Step{};
};
