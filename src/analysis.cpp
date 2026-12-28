#include "tracker.hpp"
#include <algorithm>

namespace {
    bool identical(tracker::Run const& a, tracker::Run const& b) {
        using namespace tracker;
        if (a[START] != b[START]) return false;
        size_t size = std::min(a.size(), b.size());
        if (size < HEADER + 20) return false;
        for (size_t i = HEADER; i + 1 < size; i += 2) {
            if (a[i] != b[i]) return false;
            if (i + 2 < size && a[i + 1] != b[i + 1]) return false;
        }
        return true;
    }
}

namespace tracker {
    double toMs(int frames) {
        return frames * 1000.0 / 240.0;
    }

    std::vector<Hotspot> hotspots(std::vector<int> deaths) {
        auto original = deaths;
        std::vector<Hotspot> result;
        while (result.size() < 6) {
            auto best = std::max_element(deaths.begin(), deaths.end());
            if (best == deaths.end() || *best == 0) break;
            int percent = static_cast<int>(best - deaths.begin());
            int nearby = 0;
            for (int p = std::max(0, percent - 2); p <= std::min(100, percent + 2); p++) {
                nearby += deaths[p];
                deaths[p] = 0;
            }
            result.push_back({ percent, original[percent], nearby });
        }
        return result;
    }

    Patterns analyze(Runs const& runs) {
        Patterns out { 0, 0, 0, 0.0, 0, 0 };
        long long total = 0;
        for (size_t i = 0; i < runs.size(); i++) {
            auto& run = runs[i];
            for (size_t c = HEADER; c + 1 < run.size(); c += 2) {
                int hold = run[c + 1];
                total += hold;
                out.longest = std::max(out.longest, hold);
                out.shortest = out.clicks == 0 ? hold : std::min(out.shortest, hold);
                out.clicks++;
            }
            if (!run[PRACTICE]) continue;
            out.practice++;
            for (size_t j = 0; j < i; j++) {
                if (runs[j][PRACTICE] && identical(run, runs[j])) {
                    out.identical++;
                    break;
                }
            }
        }
        if (out.clicks) out.average = static_cast<double>(total) / out.clicks;
        return out;
    }
}
