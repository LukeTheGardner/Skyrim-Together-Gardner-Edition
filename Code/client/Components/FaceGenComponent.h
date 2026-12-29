#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

#include <Structs/Tints.h>

struct NiRenderedTexture;

struct FaceGenComponent
{
    FaceGenComponent() noexcept {}

    // The head that shows these tints. The game builds another one after a transformation or when it has been out of sight.
    const void* Head{};
    NiRenderedTexture* Texture{}; // held, so that a new one never lies at its address. See FaceGenSystem::Forget
    std::chrono::steady_clock::time_point NextLook{};
    std::chrono::steady_clock::time_point NextPaint{}; // for the same head
    uint32_t Again{}; // how often the same head has lost them
    Tints FaceTints{};
};
