#pragma once
#include "Message.h"
#include <Gardner/Ride.h>

struct RequestRideSeat final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestRideSeat;
    RequestRideSeat() : ClientMessage(Opcode) {}
    Gardner::RideOp Op{};
    Gardner::Seat Seat{};
    uint64_t Sequence{};
    void SerializeRaw(TiltedPhoques::Buffer::Writer& out) const noexcept override
    {
        out.WriteBits(static_cast<uint8_t>(Op), 8);
        for (auto value : {Sequence, Seat.Id, Seat.DriverMember, Seat.PassengerMember})
            out.WriteBits(value, 64);
        for (auto value : {Seat.Horse, Seat.Authority, Seat.Driver, Seat.DriverActor, Seat.DriverEpoch,
                           Seat.Passenger, Seat.PassengerActor, Seat.PassengerEpoch})
            out.WriteBits(value, 32);
    }
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& in) noexcept override
    {
        ClientMessage::DeserializeRaw(in);
        uint64_t value{};
        in.ReadBits(value, 8);
        Op = static_cast<Gardner::RideOp>(value);
        for (auto* field : {&Sequence, &Seat.Id, &Seat.DriverMember, &Seat.PassengerMember})
            in.ReadBits(*field, 64);
        for (auto* field : {&Seat.Horse, &Seat.Authority, &Seat.Driver, &Seat.DriverActor, &Seat.DriverEpoch,
                            &Seat.Passenger, &Seat.PassengerActor, &Seat.PassengerEpoch})
        {
            in.ReadBits(value, 32);
            *field = static_cast<uint32_t>(value);
        }
    }
    bool operator==(const RequestRideSeat& rhs) const noexcept { return Sequence == rhs.Sequence && Op == rhs.Op && Seat == rhs.Seat; }
};
