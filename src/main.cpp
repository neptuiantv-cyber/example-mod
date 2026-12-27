#include <Geode/Geode.hpp>
#include <Geode/modify/CCTouchDispatcher.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <random>

using namespace geode::prelude;
using Doubles = std::vector<double>;

struct Input { int frame; int kind; int button; int player; float x; float y; };

struct Bot {
    std::vector<Input> inputs;
    Doubles spots;
    bool recording = false;
    bool playing = false;
    bool injecting = false;
    bool resetting = false;
    bool dying = false;
    bool held[2][4] = {};
    size_t index = 0;
    int done = 0;
    float randomTarget = 0.f;
    CCNode* dot = nullptr;
    CCLabelBMFont* label = nullptr;
};

static Bot g_bot;
static CCPoint g_finger;

static int64_t times() { return Mod::get()->getSavedValue<int64_t>("times"); }
static bool dotEnabled() { return !Mod::get()->getSavedValue<bool>("dot-off"); }
static Mod* cbfMod() { return Loader::get()->getLoadedMod("syzzi.click_between_frames"); }

static bool cbfOn() {
    return cbfMod() && !cbfMod()->getSettingValue<bool>("soft-toggle");
}

static void setCbf(bool on) {
    if (cbfMod()) cbfMod()->setSettingValue<bool>("soft-toggle", !on);
}

static std::string cbfText() {
    if (!cbfMod()) return "CBF: None";
    return cbfOn() ? "CBF: ON" : "CBF: OFF";
}

static std::string levelKey(char const* prefix, GJGameLevel* level) {
    return fmt::format("{}-{}-{}", prefix, level->m_levelID.value(), std::string(level->m_levelName));
}

static void setStatus() {
    if (!g_bot.label) return;
    g_bot.label->setString(g_bot.recording ? "REC" : g_bot.playing ? "BOT REPLAY" : "Ready");
}

static CCPoint dotPosition(CCPoint finger) {
    auto win = CCDirector::get()->getWinSize();
    auto side = Mod::get()->getSettingValue<std::string>("side");
    if (side == "Left") return { win.width * 0.15f, win.height * 0.3f };
    if (side == "Right") return { win.width * 0.85f, win.height * 0.3f };
    return { finger.x * win.width, finger.y * win.height };
}

static CCPoint fingerNow() {
    auto win = CCDirector::get()->getWinSize();
    return { g_finger.x / win.width, g_finger.y / win.height };
}

static void showDot(CCPoint finger) {
    if (!g_bot.dot || !dotEnabled()) return;
    g_bot.dot->stopAllActions();
    g_bot.dot->setPosition(dotPosition(finger));
    g_bot.dot->setVisible(true);
}

static void hideDot() {
    if (!g_bot.dot) return;
    g_bot.dot->stopAllActions();
    g_bot.dot->runAction(CCSequence::create(CCDelayTime::create(0.1f), CCHide::create(), nullptr));
}

static CCNode* makeDot() {
    float size = Mod::get()->getSettingValue<int64_t>("size");
    auto opacity = Mod::get()->getSettingValue<int64_t>("opacity");

    if (auto sprite = CCSprite::createWithSpriteFrameName("d_circle_01_001.png")) {
        sprite->setScale(size / sprite->getContentSize().width);
        sprite->setOpacity(opacity * 255 / 100);
        return sprite;
    }

    auto draw = CCDrawNode::create();
    draw->drawDot({ 0.f, 0.f }, size / 2.f, { 1.f, 1.f, 1.f, opacity / 100.f });
    return draw;
}

static void addInput(int frame, int kind, int button, int player) {
    auto pos = fingerNow();
    g_bot.inputs.push_back({ frame, kind, button, player, pos.x, pos.y });
}

static void saveMacro(GJGameLevel* level) {
    Doubles data;
    for (auto& i : g_bot.inputs) {
        data.insert(data.end(), {
            double(i.frame), double(i.kind), double(i.button), double(i.player), i.x, i.y
        });
    }
    Mod::get()->setSavedValue(levelKey("macro", level), data);
    Mod::get()->setSavedValue(levelKey("spots", level), g_bot.spots);
}

