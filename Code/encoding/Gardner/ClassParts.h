#pragma once

#include <cstdint>
#include <cstring>
#include <optional>

namespace Gardner
{
// Where the parent with this name begins in an object whose class has several parents. The answer comes from the description that
// Visual C++ keeps of every class with virtual functions, the one behind dynamic_cast. So it fits every version of the game, and a
// parent that is not there has no place.
inline std::optional<uint32_t> PlaceOfParent(const void* apObject, const char* acpName) noexcept
{
    struct Locator
    {
        uint32_t Signature, Place, Constructor;
        int32_t Type, Family, Self;
    };
    struct Family
    {
        uint32_t Signature, Attributes, Count;
        int32_t Parents;
    };
    struct Parent
    {
        int32_t Type;
        uint32_t Contained;
        int32_t Place, VirtualTable, VirtualPlace;
    };
    constexpr uintptr_t kNear = 0x40000000; // both lie in the same program
    constexpr uint32_t kMany = 1024;
    constexpr size_t kName = 2 * sizeof(void*);

    const auto* pTable = apObject ? *static_cast<const uintptr_t* const*>(apObject) : nullptr;
    if (!pTable)
        return std::nullopt;
    const auto table = reinterpret_cast<uintptr_t>(pTable), locator = pTable[-1];
    if (!locator || locator % alignof(Locator) || (locator > table ? locator - table : table - locator) > kNear)
        return std::nullopt;
    const auto* pLocator = reinterpret_cast<const Locator*>(locator);
    if (pLocator->Signature != 1 || pLocator->Place != 0)
        return std::nullopt;

    const uintptr_t program = locator - pLocator->Self;
    const auto* pFamily = reinterpret_cast<const Family*>(program + pLocator->Family);
    const auto* pParents = reinterpret_cast<const int32_t*>(program + pFamily->Parents);
    for (uint32_t i = 0; i < pFamily->Count && i < kMany; ++i)
    {
        const auto* pParent = reinterpret_cast<const Parent*>(program + pParents[i]);
        if (pParent->VirtualTable == -1 && std::strcmp(reinterpret_cast<const char*>(program + pParent->Type + kName), acpName) == 0)
            return static_cast<uint32_t>(pParent->Place);
    }
    return std::nullopt;
}
}
