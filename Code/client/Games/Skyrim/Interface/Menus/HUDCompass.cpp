#include <Interface/Menus/HUDCompass.h>
#include <Interface/GFxMovie.h>
#include <Interface/UI.h>
#include <Gardner/Compass.h>

namespace
{
constexpr char kBase[] = "_root.HUDMovieBaseInstance.";
constexpr char kStrip[] = "_root.HUDMovieBaseInstance.CompassShoutMeterHolder.Compass.DirectionRect";

GFxValue Number(const double aValue) noexcept
{
    GFxValue value{};
    value.type = GFxValue::kNumber;
    value.value.number = aValue;
    return value;
}

// Only for as long as the text exists
GFxValue Text(const char* acpText) noexcept
{
    GFxValue value{};
    value.type = GFxValue::kString;
    value.value.pString = acpText;
    return value;
}

std::optional<double> Read(const GFxMovie& acMovie, const std::string& acPath) noexcept
{
    GFxValue value{};
    if (!acMovie.GetVariable(&value, acPath.c_str()) || value.GetType() != GFxValue::kNumber || !std::isfinite(value.value.number))
        return std::nullopt;
    return value.value.number;
}

void Put(GFxMovie& aMovie, const std::string& acPath, const double aValue) noexcept
{
    aMovie.SetVariable(acPath.c_str(), Number(aValue), 0);
}

void Call(GFxMovie& aMovie, const std::string& acMethod, std::initializer_list<GFxValue> aArguments) noexcept
{
    aMovie.Invoke(acMethod.c_str(), nullptr, aArguments.begin(), static_cast<uint32_t>(aArguments.size()));
}

void Disc(GFxMovie& aMovie, const std::string& acClip, const uint32_t aColor, const double aRadius) noexcept
{
    // Eight arcs. The point between two of them lies a little outside the circle.
    constexpr double cStep = 3.14159265358979 / 4.;
    const double outside = aRadius / std::cos(cStep / 2.);
    Call(aMovie, acClip + ".beginFill", {Number(aColor), Number(100.)});
    Call(aMovie, acClip + ".moveTo", {Number(aRadius), Number(0.)});
    for (int i = 1; i <= 8; ++i)
        Call(aMovie, acClip + ".curveTo", {Number(outside * std::cos((i - .5) * cStep)), Number(outside * std::sin((i - .5) * cStep)),
                                           Number(aRadius * std::cos(i * cStep)), Number(aRadius * std::sin(i * cStep))});
    Call(aMovie, acClip + ".endFill", {});
}
}

bool HUDCompass::Show(const std::array<std::optional<Dot>, 2>& acDots) noexcept
{
    static const BSFixedString name("HUD Menu");
    auto* pUI = UI::Get();
    auto* pMenu = pUI && pUI->GetMenuOpen(name) ? pUI->FindMenuByName(name) : nullptr;
    auto* pMovie = pMenu ? static_cast<GFxMovie*>(pMenu->uiMovie) : nullptr;
    if (!pMovie || !pMovie->IsAvailable(kStrip))
        return false;

    const std::string base(kBase), strip(kStrip);
    const auto north = Read(*pMovie, base + "CompassZeroX"), turn = Read(*pMovie, base + "CompassThreeSixtyX"), now = Read(*pMovie, strip + "._x"),
               window = Read(*pMovie, base + "CompassShoutMeterHolder.Compass.CompassMask_mc._width");
    const Gardner::PartyMap::Strip known{north.value_or(0.), turn.value_or(0.), now.value_or(0.), window.value_or(0.)};
    const bool usable = north && turn && now && window && known.Valid();

    for (size_t i = 0; i < acDots.size(); ++i)
    {
        const std::string own = "GardnerFriend" + std::to_string(i), clip = strip + "." + own;
        const bool shown = usable && acDots[i];
        // The game can make its interface anew, and then the dots are gone.
        if (!pMovie->IsAvailable(clip.c_str()))
        {
            if (!shown)
                continue;
            Call(*pMovie, strip + ".createEmptyMovieClip", {Text(own.c_str()), Number(5000. + static_cast<double>(i))});
            if (!pMovie->IsAvailable(clip.c_str()))
                return false;
            Disc(*pMovie, clip, 0xFFFFFF, 5.6);
            Disc(*pMovie, clip, Gardner::PartyMap::FriendColors[i], 4.2);
        }
        if (shown)
            Put(*pMovie, clip + "._x", known.Place(acDots[i]->Heading));
        Put(*pMovie, clip + "._alpha", !shown ? 0. : acDots[i]->Faded ? 45. : 100.);
    }
    return usable;
}
