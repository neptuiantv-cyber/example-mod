#include <Geode/Geode.hpp>
#include <Geode/modify/CCTouchDispatcher.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/InfoLayer.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/UILayer.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <deque>
#include <functional>
#include <map>
#include <random>

using namespace geode::prelude;

using Clock = std::chrono::steady_clock;

struct Finger {
    CCPoint pos;
    bool down = false;
    Clock::time_point changed;
};

static std::map<int, Finger> g_fingers;
static int g_botPresses = 0;

struct DeathPlan {
    int done = 0;
    int clicks = 0;
    float target = 0.f;
    bool dying = false;

    void roll() {
        static std::mt19937 rng { std::random_device {}() };
        bool random = Mod::get()->getSavedValue<bool>("die-random");
        target = random ? std::uniform_real_distribution<float>(5.f, 85.f)(rng) : 0.f;
        clicks = 0;
        dying = false;
    }

    bool shouldSkip(PlayLayer* layer) {
        if (layer->m_isPracticeMode) return false;
        if (done >= Mod::get()->getSavedValue<int64_t>("deaths")) return false;
        if (dying) return true;
        if (clicks >= 4 && layer->getCurrentPercent() >= target) {
            dying = true;
            return true;
        }
        clicks++;
        return false;
    }
};

static DeathPlan g_plan;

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

static bool inputLocked() {
    if (Mod::get()->getSettingValue<bool>("lock-input")) return true;
    return Mod::get()->getSettingValue<bool>("auto-lock") && g_botPresses >= 2;
}

static std::string levelKey(char const* prefix, GJGameLevel* level) {
    return fmt::format(
        "{}-{}-{}", prefix, level->m_levelID.value(), std::string(level->m_levelName)
    );
}

static bool option(char const* key) {
    return Mod::get()->getSavedValue<bool>(key);
}

struct Stats {
    std::deque<double> recent[2];
    bool held[2] = { false, false };
    int peak = 0;
    int clicks = 0;

    void press(int player, double time) {
        if (held[player]) return;
        held[player] = true;
        clicks++;
        auto& times = recent[player];
        times.push_back(time);
        while (time - times.front() >= 1.0) times.pop_front();
        peak = std::max(peak, static_cast<int>(times.size()));
    }

    void release(int player) {
        held[player] = false;
    }

    void commit(GJGameLevel* level) {
        if (!level || clicks < 5) return;
        std::vector<double> data { static_cast<double>(peak), static_cast<double>(clicks) };
        Mod::get()->setSavedValue(levelKey("react2", level), data);
    }
};

