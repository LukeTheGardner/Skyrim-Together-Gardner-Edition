#pragma once

#include <Forms/TESGlobal.h>

struct TimeData
{
    static TimeData* Get() noexcept;

    char pad0[0x8];            // 0x0000
    TESGlobal* GameYear;       // 0x0008
    TESGlobal* GameMonth;      // 0x0010
    TESGlobal* GameDay;        // 0x0018
    TESGlobal* GameHour;       // 0x0020
    TESGlobal* GameDaysPassed; // 0x0028
    TESGlobal* TimeScale;      // 0x0030
    uint32_t MidnightsPassed;  // 0x0038 whole days in GameDaysPassed
    float rawDaysPassed;       // 0x003C
    char pad_40[0x88];         // 0x0040
};

static_assert(offsetof(TimeData, GameDaysPassed) == 0x28);
static_assert(offsetof(TimeData, MidnightsPassed) == 0x38);
static_assert(offsetof(TimeData, rawDaysPassed) == 0x3C);
