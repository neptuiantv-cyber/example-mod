#pragma once
#include <Geode/Geode.hpp>

namespace tracker {
    using Run = std::vector<int>;
    using Runs = std::vector<Run>;

    constexpr int START = 0;
    constexpr int PRACTICE = 1;
    constexpr int PERCENT = 2;
    constexpr int DIED = 3;
    constexpr int HEADER = 4;

    Runs loadRuns(GJGameLevel* level);
    void addRun(GJGameLevel* level, Run const& run);
    std::vector<int> loadDeaths(GJGameLevel* level);
    void addDeath(GJGameLevel* level, int percent);
    void clear(GJGameLevel* level);

    struct Hotspot { int percent; int exact; int nearby; };
    struct Patterns { int practice; int identical; int clicks; double average; int longest; int shortest; };

    std::vector<Hotspot> hotspots(std::vector<int> deaths);
    Patterns analyze(Runs const& runs);
    double toMs(int frames);
}
