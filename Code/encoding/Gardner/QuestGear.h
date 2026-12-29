#pragma once

#include <Gardner/GeneratedQuestGear.h>
#include <algorithm>
#include <iterator>

namespace Gardner
{
// A dragon priest wears the only mask of its kind, and a quest wants all of them. Both players take their own one from the body
// or the chest, so that the slower one can still end that quest. The numbers are those of the running game.
inline bool QuestGear(uint32_t aBase) noexcept
{
    return std::binary_search(std::begin(QuestGears), std::end(QuestGears), aBase);
}
}
