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
using Doubles = std::vector<double>;

struct Finger { CCPoint pos; bool down = false; Clock::time_point changed; };
struct Point { double t; float x; float y; };
struct Stroke { double start; int player; std::vector<Point> points; };

static std::map<int, Finger> g_fingers;
static int g_botPresses = 0;

static bool option(char const* key) { return Mod::get()->getSavedValue<bool>(key); }
static int64_t number(char const* key) { return Mod::get()->getSavedValue<int64_t>(key); }
static bool flag(char const* key) { return Mod::get()->getSettingValue<bool>(key); }
static int64_t setting(char const* key) { return Mod::get()->getSettingValue<int64_t>(key); }
static Doubles saved(std::string const& key) { return Mod::get()->getSavedValue<Doubles>(key); }
static CCSize winSize() { return CCDirector::get()->getWinSize(); }

static std::string levelKey(char const* prefix, GJGameLevel* level) {
    return fmt::format("{}-{}-{}", prefix, level->m_levelID.value(), std::string(level->m_levelName));
}

static Finger* activeFinger() {
    Finger* best = nullptr;
    auto now = Clock::now();
    for (auto& [id, f] : g_fingers) {
        bool recent = f.down || std::chrono::duration<double>(now - f.changed).count() < 0.1;
        if (recent && (!best || f.changed > best->changed)) best = &f;
    }
    return best;
}

static bool inputLocked() {
    return flag("lock-input") || (flag("auto-lock") && g_botPresses >= 2);
}

struct DeathPlan {
    Doubles spots, recorded;
    int done = 0;
    float target = 0.f;
    bool dying = false;

    void roll() {
        static std::mt19937 rng { std::random_device {}() };
        target = option("die-random") ? std::uniform_real_distribution<float>(5.f, 85.f)(rng) : 0.f;
        dying = false;
    }

    bool shouldDie(float percent, int clicks) {
        if (dying) return false;
        if (!spots.empty()) {
            auto index = static_cast<size_t>(done / std::max<int64_t>(1, number("times")));
            if (index >= spots.size() || percent < spots[index]) return false;
        } else if (done >= number("deaths") || clicks < 4 || percent < target) {
            return false;
        }
        dying = true;
        return true;
    }
};

static DeathPlan g_plan;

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

    void commit(GJGameLevel* level) {
        if (!level || clicks < 5) return;
        Doubles data { static_cast<double>(peak), static_cast<double>(clicks) };
        Mod::get()->setSavedValue(levelKey("react2", level), data);
    }
};

static Stats g_stats;
class ClickDots;
static ClickDots* g_dots = nullptr;

class ClickDots : public CCNode {
    struct Dot {
        CCSprite* node = nullptr;
        Finger* finger = nullptr;
        bool held = false;
        bool human = false;
        float linger = 0.f;
        float pop = 0.f;
        int stroke = -1;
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
        return { p.x / winSize().width, p.y / winSize().height };
    }

    static GLubyte wave(float angle) {
        return static_cast<GLubyte>(127.f + 127.f * std::sin(angle));
    }

    bool hasStroke(Dot const& dot) {
        return dot.stroke >= 0 && dot.stroke < static_cast<int>(m_strokes.size());
    }

    CCLabelBMFont* addLabel(char const* text, float scale, CCPoint pos) {
        auto label = CCLabelBMFont::create(text, "bigFont.fnt");
        label->setScale(scale);
        label->setPosition(pos);
        this->addChild(label);
        return label;
    }

    bool init(std::string key) {
        if (!CCNode::init()) return false;
        m_key = std::move(key);
        auto win = winSize();

        for (auto& dot : m_dots) {
            dot.node = CCSprite::createWithSpriteFrameName("d_circle_01_001.png");
            if (!dot.node) return false;
            m_scale = setting("size") / dot.node->getContentSize().width;
            dot.node->setScale(m_scale);
            dot.node->setOpacity(static_cast<GLubyte>(setting("opacity") * 255 / 100));
            dot.node->setVisible(false);
            this->addChild(dot.node);
        }

        if (flag("show-status")) {
            auto text = option("rec-deaths") ? "Recording Deaths (Practice)" : "Click Indicator Working";
            this->addLabel(text, 0.3f, { win.width / 2.f, win.height - 24.f })->setOpacity(160);
        }

        if (option("opt-counter")) {
            m_counter = this->addLabel("Clicks: 0", 0.35f, { 8.f, win.height - 24.f });
            m_counter->setAnchorPoint({ 0.f, 0.5f });
        }

        this->load();
        this->scheduleUpdate();
        g_dots = this;
        return true;
    }

