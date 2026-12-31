#include <TiltedOnlinePCH.h>

#include <Games/ActorExtension.h>

bool ActorExtension::IsRemote() const noexcept
{
    return onlineFlags & kRemote;
}

bool ActorExtension::IsLocal() const noexcept
{
    return !IsRemote();
}

bool ActorExtension::IsPlayer() const noexcept
{
    return onlineFlags & kPlayer;
}

bool ActorExtension::IsRemotePlayer() const noexcept
{
    return IsRemote() && IsPlayer();
}

bool ActorExtension::IsLocalPlayer() const noexcept
{
    return IsLocal() && IsPlayer();
}

void ActorExtension::SetRemote(bool aSet) noexcept
{
    // What an earlier session or another save wanted of them is over.
    if (aSet != IsRemote())
        static_cast<void>(MoveQueue.Take());
    // A copy is shared from its first moment. Taken for an enemy who waits, it would shrug off the first blow.
    if (aSet)
        onlineFlags = (onlineFlags | kRemote) & ~kPrivate;
    else
    {
        if (IsRemote())
        {
            const auto now = std::chrono::steady_clock::now();
            LetGoAt = now - LairAt < std::chrono::seconds(10) ? now : std::chrono::steady_clock::time_point{};
            Attempts = {};
        }
        onlineFlags &= ~(kRemote | kCorpse);
        Stance = WeaponStance::Unknown;
        for (float& most : OwnersMost)
            most = 0.f;
    }
}

void ActorExtension::SetPlayer(bool aSet) noexcept
{
    if (aSet)
        onlineFlags = (onlineFlags & ~kCorpse) | kPlayer;
    else
        onlineFlags &= ~kPlayer;
}
