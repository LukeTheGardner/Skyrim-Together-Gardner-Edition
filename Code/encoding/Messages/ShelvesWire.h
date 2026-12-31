#pragma once

#include "Message.h"
#include <Structs/GameId.h>
#include <algorithm>

namespace Gardner
{
// The books on the shelves at home, or the question for them. A home is only listed if its owner has been there since they loaded
// their save. Nobody can change anything with this.
struct ShelfNews
{
    static constexpr size_t kMostHomes = 12, kMostShelves = 40, kMostBooks = 18;
    static constexpr uint32_t kMostCopies = 999;

    struct Books
    {
        GameId Id{};
        uint32_t Count{};
        bool operator==(const Books&) const noexcept = default;
    };
    using Shelf = TiltedPhoques::Vector<Books>;
    struct Home
    {
        GameId Cell{};
        TiltedPhoques::Vector<Shelf> Shelves{};
        bool operator==(const Home&) const noexcept = default;
    };

    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
    {
        Serialization::WriteVarInt(aWriter, Player);
        Serialization::WriteBool(aWriter, Asks);
        Serialization::WriteVarInt(aWriter, Homes.size());
        for (const auto& home : Homes)
        {
            home.Cell.Serialize(aWriter);
            Serialization::WriteVarInt(aWriter, home.Shelves.size());
            for (const auto& shelf : home.Shelves)
            {
                Serialization::WriteVarInt(aWriter, shelf.size());
                for (const auto& books : shelf)
                {
                    books.Id.Serialize(aWriter);
                    Serialization::WriteVarInt(aWriter, books.Count);
                }
            }
        }
    }

    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
    {
        Player = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
        Asks = Serialization::ReadBool(aReader);
        Homes.clear();
        // Nothing behind a list that is too long can be trusted.
        const auto begin = [&](auto& arList, const size_t aMost)
        {
            const uint64_t size = Serialization::ReadVarInt(aReader);
            m_broken = m_broken || size > aMost;
            arList.resize(m_broken ? 0 : size);
        };
        m_broken = false;
        begin(Homes, kMostHomes);
        for (size_t i = 0; i < Homes.size() && !m_broken; ++i)
        {
            Homes[i].Cell.Deserialize(aReader);
            begin(Homes[i].Shelves, kMostShelves);
            for (size_t j = 0; j < Homes[i].Shelves.size() && !m_broken; ++j)
            {
                begin(Homes[i].Shelves[j], kMostBooks);
                for (auto& books : Homes[i].Shelves[j])
                {
                    books.Id.Deserialize(aReader);
                    books.Count = static_cast<uint32_t>(std::clamp<uint64_t>(Serialization::ReadVarInt(aReader), 1, kMostCopies));
                }
            }
        }
        if (m_broken)
            Homes.clear();
    }

    [[nodiscard]] bool Valid() const noexcept
    {
        return !m_broken && Player && (!Asks || Homes.empty()) && Homes.size() <= kMostHomes && std::ranges::all_of(Homes, [](const Home& acHome)
        {
            return acHome.Cell && acHome.Shelves.size() <= kMostShelves && std::ranges::all_of(acHome.Shelves, [](const Shelf& acShelf)
            {
                return acShelf.size() <= kMostBooks && std::ranges::all_of(acShelf, [](const Books& acBooks) { return acBooks.Id && acBooks.Count; });
            });
        });
    }

    bool operator==(const ShelfNews&) const noexcept = default;

    uint32_t Player{}; // to whom it goes, or from whom it comes
    bool Asks{};
    TiltedPhoques::Vector<Home> Homes{};

private:
    bool m_broken{};
};
}
