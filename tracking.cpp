#include "tracker.hpp"
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>

using namespace geode::prelude;

namespace {
    tracker::Run g_run;
    int g_pressed = -1;
    bool g_active = false;

    void finish(PlayLayer* layer, bool died) {
        if (!g_active) return;
        g_active = false;

        int percent = static_cast<int>(layer->getCurrentPercent());
        if (g_pressed >= 0) {
            g_run.push_back(g_pressed);
            g_run.push_back(std::max(0, static_cast<int>(layer->m_gameState.m_currentProgress) - g_pressed));
            g_pressed = -1;
        }
        g_run[tracker::PERCENT] = percent;
        g_run[tracker::DIED] = died;

        if (died) tracker::addDeath(layer->m_level, percent);
        if (g_run.size() > tracker::HEADER) tracker::addRun(layer->m_level, g_run);
    }
}

class $modify(TrackGameLayer, GJBaseGameLayer) {
    static void onModify(auto& self) {
        (void)self.setHookPriorityPre("GJBaseGameLayer::handleButton", Priority::Late);
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);

        if (!g_active || button != 1 || !isPlayer1) return;
        if (static_cast<GJBaseGameLayer*>(PlayLayer::get()) != this) return;

        int frame = m_gameState.m_currentProgress;
        if (down && g_pressed < 0) {
            g_pressed = frame;
        } else if (!down && g_pressed >= 0) {
            g_run.push_back(g_pressed);
            g_run.push_back(frame - g_pressed);
            g_pressed = -1;
        }
    }
};

class $modify(TrackPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        g_active = false;
        g_pressed = -1;
        return PlayLayer::init(level, dontCreateObjects);
    }

    void resetLevel() {
        if (m_player1 && m_player1->m_isDead) finish(this, true);
        else finish(this, false);

        PlayLayer::resetLevel();

        int frame = m_gameState.m_currentProgress;
        g_run = { frame, m_isPracticeMode ? 1 : 0, 0, 0 };
        g_pressed = -1;
        g_active = true;
    }

    void levelComplete() {
        finish(this, false);
        PlayLayer::levelComplete();
    }

    void onQuit() {
        finish(this, m_player1 && m_player1->m_isDead);
        PlayLayer::onQuit();
    }
};