static void loadMacro(GJGameLevel* level) {
    auto data = Mod::get()->getSavedValue<Doubles>(levelKey("macro", level));
    for (size_t i = 0; i + 6 <= data.size(); i += 6) {
        g_bot.inputs.push_back({
            int(data[i]), int(data[i + 1]), int(data[i + 2]), int(data[i + 3]),
            float(data[i + 4]), float(data[i + 5])
        });
    }
    g_bot.spots = Mod::get()->getSavedValue<Doubles>(levelKey("spots", level));
}

class $modify(CCTouchDispatcher) {
    void touches(CCSet* set, CCEvent* event, unsigned int type) {
        for (auto it = set->begin(); it != set->end(); ++it) {
            g_finger = static_cast<CCTouch*>(*it)->getLocation();
        }
        if (PlayLayer::get() && !g_bot.playing) {
            if (type == CCTOUCHBEGAN || type == CCTOUCHMOVED) showDot(fingerNow());
            else hideDot();
        }
        CCTouchDispatcher::touches(set, event, type);
    }
};

class $modify(GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        bool mine = static_cast<GJBaseGameLayer*>(PlayLayer::get()) == this;
        if (mine && g_bot.playing && !g_bot.injecting && !g_bot.resetting) return;

        GJBaseGameLayer::handleButton(down, button, isPlayer1);

        if (!mine || !g_bot.recording || g_bot.resetting || button < 1 || button > 3) return;
        int player = isPlayer1 ? 0 : 1;
        g_bot.held[player][button] = down;
        addInput(m_gameState.m_currentProgress, down ? 1 : 0, button, player);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (static_cast<GJBaseGameLayer*>(PlayLayer::get()) == this) {
            int frame = m_gameState.m_currentProgress;

            while (g_bot.playing && g_bot.index < g_bot.inputs.size()
                && g_bot.inputs[g_bot.index].frame <= frame) {
                auto input = g_bot.inputs[g_bot.index++];
                if (input.kind != 2) {
                    g_bot.injecting = true;
                    this->handleButton(input.kind == 1, input.button, input.player == 0);
                    g_bot.injecting = false;
                }
                if (input.kind == 0) hideDot();
                else showDot({ input.x, input.y });
            }

            bool holding = g_bot.held[0][1] || g_bot.held[1][1];
            if (g_bot.recording && holding && !g_bot.inputs.empty()) {
                auto pos = fingerNow();
                auto& last = g_bot.inputs.back();
                if (std::abs(pos.x - last.x) + std::abs(pos.y - last.y) > 0.005f) {
                    addInput(frame, 2, 1, 0);
                }
            }
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }
};

