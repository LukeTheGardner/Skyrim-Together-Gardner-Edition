#pragma once

struct AnimationGraphDescriptorManager;

struct AnimationGraphDescriptor_Master_Behavior
{
    static const uint64_t m_key = 17585368238253125375;

    // IDs from the master graph table in AnimationGraphDescriptor_Master_Behavior.cpp.
    static constexpr uint32_t kGraphSpeed = 0;
    static constexpr uint32_t kGraphTurn = 2;
    static constexpr uint32_t kGraphSampled = 40;
    static constexpr uint32_t kGraphMoving = 98;
    static constexpr uint32_t kGraphDamped = 183;
    static constexpr uint32_t kRiding = 152;
    static constexpr uint32_t kSitting = 273;
    static constexpr uint32_t kFurniture = 291;
    AnimationGraphDescriptor_Master_Behavior(AnimationGraphDescriptorManager& aManager);
};
