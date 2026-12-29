#pragma once

#include "ExtraData.h"

struct ExtraOutfitItem : BSExtraData
{
    inline static constexpr auto eExtraData = ExtraDataType::OutfitItem;

    // The number of the outfit this piece belongs to, not the outfit itself
    uint32_t OutfitId;
    uint32_t Pad;
};

static_assert(sizeof(ExtraOutfitItem) == 0x18);
