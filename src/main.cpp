#include <Geode/Geode.hpp>
#include <Geode/modify/CCTouchDispatcher.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>

using namespace geode::prelude;

using Clock = std::chrono::steady_clock;

struct Finger {
    CCPoint pos;
    bool down = false;
    Clock::time_point changed;
};

static std::map<int, Finger> g_fingers;

static Finger* activeFinger() {
    Finger* best = nullptr;
    auto now = Clock::now();
    for (auto& [id, f] : g_fingers) {
        bool recent = f.down || std::chrono::duration<double>(now - f.changed).count() < 0.1;
        if (!recent) continue;
        if (!best || f.changed > best->changed) best = &f;
    }
    return best;
}

struct Point {
    double t;
    float x;
    float y;
};

struct Stroke {
    double start;
    int player;
    std::vector<Point> points;
};

class ClickDots;
static ClickDots* g_dots = nullptr;

class ClickDots : public CCNode {
    struct Dot {
        CCSprite* node = nullptr;
        bool held = false;
        bool human = false;
        float linger = 0.f;
        int stroke = -1;
        Finger* finger = nullptr;
    };

    Dot m_dots[2];
    std::vector<Stroke> m_strokes;
    std::string m_key;
    bool m_dirty = false;

    static double levelTime() {
        auto pl = PlayLayer::get();
        return pl ? pl->m_gameState.m_levelTime : 0.0;
    }

    static CCPoint normalize(CCPoint p) {
        auto win = CCDirector::get()->getWinSize();
        return { p.x / win.width, p.y / win.height };
    }

    static CCPoint denormalize(float x, float y) {
        auto win = CCDirector::get()->getWinSize();
        return { x * win.width, y * win.height };
    }

    bool init(std::string key) {
        if (!CCNode::init()) return false;
        m_key = std::move(key);

        float size = static_cast<float>(Mod::get()->getSettingValue<int64_t>("size"));
        auto opacity = static_cast<GLubyte>(Mod::get()->getSettingValue<int64_t>("opacity") * 255 / 100);

        for (auto& dot : m_dots) {
            dot.node = CCSprite::createWithSpriteFrameName("d_circle_01_001.png");
            if (!dot.node) return false;
            dot.node->setScale(size / dot.node->getContentSize().width);
            dot.node->setOpacity(opacity);
            dot.node->setVisible(false);
            this->addChild(dot.node);
        }

        if (Mod::get()->getSettingValue<bool>("show-status")) {
            auto win = CCDirector::get()->getWinSize();
            auto label = CCLabelBMFont::create("Click Indicator Working", "bigFont.fnt");
            label->setScale(0.3f);
            label->setOpacity(160);
            label->setPosition({ win.width / 2.f, win.height - 24.f });
            this->addChild(label);
        }

        this->load();
        this->scheduleUpdate();
        g_dots = this;
        return true;
    }

    void load() {
        auto data = Mod::get()->getSavedValue<std::vector<double>>(m_key);
        size_t i = 0;
        while (i + 3 <= data.size()) {
            Stroke s { data[i], static_cast<int>(data[i + 1]), {} };
            auto count = static_cast<size_t>(data[i + 2]);
            i += 3;
            for (size_t n = 0; n < count && i + 3 <= data.size(); n++, i += 3) {
                s.points.push_back({ data[i], static_cast<float>(data[i + 1]), static_cast<float>(data[i + 2]) });
            }
            m_strokes.push_back(std::move(s));
        }
    }

    int findStroke(double time, int player) {
        int best = -1;
        double bestDiff = 0.05;
        for (size_t i = 0; i < m_strokes.size(); i++) {
            if (m_strokes[i].player != player) continue;
            double diff = std::abs(m_strokes[i].start - time);
            if (diff <= bestDiff) {
                bestDiff = diff;
                best = static_cast<int>(i);
            }
        }
        return best;
    }

    CCPoint replayPosition(int index, double time) {
        auto& s = m_strokes[index];
        double offset = time - s.start;
        Point last = s.points.front();
        for (auto& p : s.points) {
            if (p.t > offset) break;
            last = p;
        }
        return denormalize(last.x, last.y);
    }

