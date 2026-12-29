#pragma once

#include <Games/Events.h>
#include <Interface/IMenu.h>
#include <optional>

class MenuOpenCloseEvent;

struct IMapCameraCallbacks
{
    // add
    virtual void Unk_00(void); // 00
    virtual void Unk_01(void); // 01

    virtual ~IMapCameraCallbacks(); // 02
};
static_assert(sizeof(IMapCameraCallbacks) == 0x8);

struct MapMenu final : public IMenu, public BSTEventSink<MenuOpenCloseEvent>, public IMapCameraCallbacks
{
    // The land that is shown and the camera above it
    struct View
    {
        uint32_t World{};
        const float* Matrix{};
        const float* Port{};
    };

    // Nothing while the map of the surroundings covers the land, or if this version of the game keeps its map differently.
    static std::optional<View> GetView(uint32_t aPlayerWorld) noexcept;
    enum class Sight : uint8_t { Shown, Outside, Unknown };
    // To 0 to 1 from the left and from the top. Outside if the point is behind the camera or off the screen, Unknown if this camera
    // can't tell where anything is.
    static Sight ToScreen(const View& acView, const NiPoint3& acPoint, float& aX, float& aY) noexcept;
};
