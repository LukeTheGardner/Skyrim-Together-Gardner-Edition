#pragma once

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
}