    CCPoint sidePosition() {
        auto win = CCDirector::get()->getWinSize();
        bool left = Mod::get()->getSettingValue<std::string>("side") == "Left";
        return { win.width * (left ? 0.15f : 0.85f), win.height * 0.3f };
    }

public:
    static ClickDots* create(std::string key) {
        auto ret = new ClickDots();
        if (ret->init(std::move(key))) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    ~ClickDots() override {
        if (g_dots == this) g_dots = nullptr;
    }

    void press(int player) {
        auto& dot = m_dots[player];
        double time = levelTime();
        dot.held = true;
        dot.linger = 0.08f;
        dot.finger = activeFinger();
        dot.human = dot.finger != nullptr;
        dot.stroke = -1;

        if (dot.human) {
            dot.node->setPosition(dot.finger->pos);
            if (Mod::get()->getSettingValue<bool>("record-path")) {
                std::erase_if(m_strokes, [&](Stroke const& s) {
                    return s.player == player && s.start >= time - 0.001;
                });
                auto n = normalize(dot.finger->pos);
                m_strokes.push_back({ time, player, { { 0.0, n.x, n.y } } });
                dot.stroke = static_cast<int>(m_strokes.size()) - 1;
                m_dots[1 - player].stroke = -1;
                m_dirty = true;
            }
        } else {
            if (Mod::get()->getSettingValue<bool>("use-path")) {
                dot.stroke = this->findStroke(time, player);
            }
            dot.node->setPosition(
                dot.stroke >= 0 ? this->replayPosition(dot.stroke, time) : this->sidePosition()
            );
        }

        dot.node->setVisible(true);
    }

    void release(int player) {
        m_dots[player].held = false;
    }

    void reset() {
        for (auto& dot : m_dots) {
            dot.held = false;
            dot.linger = 0.f;
            dot.stroke = -1;
            dot.node->setVisible(false);
        }
    }

    void save() {
        if (!m_dirty) return;
        std::vector<double> data;
        for (auto& s : m_strokes) {
            data.push_back(s.start);
            data.push_back(s.player);
            data.push_back(static_cast<double>(s.points.size()));
            for (auto& p : s.points) {
                data.push_back(p.t);
                data.push_back(p.x);
                data.push_back(p.y);
            }
        }
        Mod::get()->setSavedValue(m_key, data);
        m_dirty = false;
    }

    void update(float dt) override {
        double time = levelTime();
        for (auto& dot : m_dots) {
            if (!dot.node->isVisible()) continue;
            dot.linger -= dt;

            if (dot.human) {
                if (dot.held && dot.finger && dot.finger->down) {
                    dot.node->setPosition(dot.finger->pos);
                    if (dot.stroke >= 0 && dot.stroke < static_cast<int>(m_strokes.size())) {
                        auto& s = m_strokes[dot.stroke];
                        auto n = normalize(dot.finger->pos);
                        auto& last = s.points.back();
                        if (std::abs(last.x - n.x) + std::abs(last.y - n.y) > 0.002f) {
                            s.points.push_back({ time - s.start, n.x, n.y });
                        }
                    }
                }
            } else if (dot.held && dot.stroke >= 0 && dot.stroke < static_cast<int>(m_strokes.size())) {
                dot.node->setPosition(this->replayPosition(dot.stroke, time));
            }

            if (!dot.held && dot.linger <= 0.f) dot.node->setVisible(false);
        }
    }
};

class $modify(CCTouchDispatcher) {
    void touches(CCSet* set, CCEvent* event, unsigned int type) {
        for (auto it = set->begin(); it != set->end(); ++it) {
            auto touch = static_cast<CCTouch*>(*it);
            auto& f = g_fingers[touch->getID()];
            f.pos = touch->getLocation();
            f.down = type == CCTOUCHBEGAN || type == CCTOUCHMOVED;
            if (type != CCTOUCHMOVED) f.changed = Clock::now();
        }
        CCTouchDispatcher::touches(set, event, type);
    }
};

class $modify(GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);

        if (!g_dots || button != static_cast<int>(PlayerButton::Jump)) return;
        if (static_cast<GJBaseGameLayer*>(PlayLayer::get()) != this) return;

        int player = isPlayer1 ? 0 : 1;
        if (down) g_dots->press(player);
        else g_dots->release(player);
    }
};

class $modify(PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        if (!Mod::get()->getSettingValue<bool>("enabled")) return true;

        auto key = fmt::format(
            "path-{}-{}", level->m_levelID.value(), std::string(level->m_levelName)
        );
        if (auto dots = ClickDots::create(key)) this->addChild(dots, 10000);
        return true;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        if (g_dots) g_dots->reset();
    }

    void levelComplete() {
        if (g_dots) g_dots->save();
        PlayLayer::levelComplete();
    }

    void onQuit() {
        if (g_dots) g_dots->save();
        PlayLayer::onQuit();
    }
};
