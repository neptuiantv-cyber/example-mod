#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <algorithm>
#include <cmath>
#include <map>

using namespace geode::prelude;

namespace {
    struct Track {
        std::vector<double> presses;
        std::vector<double> gaps;
        std::vector<double> holds;
        double down[2] = { -1.0, -1.0 };
        double last[2] = { -1.0, -1.0 };
    };

    Track g_track;

    std::string statsKey(GJGameLevel* level) {
        return fmt::format("stats-{}-{}", level->m_levelID.value(), std::string(level->m_levelName));
    }

    double average(std::vector<double> const& values) {
        if (values.empty()) return 0.0;
        double sum = 0.0;
        for (auto v : values) sum += v;
        return sum / values.size();
    }

    double lowest(std::vector<double> const& values) {
        return values.empty() ? 0.0 : *std::min_element(values.begin(), values.end());
    }

    std::vector<double> calculate(double duration) {
        auto times = g_track.presses;
        std::sort(times.begin(), times.end());

        size_t start = 0;
        size_t peak = 0;
        for (size_t i = 0; i < times.size(); i++) {
            while (times[i] - times[start] >= 1.0) start++;
            peak = std::max(peak, i - start + 1);
        }

        double mean = average(g_track.gaps);
        double spread = 0.0;
        std::map<int, int> buckets;
        int common = 0;
        for (auto gap : g_track.gaps) {
            spread += (gap - mean) * (gap - mean);
            common = std::max(common, ++buckets[static_cast<int>(std::round(gap * 0.24))]);
        }

        bool enough = g_track.gaps.size() >= 20;

        return {
            static_cast<double>(peak),
            duration > 0.0 ? times.size() / duration : 0.0,
            lowest(g_track.gaps),
            lowest(g_track.holds),
            average(g_track.holds),
            enough ? std::sqrt(spread / g_track.gaps.size()) : -1.0,
            enough ? common * 100.0 / g_track.gaps.size() : -1.0
        };
    }
}

class $modify(StatsGameLayer, GJBaseGameLayer) {
    static void onModify(auto& self) {
        (void)self.setHookPriorityPre("GJBaseGameLayer::handleButton", Priority::Late);
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);

        if (button != 1 || static_cast<GJBaseGameLayer*>(PlayLayer::get()) != this) return;

        int player = isPlayer1 ? 0 : 1;
        double time = m_gameState.m_levelTime;

        if (down && g_track.down[player] < 0.0) {
            if (g_track.last[player] >= 0.0) {
                g_track.gaps.push_back((time - g_track.last[player]) * 1000.0);
            }
            g_track.presses.push_back(time);
            g_track.down[player] = time;
            g_track.last[player] = time;
        } else if (!down && g_track.down[player] >= 0.0) {
            g_track.holds.push_back((time - g_track.down[player]) * 1000.0);
            g_track.down[player] = -1.0;
        }
    }
};

class $modify(StatsPlayLayer, PlayLayer) {
    void resetLevel() {
        PlayLayer::resetLevel();
        g_track = Track {};
    }

    void levelComplete() {
        if (!m_isPracticeMode && !g_track.presses.empty()) {
            Mod::get()->setSavedValue(statsKey(m_level), calculate(m_gameState.m_levelTime));
        }
        PlayLayer::levelComplete();
    }
};

class StatsWindow : public geode::Popup {
    void slideIn(CCNode* node, CCPoint target, float delay) {
        node->setPosition({ target.x - 320.f, target.y });
        node->runAction(CCSequence::create(
            CCDelayTime::create(delay),
            CCEaseBackOut::create(CCMoveTo::create(0.35f, target)),
            nullptr
        ));
    }

    CCLabelBMFont* text(CCNode* parent, std::string const& value, float scale, CCPoint pos, ccColor3B color) {
        auto label = CCLabelBMFont::create(value.c_str(), "bigFont.fnt");
        label->setScale(scale);
        label->setColor(color);
        label->setPosition(pos);
        parent->addChild(label);
        return label;
    }

