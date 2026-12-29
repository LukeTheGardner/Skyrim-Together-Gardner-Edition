#include "Sky.h"

#include <Events/WeatherHeldEvent.h>
#include <Forms/TESWeather.h>
#include <Games/Overrides.h>
#include <World.h>

TP_THIS_FUNCTION(TSetWeather, void, Sky, TESWeather* apWeather, bool abOverride, bool abAccelerate);
TP_THIS_FUNCTION(TForceWeather, void, Sky, TESWeather* apWeather, bool abOverride);

static TSetWeather* RealSetWeather = nullptr;
static TForceWeather* RealForceWeather = nullptr;

Sky* Sky::Get() noexcept
{
    using SkyGet = Sky*(__fastcall)();

    POINTER_SKYRIMSE(SkyGet, skyGet, 13878);

    return skyGet.Get()();
}

// A weather that is held stays until somebody lets go of it, also in the save, and it takes the place of one that a quest holds.
void Sky::SetWeather(TESWeather* apWeather) noexcept
{
    TiltedPhoques::ThisCall(RealSetWeather, this, apWeather, false, true);
}

void Sky::ForceWeather(TESWeather* apWeather, bool aHold) noexcept
{
    ScopedWeatherOverride _;
    TiltedPhoques::ThisCall(RealForceWeather, this, apWeather, aHold);
}

void Sky::ReleaseWeatherOverride() noexcept
{
    TP_THIS_FUNCTION(TReleaseWeatherOverride, void, Sky);
    POINTER_SKYRIMSE(TReleaseWeatherOverride, releaseWeatherOverride, 26244);

    TiltedPhoques::ThisCall(releaseWeatherOverride, this);
}

void Sky::ResetWeather() noexcept
{
    TP_THIS_FUNCTION(TResetWeather, void, Sky);
    POINTER_SKYRIMSE(TResetWeather, resetWeather, 26242);

    TiltedPhoques::ThisCall(resetWeather, this);
}

TESWeather* Sky::GetWeather() const noexcept
{
    return pCurrentWeather;
}

// The game changes its weather without these calls. The script of a quest, a scene or a shout holds one until it lets go of it.
static void ReportHeldWeather(const Sky* apSky, const TESWeather* apWeather, bool abOverride) noexcept
{
    // Nobody knows whether one of the game's two functions uses the other.
    if (ScopedWeatherOverride::IsOverriden())
        return;
    // The map has a weather of its own and then brings back the one before. No script runs meanwhile.
    const auto isMap = [](const TESWeather* apChecked) { return apChecked && apChecked->formID == 0xA6858; };
    if (abOverride && apWeather && !isMap(apWeather) && !isMap(apSky->GetWeather()))
        World::Get().GetRunner().Trigger(WeatherHeldEvent(apWeather->formID));
}

void TP_MAKE_THISCALL(HookSetWeather, Sky, TESWeather* apWeather, bool abOverride, bool abAccelerate)
{
#if 0
    spdlog::debug("Set weather form id: {:X}, override: {}, accelerate: {}", apWeather ? apWeather->formID : 0, abOverride, abAccelerate);

    if (!Sky::s_shouldUpdateWeather)
        return;
#endif

    ReportHeldWeather(apThis, apWeather, abOverride);
    TiltedPhoques::ThisCall(RealSetWeather, apThis, apWeather, abOverride, abAccelerate);
}

void TP_MAKE_THISCALL(HookForceWeather, Sky, TESWeather* apWeather, bool abOverride)
{
#if 0
    spdlog::debug("Force weather form id: {:X}, override: {}", apWeather ? apWeather->formID : 0, abOverride);

    if (!Sky::s_shouldUpdateWeather)
        return;
#endif

    ReportHeldWeather(apThis, apWeather, abOverride);
    TiltedPhoques::ThisCall(RealForceWeather, apThis, apWeather, abOverride);
}

TP_THIS_FUNCTION(TUpdateWeather, void, Sky);
static TUpdateWeather* RealUpdateWeather = nullptr;

void TP_MAKE_THISCALL(HookUpdateWeather, Sky)
{
#if 0
    if (!Sky::s_shouldUpdateWeather)
        return;
#endif

    TiltedPhoques::ThisCall(RealUpdateWeather, apThis);
}

static TiltedPhoques::Initializer s_skyHooks(
    []()
    {
        POINTER_SKYRIMSE(TSetWeather, setWeather, 26241);
        POINTER_SKYRIMSE(TForceWeather, forceWeather, 26243);
        POINTER_SKYRIMSE(TUpdateWeather, updateWeather, 26231);

        RealSetWeather = setWeather.Get();
        RealForceWeather = forceWeather.Get();
        RealUpdateWeather = updateWeather.Get();

        TP_HOOK(&RealSetWeather, HookSetWeather);
        TP_HOOK(&RealForceWeather, HookForceWeather);
        TP_HOOK(&RealUpdateWeather, HookUpdateWeather);
    });
