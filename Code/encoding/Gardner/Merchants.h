#pragma once

#include <Gardner/GeneratedKeepers.h>
#include <Gardner/GeneratedMerchants.h>
#include <algorithm>
#include <iterator>

namespace Gardner
{
// Every player trades with their own merchants. The game refills such a chest without telling anybody, so the lists of two games
// never agree for long. A chest that a mod brings along is not known here. It is noticed as soon as somebody trades from it.
inline bool MerchantChest(uint32_t aReference) noexcept
{
    return std::binary_search(std::begin(MerchantChests), std::end(MerchantChests), aReference);
}

// The game never refills these kinds of containers, so they are where players store things. A friend who found them empty as well
// would share them from then on and take what was put away. A kind that a mod brings along is not known here.
inline bool KeepsItsThings(uint32_t aBase) noexcept
{
    return std::binary_search(std::begin(Keepers), std::end(Keepers), aBase);
}
}
