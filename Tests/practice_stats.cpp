#include "../Source/RCRacingPractice/PracticeStats.h"
#include <cassert>
#include <iostream>

struct Lap { double Duration; bool bValid = true; std::vector<double> SectorTimes{}; };
using Laps = std::vector<Lap>;

int main()
{
    using Practice::Calculate;
    const auto empty = Calculate(Laps{});
    assert(!empty.valid && !empty.fastest && !empty.top5);
    const auto single = Calculate(Laps{{12}});
    assert(single.mean == 12 && !single.deviation && single.consistency == 100);
    assert(single.bestSectors.empty());
    const auto timed = Calculate(Laps{{12,true,{5,7}}, {1,false,{1}}, {3,false,{1,2}}, {13,true,{7,6}}});
    assert(timed.valid == 2 && timed.fastest == 12 && timed.mean == 12.5);
    assert(timed.bestSectors == std::vector<double>({5,6}));
    assert(Calculate(Laps{{3,false,{1,2}}}).bestSectors.empty());
    assert(!Calculate(Laps{{11}, {12}, {1,false}, {13}, {14}}).consecutive);
    const auto broken = Calculate(Laps{{11}, {12}, {1,false}, {13}, {14}, {15}, {16}});
    assert(broken.valid == 6 && broken.fastest == 11 && broken.consecutive == 42);
    assert(broken.top5 == 13 && !broken.top10 && !broken.top15);
    // Nor-Cal Hobbies LiveRC session 25542316.
    Laps laps;
    for (double t : {14.633,13.811,15.553,13.498,16.105,14.673,13.623,14.595,13.863,13.605,
        13.576,15.72,50.385,14.802,13.992,19.34,13.81,14.079,15.221,15.073,14.12,13.789,
        17.195,14.12,13.793,13.835,14.428,15.125}) laps.push_back({t});
    const auto stats = Calculate(laps);
    auto rounded = [](double n) { return std::round(n*1000.+1.e-9)/1000.; };
    assert(stats.valid == 28 && stats.fastest == 13.498 && rounded(stats.consecutive) == 41.044);
    assert(rounded(stats.mean) == 15.942 && rounded(stats.top5) == 13.618);
    assert(rounded(stats.top10) == 13.720 && rounded(stats.top15) == 13.863);
    assert(rounded(stats.deviation) == 6.745 && rounded(stats.consistency) == 57.691);
    std::cout << "Practice stats passed\n";
}
