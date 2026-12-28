#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/UILayer.hpp>

using namespace geode::prelude;

namespace {
    float g_speed = 1.f;
    bool g_noclip = false;
    bool g_cheated = false;
    bool g_fingerDown = false;
    bool g_touched = false;
    CCPoint g_touch;
    CCDrawNode* g_qolDot = nullptr;
    CCLabelBMFont* g_cheatLabel = nullptr;

    bool dotOn() { return !Mod::get()->getSavedValue<bool>("qol-dot-off"); }

    void applySpeed(float speed) {
        CCDirector::get()->getScheduler()->setTimeScale(speed);
    }
}

class $modify(QolUILayer, UILayer) {
    bool ccTouchBegan(CCTouch* touch, CCEvent* event) {
        g_touch = touch->getLocation();
        g_fingerDown = true;
        g_touched = true;
        return UILayer::ccTouchBegan(touch, event);
    }

    void ccTouchMoved(CCTouch* touch, CCEvent* event) {
        g_touch = touch->getLocation();
        UILayer::ccTouchMoved(touch, event);
    }

    void ccTouchEnded(CCTouch* touch, CCEvent* event) {
        g_fingerDown = false;
        UILayer::ccTouchEnded(touch, event);
    }
};

class $modify(QolGameLayer, GJBaseGameLayer) {
    static void onModify(auto& self) {
        (void)self.setHookPriorityPre("GJBaseGameLayer::handleButton", Priority::Late);
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);

        if (button != 1 || static_cast<GJBaseGameLayer*>(PlayLayer::get()) != this) return;
        if (down && !g_fingerDown && g_touched) g_cheated = true;
        if (!g_qolDot) return;

        g_qolDot->stopAllActions();
        if (!down) {
            g_qolDot->runAction(CCSequence::create(CCDelayTime::create(0.1f), CCHide::create(), nullptr));
            return;
        }

        auto win = CCDirector::get()->getWinSize();
        bool left = Mod::get()->getSettingValue<std::string>("side") == "Left";
        CCPoint side { win.width * (left ? 0.15f : 0.85f), win.height * 0.3f };
        g_qolDot->setPosition(g_fingerDown ? g_touch : side);
        g_qolDot->setVisible(dotOn());
    }
};

class $modify(QolPlayLayer, PlayLayer) {
    struct Fields {
        CCMenu* panel = nullptr;
        bool open = false;
    };

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        g_speed = 1.f;
        g_noclip = false;
        g_cheated = false;
        g_fingerDown = false;
        g_qolDot = nullptr;
        g_cheatLabel = nullptr;
        if (!PlayLayer::init(level, dontCreateObjects)) return false;

        auto win = CCDirector::get()->getWinSize();
        float size = Mod::get()->getSettingValue<int64_t>("size");
        float alpha = Mod::get()->getSettingValue<int64_t>("opacity") / 100.f;

        g_qolDot = CCDrawNode::create();
        g_qolDot->setBlendFunc({ GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA });
        g_qolDot->drawDot({ 0.f, 0.f }, size / 2.f, { 1.f, 1.f, 1.f, alpha });
        g_qolDot->setVisible(false);
        m_uiLayer->addChild(g_qolDot, 10001);

        g_cheatLabel = CCLabelBMFont::create("CHEATS", "bigFont.fnt");
        g_cheatLabel->setScale(0.3f);
        g_cheatLabel->setColor({ 255, 90, 90 });
        g_cheatLabel->setPosition({ win.width / 2.f, 12.f });
        g_cheatLabel->setVisible(false);
        m_uiLayer->addChild(g_cheatLabel, 10001);

        auto main = CCMenu::create();
        main->setPosition({ 0.f, 0.f });
        main->setTouchPriority(-500);
        this->addQolButton(main, "QoL", { win.width - 30.f, win.height * 0.72f }, [this](auto) {
            this->togglePanel();
        });
        m_uiLayer->addChild(main, 101);

