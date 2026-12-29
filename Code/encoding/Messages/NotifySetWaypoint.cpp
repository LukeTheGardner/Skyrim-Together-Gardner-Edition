#include <Messages/NotifySetWaypoint.h>
#include <TiltedCore/Serialization.hpp>

void NotifySetWaypoint::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Membership);
    Serialization::WriteVarInt(aWriter, Sequence);
    Serialization::WriteVarInt(aWriter, Acknowledged);
    Serialization::WriteVarInt(aWriter, Tick);
    for (const auto& peer : Peers)
    {
        Serialization::WriteVarInt(aWriter, peer.Player);
        if (!peer.Player)
            continue;
        Serialization::WriteVarInt(aWriter, peer.Membership);
        Serialization::WriteVarInt(aWriter, peer.Slot);
        Serialization::WriteVarInt(aWriter, peer.Sample);
        for (auto* point : {&peer.Pin, &peer.Live})
        {
            point->Space.Serialize(aWriter);
            if (point->Space)
            {
                Serialization::WriteBool(aWriter, point->Interior);
                point->Position.Serialize(aWriter);
            }
        }
    }
}

void NotifySetWaypoint::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);
    Membership = Serialization::ReadVarInt(aReader);
    Sequence = Serialization::ReadVarInt(aReader);
    Acknowledged = Serialization::ReadVarInt(aReader);
    Tick = Serialization::ReadVarInt(aReader);
    Peers = {};
    for (auto& peer : Peers)
    {
        peer.Player = static_cast<uint32_t>(Serialization::ReadVarInt(aReader));
        if (!peer.Player)
            continue;
        peer.Membership = Serialization::ReadVarInt(aReader);
        peer.Slot = static_cast<uint32_t>(Serialization::ReadVarInt(aReader));
        peer.Sample = Serialization::ReadVarInt(aReader);
        for (auto* point : {&peer.Pin, &peer.Live})
        {
            point->Space.Deserialize(aReader);
            if (point->Space)
            {
                point->Interior = Serialization::ReadBool(aReader);
                point->Position.Deserialize(aReader);
            }
        }
    }
}
