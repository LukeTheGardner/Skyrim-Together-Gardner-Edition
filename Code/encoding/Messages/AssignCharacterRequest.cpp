#include <Messages/AssignCharacterRequest.h>

void AssignCharacterRequest::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Cookie);
    ReferenceId.Serialize(aWriter);
    FormId.Serialize(aWriter);
    CellId.Serialize(aWriter);
    WorldSpaceId.Serialize(aWriter);
    Position.Serialize(aWriter);
    Rotation.Serialize(aWriter);
    aWriter.WriteBits(ChangeFlags, 32);
    Serialization::WriteString(aWriter, AppearanceBuffer);
    FactionsContent.Serialize(aWriter);
    LatestAction.GenerateDifferential(ActionEvent{}, aWriter);
    QuestContent.Serialize(aWriter);
    FaceTints.Serialize(aWriter);
    Serialization::WriteBool(aWriter, IsDragon);
    Serialization::WriteBool(aWriter, IsMount);
    Serialization::WriteBool(aWriter, Ridden);
    Serialization::WriteBool(aWriter, IsPlayerSummon);
    CurrentActorData.Serialize(aWriter);
    LeveledNpcPickId.Serialize(aWriter);
    Serialization::WriteBool(aWriter, OrdinaryEncounter);
    aWriter.WriteBits(static_cast<uint8_t>(Need), 3);
    Serialization::WriteVarInt(aWriter, Errand.Task);
    Serialization::WriteBool(aWriter, Errand.Own);
    Serialization::WriteBool(aWriter, Apart);
    Serialization::WriteBool(aWriter, Settled);
    Serialization::WriteBool(aWriter, Returned);
    aWriter.WriteBits(static_cast<uint8_t>(Outlasts), 2);
    MadeFrom.Serialize(aWriter);
    Serialization::WriteBool(aWriter, OldFight);
    Serialization::WriteBool(aWriter, Along);
    Serialization::WriteVarInt(aWriter, HeldFor);
}

void AssignCharacterRequest::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    Cookie = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    ReferenceId.Deserialize(aReader);
    FormId.Deserialize(aReader);
    CellId.Deserialize(aReader);
    WorldSpaceId.Deserialize(aReader);
    Position.Deserialize(aReader);
    Rotation.Deserialize(aReader);

    uint64_t dest = 0;
    aReader.ReadBits(dest, 32);
    ChangeFlags = dest & 0xFFFFFFFF;

    AppearanceBuffer = Serialization::ReadString(aReader);

    FactionsContent = {};
    FactionsContent.Deserialize(aReader);

    LatestAction = ActionEvent{};
    LatestAction.ApplyDifferential(aReader);

    QuestContent.Deserialize(aReader);
    FaceTints.Deserialize(aReader);

    IsDragon = Serialization::ReadBool(aReader);
    IsMount = Serialization::ReadBool(aReader);
    Ridden = Serialization::ReadBool(aReader);
    IsPlayerSummon = Serialization::ReadBool(aReader);

    CurrentActorData.Deserialize(aReader);
    if (!CurrentActorData.InitialActorValues.Valid())
        return;
    LeveledNpcPickId.Deserialize(aReader);
    OrdinaryEncounter = Serialization::ReadBool(aReader);
    Need = Gardner::ReadNeed(aReader);
    Errand.Task = static_cast<uint32_t>(Serialization::ReadVarInt(aReader));
    Errand.Own = Serialization::ReadBool(aReader);
    Apart = Serialization::ReadBool(aReader);
    Settled = Serialization::ReadBool(aReader);
    Returned = Serialization::ReadBool(aReader);
    Outlasts = Gardner::ReadOutlasts(aReader);
    MadeFrom.Deserialize(aReader);
    OldFight = Serialization::ReadBool(aReader);
    Along = Serialization::ReadBool(aReader);
    HeldFor = Serialization::ReadVarInt(aReader);
}
