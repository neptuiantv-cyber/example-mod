#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/UILayer.hpp>

using namespace geode::prelude;

namespace {
    bool g_fingerDown = false;
    CCPoint g_touch;
    CCSprite* g_dot = nullptr;
}

class $modify(DotUILayer, UILayer) {
    bool ccTouchBegan(CCTouch* touch, CCEvent* event) {
        g_touch = touch->getLocation();
        g_fingerDown = true;
        return UILayer::ccTouchBegan(touch, event);
    }

    void ccTouchMoved(CCTouch* touch, CCEvent* event) {
        g_touch = touch->getLocation();
        if (g_dot && g_fingerDown && g_dot->isVisible()) g_dot->setPosition(g_touch);
        UILayer::ccTouchMoved(touch, event);
    }

    void ccTouchEnded(CCTouch* touch, CCEvent* event) {
        g_fingerDown = false;
        UILayer::ccTouchEnded(touch, event);
    }
};

class $modify(DotGameLayer, GJBaseGameLayer) {
    static void onModify(auto& self) {
        (void)self.setHookPriorityPre("GJBaseGameLayer::handleButton", Priority::Late);
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);

        if (!g_dot || button != 1 || static_cast<GJBaseGameLayer*>(PlayLayer::get()) != this) return;

        g_dot->stopAllActions();
        if (!down) {
            g_dot->runAction(CCSequence::create(CCDelayTime::create(0.1f), CCHide::create(), nullptr));
            return;
        }

        auto win = CCDirector::get()->getWinSize();
        bool left = Mod::get()->getSettingValue<std::string>("side") == "Left";
        CCPoint side { win.width * (left ? 0.15f : 0.85f), win.height * 0.3f };
        g_dot->setPosition(g_fingerDown ? g_touch : side);
        g_dot->setVisible(true);
    }
};

class $modify(DotPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        g_fingerDown = false;
        g_dot = nullptr;
        if (!PlayLayer::init(level, dontCreateObjects)) return false;

        g_dot = CCSprite::createWithSpriteFrameName("d_circle_01_001.png");
        if (!g_dot) return true;

        float size = Mod::get()->getSettingValue<int64_t>("size");
        g_dot->setScale(size / g_dot->getContentSize().width);
        g_dot->setOpacity(Mod::get()->getSettingValue<int64_t>("opacity") * 255 / 100);
        g_dot->setVisible(false);
        m_uiLayer->addChild(g_dot, 10001);
        return true;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        g_fingerDown = false;
        if (g_dot) g_dot->setVisible(false);
    }

    void onQuit() {
        g_dot = nullptr;
        PlayLayer::onQuit();
    }
};