    bool init(GJGameLevel* level) {
        if (!Popup::init(300.f, 260.f)) return false;
        m_noElasticity = true;
        m_bgSprite->setColor({ 25, 25, 32 });
        this->setTitle("Click Stats");

        auto data = Mod::get()->getSavedValue<std::vector<double>>(statsKey(level));
        bool played = data.size() == 7;

        char const* names[7] = {
            "Peak CPS", "Average CPS", "Fastest Gap", "Shortest Hold",
            "Average Hold", "Timing Spread", "Same Gap"
        };
        char const* units[7] = { "", "", " ms", " ms", " ms", " ms", "%" };
        double limits[7] = { 20.0, 12.0, 25.0, 8.0, 25.0, 8.0, 40.0 };
        bool higherIsBad[7] = { true, true, false, false, false, false, true };

        int flags = 0;
        for (int i = 0; i < 7; i++) {
            bool known = played && data[i] >= 0.0;
            if ((i == 2 && known && data[i] == 0.0)) known = false;
            bool bad = known && (higherIsBad[i] ? data[i] > limits[i] : data[i] < limits[i]);
            if (bad) flags++;

            ccColor3B color = !known ? ccColor3B { 150, 150, 160 }
                : bad ? ccColor3B { 255, 80, 90 } : ccColor3B { 80, 255, 150 };

            auto row = CCNode::create();
            auto back = CCLayerColor::create({ 45, 45, 58, 220 }, 270.f, 21.f);
            row->addChild(back);
            auto stripe = CCLayerColor::create({ color.r, color.g, color.b, 255 }, 4.f, 21.f);
            row->addChild(stripe);

            auto name = this->text(row, names[i], 0.35f, { 12.f, 11.f }, { 255, 255, 255 });
            name->setAnchorPoint({ 0.f, 0.5f });

            auto shown = known ? fmt::format("{:.1f}{}", data[i], units[i]) : std::string("--");
            auto value = this->text(row, shown, 0.35f, { 262.f, 11.f }, color);
            value->setAnchorPoint({ 1.f, 0.5f });

            m_mainLayer->addChild(row);
            this->slideIn(row, { 15.f, 200.f - i * 24.f }, 0.15f + i * 0.07f);
        }

        std::string verdict = !played ? "NOT PLAYED" : flags >= 2 ? "INHUMAN" : "HUMAN-LIKE";
        ccColor3B color = !played ? ccColor3B { 170, 170, 180 }
            : flags >= 2 ? ccColor3B { 255, 70, 80 } : ccColor3B { 70, 255, 140 };

        auto result = this->text(m_mainLayer, verdict, 0.6f, { 150.f, 25.f }, color);
        result->setScale(0.f);
        result->runAction(CCSequence::create(
            CCDelayTime::create(0.8f),
            CCEaseBackOut::create(CCScaleTo::create(0.3f, 0.6f)),
            nullptr
        ));

        auto home = m_mainLayer->getPosition();
        m_mainLayer->setPosition({ home.x, home.y + 320.f });
        m_mainLayer->runAction(CCEaseExponentialOut::create(CCMoveTo::create(0.45f, home)));
        return true;
    }

public:
    static StatsWindow* create(GJGameLevel* level) {
        auto ret = new StatsWindow();
        if (ret->init(level)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

class $modify(StatsLevelInfo, LevelInfoLayer) {
    bool init(GJGameLevel* level, bool challenge) {
        if (!LevelInfoLayer::init(level, challenge)) return false;

        auto sprite = ButtonSprite::create("Stats");
        sprite->setScale(0.6f);
        auto button = CCMenuItemExt::createSpriteExtra(sprite, [level](auto) {
            if (auto window = StatsWindow::create(level)) window->show();
        });

        auto menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        button->setPosition({ 40.f, CCDirector::get()->getWinSize().height * 0.28f });
        menu->addChild(button);
        this->addChild(menu, 100);
        return true;
    }
};