static Stats g_stats;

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
        float pop = 0.f;
        int stroke = -1;
        Finger* finger = nullptr;
    };

    Dot m_dots[2];
    std::vector<Stroke> m_strokes;
    std::string m_key;
    CCLabelBMFont* m_counter = nullptr;
    float m_scale = 1.f;
    float m_hue = 0.f;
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

        auto win = CCDirector::get()->getWinSize();
        float size = static_cast<float>(Mod::get()->getSettingValue<int64_t>("size"));
        auto opacity = static_cast<GLubyte>(Mod::get()->getSettingValue<int64_t>("opacity") * 255 / 100);

        for (auto& dot : m_dots) {
            dot.node = CCSprite::createWithSpriteFrameName("d_circle_01_001.png");
            if (!dot.node) return false;
            m_scale = size / dot.node->getContentSize().width;
            dot.node->setScale(m_scale);
            dot.node->setOpacity(opacity);
            dot.node->setVisible(false);
            this->addChild(dot.node);
        }

        if (Mod::get()->getSettingValue<bool>("show-status")) {
            auto label = CCLabelBMFont::create("Click Indicator Working", "bigFont.fnt");
            label->setScale(0.3f);
            label->setOpacity(160);
            label->setPosition({ win.width / 2.f, win.height - 24.f });
            this->addChild(label);
        }

        if (option("opt-counter")) {
            m_counter = CCLabelBMFont::create("Clicks: 0", "bigFont.fnt");
            m_counter->setScale(0.35f);
            m_counter->setAnchorPoint({ 0.f, 0.5f });
            m_counter->setPosition({ 8.f, win.height - 24.f });
            this->addChild(m_counter);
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

    static GLubyte wave(float angle) {
        return static_cast<GLubyte>(127.f + 127.f * std::sin(angle));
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

    void press(int player, bool bot) {
        auto& dot = m_dots[player];
        double time = levelTime();
        dot.held = true;
        dot.linger = 0.08f;
        dot.pop = option("opt-pop") ? 0.12f : 0.f;
        dot.finger = bot ? nullptr : activeFinger();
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
        m_hue += dt * 3.f;

        if (m_counter) {
            m_counter->setString(fmt::format("Clicks: {}", g_stats.clicks).c_str());
        }

        for (auto& dot : m_dots) {
            if (!dot.node->isVisible()) continue;
            dot.linger -= dt;
            dot.pop = std::max(0.f, dot.pop - dt);
            dot.node->setScale(m_scale * (1.f + dot.pop * 4.f));

            if (option("opt-rainbow")) {
                dot.node->setColor({ wave(m_hue), wave(m_hue + 2.094f), wave(m_hue + 4.188f) });
            }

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

class MenuPanel : public geode::Popup {
    std::string m_pathKey;
    std::string m_checkKey;

    bool init(std::string pathKey, std::string checkKey) {
        if (!Popup::init(260.f, 290.f)) return false;
        m_pathKey = std::move(pathKey);
        m_checkKey = std::move(checkKey);
        this->setTitle("Secret Menu");

        auto menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        m_mainLayer->addChild(menu);

        this->addToggle(menu, "Rainbow Dot", "opt-rainbow", 235.f);
        this->addToggle(menu, "Click Pop", "opt-pop", 203.f);
        this->addToggle(menu, "Click Counter", "opt-counter", 171.f);

        auto deaths = [] {
            return fmt::format("Deaths: {}", Mod::get()->getSavedValue<int64_t>("deaths"));
        };
        this->addButton(menu, 139.f, deaths(), [deaths] {
            auto value = (Mod::get()->getSavedValue<int64_t>("deaths") + 1) % 11;
            Mod::get()->setSavedValue<int64_t>("deaths", value);
            return deaths();
        });

        auto where = [] {
            return std::string(option("die-random") ? "Die At: Random" : "Die At: Start");
        };
        this->addButton(menu, 107.f, where(), [where] {
            Mod::get()->setSavedValue("die-random", !option("die-random"));
            return where();
        });

        this->addClear(menu, "Clear Finger Path", m_pathKey, 69.f);
        this->addClear(menu, "Reset Click Check", m_checkKey, 33.f);
        return true;
    }

    void addButton(CCMenu* menu, float y, std::string text, std::function<std::string()> tap) {
        auto sprite = ButtonSprite::create(text.c_str());
        sprite->setScale(0.6f);
        auto button = CCMenuItemExt::createSpriteExtra(sprite, [sprite, tap](auto) {
            sprite->setString(tap().c_str());
        });
        button->setPosition({ 130.f, y });
        menu->addChild(button);
    }

    void addToggle(CCMenu* menu, char const* name, char const* key, float y) {
        auto text = [name, key] {
            return fmt::format("{}: {}", name, option(key) ? "ON" : "OFF");
        };
        this->addButton(menu, y, text(), [text, key] {
            Mod::get()->setSavedValue(key, !option(key));
            return text();
        });
    }

    void addClear(CCMenu* menu, char const* name, std::string key, float y) {
        this->addButton(menu, y, name, [key] {
            Mod::get()->setSavedValue(key, std::vector<double> {});
            return std::string("Done");
        });
    }

public:
    static MenuPanel* create(std::string pathKey, std::string checkKey) {
        auto ret = new MenuPanel();
        if (ret->init(std::move(pathKey), std::move(checkKey))) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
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

class $modify(UILayer) {
    bool ccTouchBegan(CCTouch* touch, CCEvent* event) {
        if (PlayLayer::get() && inputLocked()) return false;
        return UILayer::ccTouchBegan(touch, event);
    }
};

class $modify(GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        auto layer = PlayLayer::get();
        bool jump = button == static_cast<int>(PlayerButton::Jump)
            && static_cast<GJBaseGameLayer*>(layer) == this;
        bool bot = jump && down && (inputLocked() || !activeFinger());

        if (bot && g_plan.shouldSkip(layer)) return;

        GJBaseGameLayer::handleButton(down, button, isPlayer1);

        if (!jump) return;
        int player = isPlayer1 ? 0 : 1;

        if (down) {
            if (bot) g_botPresses++;
            g_stats.press(player, m_gameState.m_levelTime);
            if (g_dots) g_dots->press(player, bot);
        } else {
            g_stats.release(player);
            if (g_dots) g_dots->release(player);
        }
    }
};

class $modify(PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        g_botPresses = 0;
        g_stats = Stats {};
        g_plan = DeathPlan {};
        g_plan.roll();
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        if (!Mod::get()->getSettingValue<bool>("enabled")) return true;

        if (auto dots = ClickDots::create(levelKey("path", level))) {
            this->addChild(dots, 10000);
        }
        return true;
    }

    void resetLevel() {
        g_stats.commit(m_level);
        if (g_plan.dying) g_plan.done++;
        g_plan.roll();
        PlayLayer::resetLevel();
        g_stats = Stats {};
        if (g_dots) g_dots->reset();
    }

    void levelComplete() {
        g_stats.commit(m_level);
        if (g_dots) g_dots->save();
        g_plan.done = 0;
        PlayLayer::levelComplete();
    }

    void onQuit() {
        g_stats.commit(m_level);
        if (g_dots) g_dots->save();
        PlayLayer::onQuit();
    }
};

class $modify(SecretInfoLayer, InfoLayer) {
    bool init(GJGameLevel* level, GJUserScore* score, GJLevelList* list, GJEditorSoundConfig* sound) {
        if (!InfoLayer::init(level, score, list, sound)) return false;
        if (!level || !m_buttonMenu) return true;

        auto sprite = ButtonSprite::create("?");
        sprite->setScale(0.5f);
        sprite->setCascadeOpacityEnabled(true);
        sprite->setOpacity(90);

        auto button = CCMenuItemSpriteExtra::create(
            sprite, this, menu_selector(SecretInfoLayer::onSecret)
        );
        auto win = CCDirector::get()->getWinSize();
        button->setPosition(m_buttonMenu->convertToNodeSpace({ 22.f, win.height / 2.f }));
        m_buttonMenu->addChild(button);
        return true;
    }

    void onSecret(CCObject*) {
        if (!m_level) return;
        auto panel = MenuPanel::create(levelKey("path", m_level), levelKey("react2", m_level));
        if (panel) panel->show();
    }
};

class $modify(LevelInfoLayer) {
    bool init(GJGameLevel* level, bool challenge) {
        if (!LevelInfoLayer::init(level, challenge)) return false;

        auto data = Mod::get()->getSavedValue<std::vector<double>>(levelKey("react2", level));
        if (data.size() < 2) return true;

        int peak = static_cast<int>(data[0]);
        bool inhuman = peak > Mod::get()->getSettingValue<int64_t>("max-cps");

        auto text = fmt::format("{}\nPeak {} CPS", inhuman ? "Inhuman" : "Human-like", peak);
        auto label = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
        label->setScale(0.3f);
        label->setAnchorPoint({ 1.f, 0.5f });
        label->setColor(inhuman ? ccColor3B { 255, 80, 80 } : ccColor3B { 80, 255, 80 });

        auto win = CCDirector::get()->getWinSize();
        CCPoint pos { win.width - 60.f, win.height / 2.f };
        if (auto info = this->getChildByIDRecursive("info-button")) {
            auto world = info->getParent()->convertToWorldSpace(info->getPosition());
            pos = this->convertToNodeSpace(world);
            pos.x -= info->getScaledContentSize().width / 2.f + 6.f;
        }
        label->setPosition(pos);
        this->addChild(label, 100);
        return true;
    }
};
