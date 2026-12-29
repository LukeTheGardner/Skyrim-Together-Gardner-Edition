#pragma once

#include <atomic>
#include <cstdint>

namespace Gardner
{
// Only the load notification can run off the main thread. Reading these two
// counters requires neither a game pointer nor access to the entity registry.
class SessionBoundary
{
public:
    struct Stamp
    {
        uint64_t Load{};
        uint64_t Link{};
        bool operator==(const Stamp&) const = default;
    };

    uint64_t Load() const noexcept { return m_load.load(std::memory_order_acquire); }
    void SignalLoad() noexcept { m_load.fetch_add(1, std::memory_order_acq_rel); }
    void ChangeLink() noexcept { m_link.fetch_add(1, std::memory_order_acq_rel); }
    Stamp Capture() const noexcept { return {Load(), m_link.load(std::memory_order_acquire)}; }
    bool Current(const Stamp& aStamp) const noexcept { return Capture() == aStamp; }

    static constexpr bool MayRestore(bool aCaptured, bool aWasOnline, bool aChangedSave) noexcept
    {
        return aCaptured && aWasOnline && !aChangedSave;
    }

private:
    std::atomic<uint64_t> m_load{0};
    std::atomic<uint64_t> m_link{0};
};

inline SessionBoundary g_boundary;
}
