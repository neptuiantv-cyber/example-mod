#include "tracker.hpp"

using namespace geode::prelude;

namespace {
    std::string key(char const* prefix, GJGameLevel* level) {
        return fmt::format("{}-{}-{}", prefix, level->m_levelID.value(), std::string(level->m_levelName));
    }
}

namespace tracker {
    Runs loadRuns(GJGameLevel* level) {
        return Mod::get()->getSavedValue<Runs>(key("an-runs", level));
    }

    void addRun(GJGameLevel* level, Run const& run) {
        auto runs = loadRuns(level);
        runs.push_back(run);
        if (runs.size() > 40) runs.erase(runs.begin());
        Mod::get()->setSavedValue(key("an-runs", level), runs);
    }

    std::vector<int> loadDeaths(GJGameLevel* level) {
        auto deaths = Mod::get()->getSavedValue<std::vector<int>>(key("an-deaths", level));
        deaths.resize(101, 0);
        return deaths;
    }

    void addDeath(GJGameLevel* level, int percent) {
        auto deaths = loadDeaths(level);
        deaths[std::clamp(percent, 0, 100)]++;
        Mod::get()->setSavedValue(key("an-deaths", level), deaths);
    }

    void clear(GJGameLevel* level) {
        Mod::get()->setSavedValue(key("an-runs", level), Runs {});
        Mod::get()->setSavedValue(key("an-deaths", level), std::vector<int> {});
    }
}
