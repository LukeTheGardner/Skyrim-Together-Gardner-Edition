#pragma once

#include <array>
#include <cstdint>

// One unit per side, named by its form number in the base game. Gardner::TradeBase accepts only the
// closed list of plain items. There is no quantity, item metadata or operation capable of modifying a bag.
enum class TradeItem : uint32_t { Empty };
enum class TradeAction : uint8_t { None, Invite, Accept, Edit, Confirm, Cancel, Status };
enum class TradePhase : uint8_t { None, Invited, Open, Agreed, Cancelled, Expired, Unavailable };

struct TradeOffer
{
    uint64_t Id{};
    uint32_t Revision{};
    std::array<uint32_t, 2> Players{};
    std::array<uint64_t, 2> Members{};
    std::array<TradeItem, 2> Items{};

    bool operator==(const TradeOffer&) const noexcept = default;
    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;
    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;
};
