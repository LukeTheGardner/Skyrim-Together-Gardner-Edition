#include "PlaybackClock.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

bool PlaybackClock::AddSample(const double aArrivalTime, const uint64_t aCaptureTick, const bool aCalm) noexcept
{
    // A duplicate carries no new timing information and would skew the interval estimate
    for (size_t i = 0; i < m_sampleCount; ++i)
    {
        if (m_samples[i].CaptureTick == aCaptureTick)
            return false;
    }

    const bool cIsFirstSample = !IsRunning();

    m_samples[m_nextSample] = {aArrivalTime, aCaptureTick, aCalm};
    m_nextSample = (m_nextSample + 1) % cMaxSamples;
    m_sampleCount = std::min(m_sampleCount + 1, cMaxSamples);

    UpdateEstimates(aArrivalTime);

    if (cIsFirstSample)
    {
        m_lastAdvanceTime = aArrivalTime;
        m_renderTick = GetDesiredRenderTick(aArrivalTime);
    }

    return true;
}

double PlaybackClock::Advance(const double aNow) noexcept
{
    if (!IsRunning())
        return 0.0;

    const double delta = std::max(aNow - m_lastAdvanceTime, 0.0);
    m_lastAdvanceTime = aNow;

    // The playback rate was picked to close the last error. A long frame must not carry the correction past it, or playback
    // would end up off by as much the other way, e.g. ahead of every snapshot that has arrived.
    // Simply put: speed up or slow down only until the gap is closed, never past it.
    const double cCorrection = std::clamp(delta * (m_playbackRate - 1.0), std::min(m_error, 0.0), std::max(m_error, 0.0));
    m_renderTick += delta + cCorrection;

    const double desiredRenderTick = GetDesiredRenderTick(aNow);
    m_error = desiredRenderTick - m_renderTick;

    if (std::abs(m_error) > cSnapThreshold)
    {
        m_renderTick = desiredRenderTick;
        m_playbackRate = 1.0;
        m_error = 0.0;
    }
    else
    {
        // Small enough changes in playback speed are not noticeable, unlike jumps in time
        m_playbackRate = 1.0 + std::clamp(m_error / cFullRateAdjustmentError * cMaxRateAdjustment, -cMaxRateAdjustment, cMaxRateAdjustment);
    }

    return delta;
}

void PlaybackClock::UpdateEstimates(const double aNewestArrivalTime) noexcept
{
    std::array<double, cMaxSamples> transits;
    std::array<uint64_t, cMaxSamples> captureTicks;
    size_t count = 0;
    uint64_t oldestCaptureTick = std::numeric_limits<uint64_t>::max();
    uint64_t newestCaptureTick = 0;
    uint64_t newestCalmTick = 0;
    bool isCalm = false;

    for (size_t i = 0; i < m_sampleCount; ++i)
    {
        const auto& sample = m_samples[i];
        if (sample.ArrivalTime < aNewestArrivalTime - cSampleWindow)
            continue;

        captureTicks[count] = sample.CaptureTick;
        // Includes the network delay and the unknown offset between both clocks, only differences between transits are meaningful
        transits[count++] = sample.ArrivalTime - static_cast<double>(sample.CaptureTick);
        oldestCaptureTick = std::min(oldestCaptureTick, sample.CaptureTick);
        if (sample.CaptureTick >= newestCaptureTick)
            isCalm = sample.Calm;
        newestCaptureTick = std::max(newestCaptureTick, sample.CaptureTick);
        if (sample.Calm)
            newestCalmTick = std::max(newestCalmTick, sample.CaptureTick);
    }

    // The sample that triggered the update is always within the window
    const auto end = transits.begin() + count;
    m_minTransit = *std::min_element(transits.begin(), end);

    // Rounded up so that few samples give a conservative estimate
    const auto percentile = transits.begin() + static_cast<size_t>(std::ceil(cJitterPercentile * static_cast<double>(count - 1)));
    std::nth_element(transits.begin(), percentile, end);
    m_jitter = *percentile - m_minTransit;

    // Owners send at an even pace while their send rate holds, see RunLocalUpdates
    if (count >= 2)
        m_snapshotInterval = static_cast<double>(newestCaptureTick - oldestCaptureTick) / static_cast<double>(count - 1);

    // The average takes seconds to notice the owner sending less often, e.g. an NPC leaving combat
    if (count > cRecentGaps)
    {
        const auto recentCaptureTick = captureTicks.begin() + cRecentGaps;
        std::nth_element(captureTicks.begin(), recentCaptureTick, captureTicks.begin() + count, std::greater<>{});
        const double cRecentInterval = static_cast<double>(newestCaptureTick - *recentCaptureTick) / static_cast<double>(cRecentGaps);
        // Nor should it take seconds to follow a fight that has just begun
        const bool cHasSpedUp = !isCalm && newestCalmTick && *recentCaptureTick >= newestCalmTick;
        m_snapshotInterval = cHasSpedUp ? cRecentInterval : std::max(m_snapshotInterval, cRecentInterval);
    }
    // The longer gaps are about to begin, or have done so already
    if (!isCalm)
        m_calmInterval = 0.0;
    else
    {
        constexpr size_t cGaps = 8;
        if (count > cGaps)
        {
            std::partial_sort(captureTicks.begin(), captureTicks.begin() + cGaps + 1, captureTicks.begin() + count, std::greater<>{});
            std::array<double, cGaps> gaps;
            for (size_t i = 0; i < cGaps; ++i)
                gaps[i] = static_cast<double>(captureTicks[i] - captureTicks[i + 1]);
            // One of the middle ones, so that a lost snapshot or a long frame doesn't count
            std::nth_element(gaps.begin(), gaps.begin() + cGaps / 2, gaps.end());
            // Once the longer gaps are here they count as they are. The owner's game can run faster than it did in the fight.
            if (gaps[cGaps / 2] >= cFastInterval)
                m_calmInterval = 0.0;
            else if (m_calmInterval == 0.0)
                m_calmInterval = std::clamp(gaps[cGaps / 2] * cCalmDivider, cDefaultSnapshotInterval, cMaxCalmInterval);
        }
        m_snapshotInterval = std::max({m_snapshotInterval, m_calmInterval, cDefaultSnapshotInterval});
    }

    m_targetDelay = std::clamp(m_snapshotInterval + m_jitter + cSafetyMargin, cMinTargetDelay, cMaxTargetDelay);
}

double PlaybackClock::GetDesiredRenderTick(const double aNow) const noexcept
{
    // aNow - m_minTransit is the newest owner tick that could have arrived by now
    return aNow - m_minTransit - m_targetDelay;
}