    void load() {
        auto data = saved(m_key);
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
            double diff = std::abs(m_strokes[i].start - time);
            if (m_strokes[i].player != player || diff > bestDiff) continue;
            bestDiff = diff;
            best = static_cast<int>(i);
        }
        return best;
    }

    CCPoint replayPosition(int index, double time) {
        auto& s = m_strokes[index];
        Point last = s.points.front();
        for (auto& p : s.points) {
            if (p.t > time - s.start) break;
            last = p;
        }
        return { last.x * winSize().width, last.y * winSize().height };
    }

    CCPoint sidePosition() {
        bool left = Mod::get()->getSettingValue<std::string>("side") == "Left";
        return { winSize().width * (left ? 0.15f : 0.85f), winSize().height * 0.3f };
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

        if (!dot.human) {
            if (flag("use-path")) dot.stroke = this->findStroke(time, player);
            dot.node->setPosition(dot.stroke >= 0 ? this->replayPosition(dot.stroke, time) : this->sidePosition());
        } else {
            dot.node->setPosition(dot.finger->pos);
            if (flag("record-path")) {
                std::erase_if(m_strokes, [&](Stroke const& s) {
                    return s.player == player && s.start >= time - 0.001;
                });
                auto n = normalize(dot.finger->pos);
                m_strokes.push_back({ time, player, { { 0.0, n.x, n.y } } });
                dot.stroke = static_cast<int>(m_strokes.size()) - 1;
                m_dots[1 - player].stroke = -1;
                m_dirty = true;
            }
        }
        dot.node->setVisible(true);
    }

    void release(int player) { m_dots[player].held = false; }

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
        Doubles data;
        for (auto& s : m_strokes) {
            data.insert(data.end(), { s.start, static_cast<double>(s.player), static_cast<double>(s.points.size()) });
            for (auto& p : s.points) data.insert(data.end(), { p.t, p.x, p.y });
        }
        Mod::get()->setSavedValue(m_key, data);
        m_dirty = false;
    }

    void update(float dt) override {
        double time = levelTime();
        m_hue += dt * 3.f;
        if (m_counter) m_counter->setString(fmt::format("Clicks: {}", g_stats.clicks).c_str());

        for (auto& dot : m_dots) {
            if (!dot.node->isVisible()) continue;
            dot.linger -= dt;
            dot.pop = std::max(0.f, dot.pop - dt);
            dot.node->setScale(m_scale * (1.f + dot.pop * 4.f));
            if (option("opt-rainbow")) {
                dot.node->setColor({ wave(m_hue), wave(m_hue + 2.094f), wave(m_hue + 4.188f) });
            }

            if (dot.human && dot.held && dot.finger && dot.finger->down) {
                dot.node->setPosition(dot.finger->pos);
                if (this->hasStroke(dot)) {
                    auto& s = m_strokes[dot.stroke];
                    auto n = normalize(dot.finger->pos);
                    auto& last = s.points.back();
                    if (std::abs(last.x - n.x) + std::abs(last.y - n.y) > 0.002f) {
                        s.points.push_back({ time - s.start, n.x, n.y });
                    }
                }
            } else if (!dot.human && dot.held && this->hasStroke(dot)) {
                dot.node->setPosition(this->replayPosition(dot.stroke, time));
            }

            if (!dot.held && dot.linger <= 0.f) dot.node->setVisible(false);
        }
    }
};

class MenuPanel : public geode::Popup {
    CCMenu* m_menu = nullptr;

    bool init(GJGameLevel* level) {
        if (!Popup::init(380.f, 220.f)) return false;
        this->setTitle("Secret Menu");
        m_menu = CCMenu::create();
        m_menu->setPosition({ 0.f, 0.f });
        m_mainLayer->addChild(m_menu);

        this->addToggle("Record Deaths", "rec-deaths", { 100.f, 170.f });
        this->addCycle("Times Per Spot", "times", 1, { 100.f, 138.f });
        this->addCycle("Deaths", "deaths", 0, { 100.f, 106.f });

        auto where = [] { return std::string(option("die-random") ? "Die At: Random" : "Die At: Start"); };
        this->addButton({ 100.f, 74.f }, where(), [where] {
            Mod::get()->setSavedValue("die-random", !option("die-random"));
            return where();
        });

        this->addClear("Clear Death Spots", levelKey("spots", level), { 100.f, 42.f });
        this->addToggle("Rainbow Dot", "opt-rainbow", { 280.f, 170.f });
        this->addToggle("Click Pop", "opt-pop", { 280.f, 138.f });
        this->addToggle("Click Counter", "opt-counter", { 280.f, 106.f });
        this->addClear("Clear Finger Path", levelKey("path", level), { 280.f, 74.f });
        this->addClear("Reset Click Check", levelKey("react2", level), { 280.f, 42.f });
        return true;
    }

    void addButton(CCPoint pos, std::string text, std::function<std::string()> tap) {
        auto sprite = ButtonSprite::create(text.c_str());
        sprite->setScale(0.5f);
        auto button = CCMenuItemExt::createSpriteExtra(sprite, [sprite, tap](auto) {
            sprite->setString(tap().c_str());
        });
        button->setPosition(pos);
        m_menu->addChild(button);
    }

