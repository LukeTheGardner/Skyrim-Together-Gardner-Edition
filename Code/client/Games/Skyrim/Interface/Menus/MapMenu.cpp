
#include <Interface/Menus/MapMenu.h>
#include <Interface/UI.h>
#include <Camera/TESCamera.h>
#include <Forms/TESWorldSpace.h>
#include <Gardner/MapPlaces.h>
#include <NetImmerse/NiCamera.h>

namespace
{
// The same in all versions that CommonLibSSE describes, and both of its branches agree on them. No pointer in here is followed
// before the menu and its camera name the same land, and that one is a land this game knows.
constexpr size_t kSurroundings = 0x3045C;
constexpr size_t kCamera = 0x304A0;
constexpr size_t kCameraLand = kCamera + 0x50;
constexpr size_t kLand = 0x30538;
constexpr size_t kMatrix = 0x110;
constexpr size_t kPort = 0x174;

template <class T> T Read(const void* apFrom, size_t aOffset) noexcept
{
    T value;
    std::memcpy(&value, static_cast<const uint8_t*>(apFrom) + aOffset, sizeof(T));
    return value;
}
}

std::optional<MapMenu::View> MapMenu::GetView(const uint32_t aPlayerWorld) noexcept
{
    namespace PM = Gardner::PartyMap;
    static const BSFixedString name("MapMenu");
    auto* pUI = UI::Get();
    const void* pMenu = pUI && pUI->GetMenuOpen(name) ? pUI->FindMenuByName(name) : nullptr;
    if (!pMenu)
        return std::nullopt;

    const auto* pLand = Read<const TESForm*>(pMenu, kLand);
    if (!pLand || pLand != Read<const TESForm*>(pMenu, kCameraLand))
        return std::nullopt;
    const uint32_t lands[] = {PM::Tamriel, PM::Solstheim, aPlayerWorld, PM::LandOf(aPlayerWorld)};
    const auto shown = std::find_if(std::begin(lands), std::end(lands), [&](uint32_t aId) { return aId && TESForm::GetById(aId) == pLand; });
    if (shown == std::end(lands) || Read<uint8_t>(pMenu, kSurroundings))
        return std::nullopt;

    auto* pMapCamera = reinterpret_cast<TESCamera*>(reinterpret_cast<uintptr_t>(pMenu) + kCamera);
    const auto* pCamera = pMapCamera->cameraNode ? pMapCamera->GetNiCamera() : nullptr;
    if (!pCamera)
        return std::nullopt;
    View view{PM::LandOf(*shown), reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(pCamera) + kMatrix),
              reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(pCamera) + kPort)};
    // The camera covers the whole window: left, right, top, bottom
    if (view.Port[0] != 0.f || view.Port[1] != 1.f || view.Port[2] != 1.f || view.Port[3] != 0.f ||
        !std::all_of(view.Matrix, view.Matrix + 16, [](float aValue) { return std::isfinite(aValue); }))
        return std::nullopt;
    return view;
}

MapMenu::Sight MapMenu::ToScreen(const View& acView, const NiPoint3& acPoint, float& aX, float& aY) noexcept
{
    float x = 0.f, y = 0.f, z = 0.f;
    const auto inFront = [&](const float aEast, const float aNorth, const float aUp)
    {
        const NiPoint3 at(glm::vec3{acPoint.x + aEast, acPoint.y + aNorth, acPoint.z + aUp});
        return NiCamera::WorldPtToScreenPt3(const_cast<float*>(acView.Matrix), reinterpret_cast<const NiRect<float>*>(acView.Port), &at, &x, &y, &z);
    };
    if (!inFront(0.f, 0.f, 0.f))
    {
        // Whatever is behind a camera has something in front of that camera in one direction or another. A camera that the game
        // has not set up yet has nothing in front of it anywhere.
        for (const float away : {-1e7f, 1e7f})
            if (inFront(away, 0.f, 0.f) || inFront(0.f, away, 0.f) || inFront(0.f, 0.f, away))
                return Sight::Outside;
        return Sight::Unknown;
    }
    if (!std::isfinite(x) || !std::isfinite(y))
        return Sight::Unknown;
    if (x < 0.f || x > 1.f || y < 0.f || y > 1.f)
        return Sight::Outside;
    aX = x;
    aY = 1.f - y;
    return Sight::Shown;
}

static TiltedPhoques::Initializer s_init(
    []() {
// Disabled because the mapmenu in first person breaks.
// I fix that later, but for now it doesn't break gameplay.
#if 0
    // https://github.com/Vermunds/SkyrimSoulsRE/blob/master/src/Menus/MapMenuEx.cpp
    // Of course this isnt perfect yet. but we"ll see

    VersionDbPtr<void*> hookLoc(53112);
    TiltedPhoques::Nop(hookLoc.GetPtrU() + 0x53, 4);
    TiltedPhoques::Nop(hookLoc.GetPtrU() + 0x9D, 2);
    TiltedPhoques::Nop(hookLoc.GetPtrU() + 0x9F, 1);
#endif
    });