class $modify(BotLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        g_bot = Bot {};
        loadMacro(level);
        if (!PlayLayer::init(level, dontCreateObjects)) return false;

        auto win = CCDirector::get()->getWinSize();

        g_bot.dot = makeDot();
        g_bot.dot->setVisible(false);
        m_uiLayer->addChild(g_bot.dot, 10000);

        g_bot.label = CCLabelBMFont::create("Ready", "bigFont.fnt");
        g_bot.label->setScale(0.35f);
        g_bot.label->setPosition({ win.width / 2.f, win.height - 24.f });
        m_uiLayer->addChild(g_bot.label, 10000);

        auto menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        menu->setTouchPriority(-500);
        this->addButton(menu, "Rec", menu_selector(BotLayer::onRec), win.height * 0.72f);
        this->addButton(menu, "Play", menu_selector(BotLayer::onPlayMacro), win.height * 0.60f);
        auto deaths = fmt::format("Deaths x{}", times());
        this->addButton(menu, deaths.c_str(), menu_selector(BotLayer::onDeaths), win.height * 0.48f);
        auto dotText = dotEnabled() ? "Dot: ON" : "Dot: OFF";
        this->addButton(menu, dotText, menu_selector(BotLayer::onDot), win.height * 0.36f);
        this->addButton(menu, cbfText().c_str(), menu_selector(BotLayer::onCbf), win.height * 0.24f);
        m_uiLayer->addChild(menu, 100);
        return true;
    }

    void addButton(CCMenu* menu, char const* text, SEL_MenuHandler action, float y) {
        auto sprite = ButtonSprite::create(text);
        sprite->setScale(0.5f);
        sprite->setCascadeOpacityEnabled(true);
        sprite->setOpacity(150);
        auto button = CCMenuItemSpriteExtra::create(sprite, this, action);
        button->setPosition({ 36.f, y });
        menu->addChild(button);
    }

    void setButtonText(CCObject* sender, std::string const& text) {
        auto button = static_cast<CCMenuItemSpriteExtra*>(sender);
        static_cast<ButtonSprite*>(button->getNormalImage())->setString(text.c_str());
    }

    void onRec(CCObject*) {
        if (g_bot.recording) {
            g_bot.recording = false;
            saveMacro(m_level);
        } else {
            setCbf(false);
            g_bot.playing = false;
            g_bot.recording = true;
            g_bot.inputs.clear();
            g_bot.spots.clear();
            this->resetLevelFromStart();
        }
        setStatus();
    }

    void onPlayMacro(CCObject*) {
        if (g_bot.playing) {
            g_bot.playing = false;
        } else {
            if (g_bot.recording) saveMacro(m_level);
            g_bot.recording = false;
            if (g_bot.inputs.empty()) {
                Notification::create("No macro recorded yet")->show();
            } else {
                setCbf(false);
                g_bot.playing = true;
                g_bot.done = 0;
                this->resetLevelFromStart();
            }
        }
        setStatus();
    }

    void onDeaths(CCObject* sender) {
        int64_t value = (times() + 1) % 11;
        Mod::get()->setSavedValue<int64_t>("times", value);
        this->setButtonText(sender, fmt::format("Deaths x{}", value));
    }

    void onDot(CCObject* sender) {
        bool off = dotEnabled();
        Mod::get()->setSavedValue("dot-off", off);
        if (off && g_bot.dot) g_bot.dot->setVisible(false);
        this->setButtonText(sender, off ? "Dot: OFF" : "Dot: ON");
    }

    void onCbf(CCObject* sender) {
        if (!cbfMod()) {
            Notification::create("Install Click Between Frames first")->show();
        } else if (g_bot.recording || g_bot.playing) {
            Notification::create("Stop Rec or Play first")->show();
        } else {
            setCbf(!cbfOn());
        }
        this->setButtonText(sender, cbfText());
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (!g_bot.playing || g_bot.dying || m_isPracticeMode) return;
        if (!m_player1 || m_player1->m_isDead || times() == 0) return;

        float percent = this->getCurrentPercent();
        bool die = false;
        if (g_bot.spots.empty()) {
            die = g_bot.done < times() && percent >= g_bot.randomTarget;
        } else {
            auto spot = static_cast<size_t>(g_bot.done / times());
            die = spot < g_bot.spots.size() && percent >= g_bot.spots[spot];
        }
        if (die) {
            g_bot.dying = true;
            this->destroyPlayer(m_player1, nullptr);
        }
    }

    void resetLevel() {
        static std::mt19937 rng { std::random_device {}() };
        if (g_bot.recording && m_isPracticeMode && m_player1 && m_player1->m_isDead) {
            g_bot.spots.push_back(this->getCurrentPercent());
        }
        if (g_bot.dying) g_bot.done++;
        g_bot.dying = false;
        g_bot.randomTarget = std::uniform_real_distribution<float>(5.f, 85.f)(rng);

        g_bot.resetting = true;
        PlayLayer::resetLevel();
        g_bot.resetting = false;

        int frame = m_gameState.m_currentProgress;
        if (g_bot.recording) {
            std::erase_if(g_bot.inputs, [&](Input const& i) { return i.frame >= frame; });
            for (int player = 0; player < 2; player++) {
                for (int button = 1; button <= 3; button++) {
                    if (g_bot.held[player][button] && frame > 0) addInput(frame, 0, button, player);
                    g_bot.held[player][button] = false;
                }
            }
        }
        g_bot.index = 0;
        while (g_bot.index < g_bot.inputs.size() && g_bot.inputs[g_bot.index].frame < frame) {
            g_bot.index++;
        }
        if (g_bot.dot) g_bot.dot->setVisible(false);
    }

    void levelComplete() {
        if (g_bot.recording) {
            g_bot.recording = false;
            saveMacro(m_level);
            setStatus();
        }
        g_bot.done = 0;
        PlayLayer::levelComplete();
    }
};
