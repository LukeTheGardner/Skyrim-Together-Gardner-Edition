#include <Structs/ActorValues.h>
#include <Gardner/ActorValuePolicy.h>

namespace Policy = Gardner::ActorValuePolicy;

bool ActorValues::Valid() const noexcept
{
    return m_decoded && Policy::Valid(ActorValuesList) && Policy::Valid(ActorMaxValuesList);
}

bool ActorValues::operator==(const ActorValues& acRhs) const noexcept
{
    return m_decoded == acRhs.m_decoded && ActorValuesList == acRhs.ActorValuesList &&
           ActorMaxValuesList == acRhs.ActorMaxValuesList;
}

bool ActorValues::operator!=(const ActorValues& acRhs) const noexcept
{
    return !this->operator==(acRhs);
}

void ActorValues::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    if (!Valid())
    {
        TiltedPhoques::Serialization::WriteVarInt(aWriter, Policy::Count + 1);
        return;
    }
    Policy::Write(aWriter, ActorValuesList);
    Policy::Write(aWriter, ActorMaxValuesList);
}

void ActorValues::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ActorValuesList.clear();
    ActorMaxValuesList.clear();
    m_decoded = Policy::Read(aReader, ActorValuesList) && Policy::Read(aReader, ActorMaxValuesList);
    if (!m_decoded)
    {
        ActorValuesList.clear();
        ActorMaxValuesList.clear();
    }
}