        auto panel = CCMenu::create();
        panel->setPosition({ 150.f, 0.f });
        panel->setTouchPriority(-500);
        panel->setVisible(false);
        float x = win.width - 46.f;

        this->addQolButton(panel, "Speed 1x", { x, win.height * 0.58f }, [this](CCMenuItemSpriteExtra* sender) {
            float speeds[] = { 1.f, 1.25f, 1.5f, 2.f, 0.25f, 0.5f, 0.75f };
            int next = 0;
            for (int i = 0; i < 7; i++) {
                if (speeds[i] == g_speed) next = (i + 1) % 7;
            }
            g_speed = speeds[next];
            applySpeed(g_speed);
            this->setQolText(sender, fmt::format("Speed {}x", g_speed));
        });

        this->addQolButton(panel, "Noclip: OFF", { x, win.height * 0.46f }, [this](CCMenuItemSpriteExtra* sender) {
            g_noclip = !g_noclip;
            this->setQolText(sender, g_noclip ? "Noclip: ON" : "Noclip: OFF");
        });

        auto dotText = dotOn() ? "Dot: ON" : "Dot: OFF";
        this->addQolButton(panel, dotText, { x, win.height * 0.34f }, [this](CCMenuItemSpriteExtra* sender) {
            bool off = dotOn();
            Mod::get()->setSavedValue("qol-dot-off", off);
            if (off) g_qolDot->setVisible(false);
            this->setQolText(sender, off ? "Dot: OFF" : "Dot: ON");
        });

        this->addQolButton(panel, "Restart", { x, win.height * 0.22f }, [this](auto) {
            this->resetLevelFromStart();
        });

        m_uiLayer->addChild(panel, 101);
        m_fields->panel = panel;
        return true;
    }

    void addQolButton(CCMenu* menu, char const* text, CCPoint pos, std::function<void(CCMenuItemSpriteExtra*)> tap) {
        auto sprite = ButtonSprite::create(text);
        sprite->setScale(0.5f);
        sprite->setCascadeOpacityEnabled(true);
        sprite->setOpacity(170);
        auto button = CCMenuItemExt::createSpriteExtra(sprite, [tap](CCMenuItemSpriteExtra* sender) {
            tap(sender);
        });
        button->setPosition(pos);
        menu->addChild(button);
    }

    void setQolText(CCMenuItemSpriteExtra* button, std::string const& text) {
        static_cast<ButtonSprite*>(button->getNormalImage())->setString(text.c_str());
    }

    void togglePanel() {
        auto panel = m_fields->panel;
        bool open = !m_fields->open;
        m_fields->open = open;
        panel->stopAllActions();

        if (open) {
            panel->setVisible(true);
            panel->runAction(CCEaseBackOut::create(CCMoveTo::create(0.3f, { 0.f, 0.f })));
        } else {
            panel->runAction(CCSequence::create(
                CCEaseExponentialOut::create(CCMoveTo::create(0.25f, { 150.f, 0.f })),
                CCHide::create(),
                nullptr
            ));
        }
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (g_speed != 1.f || g_noclip) g_cheated = true;
        if (g_cheatLabel) g_cheatLabel->setVisible(g_cheated);
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (g_noclip && object && object != m_anticheatSpike) return;

        bool testMode = m_isTestMode;
        if (g_cheated) m_isTestMode = true;
        PlayLayer::destroyPlayer(player, object);
        m_isTestMode = testMode;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        g_cheated = g_speed != 1.f || g_noclip;
        g_fingerDown = false;
        if (g_qolDot) g_qolDot->setVisible(false);
    }

    void levelComplete() {
        bool testMode = m_isTestMode;
        if (g_cheated) m_isTestMode = true;
        PlayLayer::levelComplete();
        m_isTestMode = testMode;
    }

    void onQuit() {
        applySpeed(1.f);
        g_qolDot = nullptr;
        g_cheatLabel = nullptr;
        PlayLayer::onQuit();
    }
};