    void addToggle(char const* name, char const* key, CCPoint pos) {
        auto text = [name, key] { return fmt::format("{}: {}", name, option(key) ? "ON" : "OFF"); };
        this->addButton(pos, text(), [text, key] {
            Mod::get()->setSavedValue(key, !option(key));
            return text();
        });
    }

    void addCycle(char const* name, char const* key, int low, CCPoint pos) {
        auto text = [name, key, low] { return fmt::format("{}: {}", name, std::max<int64_t>(low, number(key))); };
        this->addButton(pos, text(), [text, key, low] {
            int64_t value = std::max<int64_t>(low, number(key)) + 1;
            Mod::get()->setSavedValue<int64_t>(key, value > 10 ? low : value);
            return text();
        });
    }

    void addClear(char const* name, std::string key, CCPoint pos) {
        this->addButton(pos, name, [key] {
            Mod::get()->setSavedValue(key, Doubles {});
            return std::string("Done");
        });
    }

public:
    static MenuPanel* create(GJGameLevel* level) {
        auto ret = new MenuPanel();
        if (ret->init(level)) {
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
        bool jump = button == static_cast<int>(PlayerButton::Jump)
            && static_cast<GJBaseGameLayer*>(PlayLayer::get()) == this;
        bool bot = jump && down && (inputLocked() || !activeFinger());

        GJBaseGameLayer::handleButton(down, button, isPlayer1);
        if (!jump) return;
        int player = isPlayer1 ? 0 : 1;

        if (down) {
            if (bot) g_botPresses++;
            g_stats.press(player, m_gameState.m_levelTime);
            if (g_dots) g_dots->press(player, bot);
        } else {
            g_stats.held[player] = false;
            if (g_dots) g_dots->release(player);
        }
    }
};

class $modify(PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        g_botPresses = 0;
        g_stats = Stats {};
        g_plan = DeathPlan {};
        g_plan.spots = saved(levelKey("spots", level));
        g_plan.roll();
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        if (!flag("enabled")) return true;
        if (auto dots = ClickDots::create(levelKey("path", level))) this->addChild(dots, 10000);
        return true;
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (m_isPracticeMode || option("rec-deaths") || g_botPresses == 0) return;
        if (!m_player1 || m_player1->m_isDead) return;
        if (g_plan.shouldDie(this->getCurrentPercent(), g_stats.clicks)) {
            this->destroyPlayer(m_player1, nullptr);
        }
    }

    void resetLevel() {
        g_stats.commit(m_level);
        if (option("rec-deaths") && m_isPracticeMode && m_player1 && m_player1->m_isDead) {
            g_plan.recorded.push_back(this->getCurrentPercent());
        }
        if (g_plan.dying) g_plan.done++;
        g_plan.roll();
        PlayLayer::resetLevel();
        g_stats = Stats {};
        if (g_dots) g_dots->reset();
    }

    void levelComplete() {
        g_stats.commit(m_level);
        if (g_dots) g_dots->save();
        if (option("rec-deaths") && m_isPracticeMode) {
            Mod::get()->setSavedValue(levelKey("spots", m_level), g_plan.recorded);
            Mod::get()->setSavedValue("rec-deaths", false);
            g_plan.spots = g_plan.recorded;
        }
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
        auto button = CCMenuItemSpriteExtra::create(sprite, this, menu_selector(SecretInfoLayer::onSecret));
        button->setPosition(m_buttonMenu->convertToNodeSpace({ 22.f, winSize().height / 2.f }));
        m_buttonMenu->addChild(button);
        return true;
    }

    void onSecret(CCObject*) {
        if (!m_level) return;
        if (auto panel = MenuPanel::create(m_level)) panel->show();
    }
};

class $modify(LevelInfoLayer) {
    bool init(GJGameLevel* level, bool challenge) {
        if (!LevelInfoLayer::init(level, challenge)) return false;
        auto data = saved(levelKey("react2", level));
        if (data.size() < 2) return true;

        int peak = static_cast<int>(data[0]);
        bool inhuman = peak > setting("max-cps");
        auto text = fmt::format("{}\nPeak {} CPS", inhuman ? "Inhuman" : "Human-like", peak);
        auto label = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
        label->setScale(0.3f);
        label->setAnchorPoint({ 1.f, 0.5f });
        label->setColor(inhuman ? ccColor3B { 255, 80, 80 } : ccColor3B { 80, 255, 80 });

        CCPoint pos { winSize().width - 60.f, winSize().height / 2.f };
        if (auto info = this->getChildByIDRecursive("info-button")) {
            pos = this->convertToNodeSpace(info->getParent()->convertToWorldSpace(info->getPosition()));
            pos.x -= info->getScaledContentSize().width / 2.f + 6.f;
        }
        label->setPosition(pos);
        this->addChild(label, 100);
        return true;
    }
};
