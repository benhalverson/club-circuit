#pragma once

#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

namespace Practice
{
    // Seconds. Zero means insufficient samples for time-based metrics.
    struct Stats
    {
        int valid = 0;
        double fastest = 0;
        double consecutive = 0;
        double mean = 0;
        double top5 = 0, top10 = 0, top15 = 0;
        double deviation = 0;
        double consistency = 0;
        std::vector<double> bestSectors;
    };

    template<class LapList>
    Stats Calculate(const LapList& laps)
    {
        Stats result;
        std::vector<double> times;
        int streak = 0;
        for (const auto& lap : laps)
        {
            if (!lap.bValid || !std::isfinite(lap.Duration) || lap.Duration <= 0)
            {
                streak = 0;
                continue;
            }
            times.push_back(lap.Duration);
            std::size_t index = 0;
            for (double sector : lap.SectorTimes)
            {
                if (index == result.bestSectors.size()) result.bestSectors.push_back(sector);
                else result.bestSectors[index] = std::min(result.bestSectors[index], sector);
                ++index;
            }
            if (++streak >= 3)
            {
                const double total = std::accumulate(times.end()-3, times.end(), 0.);
                if (!result.consecutive || total < result.consecutive) result.consecutive = total;
            }
        }
        if (times.empty()) return result;
        result.valid = static_cast<int>(times.size());
        std::sort(times.begin(), times.end());
        const auto average = [&](int count) {
            return result.valid < count ? 0. : std::accumulate(times.begin(), times.begin()+count, 0.) / count;
        };
        result.fastest = times.front();
        result.mean = average(result.valid);
        result.top5 = average(5);
        result.top10 = average(10);
        result.top15 = average(15);
        for (double time : times) result.deviation += (time-result.mean)*(time-result.mean);
        result.deviation = std::sqrt(result.deviation/result.valid);
        result.consistency = 100.*(1.-result.deviation/result.mean);
        return result;
    }
}
