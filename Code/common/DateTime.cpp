#include "DateTime.h"
#include <cmath>

bool DateTime::operator==(const DateTime& other) const
{
    return m_timeModel == other.m_timeModel;
}

const uint32_t cDayLengthArray[12] = {31u, 28u, 31u, 30u, 31u, 30u, 31u, 31u, 30u, 31u, 30u, 31u};

uint32_t DateTime::GetNumberOfDaysByMonthIndex(int aIndex)
{
    return cDayLengthArray[aIndex % 12];
}

void DateTime::Update(uint64_t aDeltaTick)
{
    AddHours(GetDeltaTime(aDeltaTick));
}

void DateTime::AddHours(float aHours)
{
    // The hour is too coarse a number for a single frame. What it cannot hold counts with the next one, or two games with
    // different frame rates are half an hour apart after an evening.
    aHours += m_rest;
    const float before = m_timeModel.Time;
    m_timeModel.Time += aHours;
    m_rest = aHours - (m_timeModel.Time - before);

    if (m_timeModel.Time < 0.f)
    {
        m_timeModel.Time += 24.f;
        if (m_timeModel.Day > 1)
            m_timeModel.Day--;
        else
        {
            if (m_timeModel.Month == 0)
            {
                m_timeModel.Month = 12;
                if (m_timeModel.Year > 0)
                    m_timeModel.Year--;
            }
            m_timeModel.Month--;
            m_timeModel.Day = GetNumberOfDaysByMonthIndex(m_timeModel.Month);
        }
    }

    m_timeModel.Day += static_cast<uint32_t>(m_timeModel.Time / 24.f);
    m_timeModel.Time = std::fmod(m_timeModel.Time, 24.f);

    while (m_timeModel.Day > GetNumberOfDaysByMonthIndex(m_timeModel.Month))
    {
        m_timeModel.Day -= GetNumberOfDaysByMonthIndex(m_timeModel.Month);
        m_timeModel.Month++;
    }
    m_timeModel.Year += m_timeModel.Month / 12;
    m_timeModel.Month %= 12;
}

float DateTime::GetDeltaTime(uint64_t aDeltaTick) const noexcept
{
    float deltaSeconds = static_cast<float>(aDeltaTick) / 1000.f;
    return (deltaSeconds * (m_timeModel.TimeScale * 0.00027777778f));
}

float DateTime::GetTimeInDays() const noexcept
{
    float totalDays = static_cast<float>(m_timeModel.Year) * 365.f;
    for (uint32_t i = 0u; i < m_timeModel.Month; i++)
        totalDays += GetNumberOfDaysByMonthIndex(i);
    totalDays += m_timeModel.Day;
    totalDays += (m_timeModel.Time / 24.f);
    return totalDays;
}
