#include "tracker.hpp"
#include <Geode/modify/LevelInfoLayer.hpp>

using namespace geode::prelude;

class ReportWindow : public geode::Popup {
    GJGameLevel* m_level = nullptr;
    CCNode* m_content = nullptr;
    CCMenu* m_menu = nullptr;
    int m_tab = 0;
    int m_run = 0;
    int m_page = 0;

    void line(std::string const& text, float y, ccColor3B color = { 255, 255, 255 }) {
        auto label = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
        label->setScale(0.35f);
        label->setColor(color);
        label->setPosition({ 170.f, y });
        m_content->addChild(label);
    }

    void button(char const* text, CCPoint pos, std::function<void()> tap) {
        auto sprite = ButtonSprite::create(text);
        sprite->setScale(0.5f);
        auto item = CCMenuItemExt::createSpriteExtra(sprite, [tap](auto) { tap(); });
        item->setPosition(pos);
        m_menu->addChild(item);
    }

    void showClicks() {
        auto runs = tracker::loadRuns(m_level);
        if (runs.empty()) return this->line("No clicks saved yet", 130.f);

        int count = runs.size();
        m_run = (m_run + count) % count;
        auto& run = runs[count - 1 - m_run];
        int clicks = (run.size() - tracker::HEADER) / 2;
        int pages = std::max(1, (clicks + 6) / 7);
        m_page = (m_page + pages) % pages;

        this->line(fmt::format(
            "Run {}/{}  {}  {}%  Page {}/{}", m_run + 1, count,
            run[tracker::PRACTICE] ? "Practice" : "Normal", run[tracker::PERCENT], m_page + 1, pages
        ), 195.f, { 255, 220, 90 });

        for (int i = 0; i < 7 && m_page * 7 + i < clicks; i++) {
            int index = m_page * 7 + i;
            int at = tracker::HEADER + index * 2;
            this->line(fmt::format(
                "#{}  at {:.2f}s  held {:.0f} ms",
                index + 1, run[at] / 240.0, tracker::toMs(run[at + 1])
            ), 174.f - i * 18.f);
        }
    }

    void showDeaths() {
        auto spots = tracker::hotspots(tracker::loadDeaths(m_level));
        if (spots.empty()) return this->line("No deaths saved yet", 130.f);
        for (size_t i = 0; i < spots.size(); i++) {
            auto& s = spots[i];
            this->line(fmt::format(
                "{}%: {} deaths ({} near it, +/-2%)", s.percent, s.exact, s.nearby
            ), 185.f - i * 24.f);
        }
    }

    void showPatterns() {
        auto p = tracker::analyze(tracker::loadRuns(m_level));
        this->line(fmt::format("Saved clicks: {}", p.clicks), 190.f);
        this->line(fmt::format("Average hold: {:.0f} ms", p.average * 1000.0 / 240.0), 168.f);
        this->line(fmt::format("Longest hold: {:.0f} ms", tracker::toMs(p.longest)), 146.f);
        this->line(fmt::format("Shortest hold: {:.0f} ms", tracker::toMs(p.shortest)), 124.f);
        this->line(fmt::format("Practice runs: {}", p.practice), 102.f);
        this->line(fmt::format("Exact repeats: {}", p.identical), 80.f);

        if (p.identical > 0) this->line("BOT-LIKE PATTERN", 55.f, { 255, 80, 90 });
        else if (p.practice < 2) this->line("NOT ENOUGH DATA", 55.f, { 170, 170, 180 });
        else this->line("NO EXACT REPEATS", 55.f, { 80, 255, 140 });
    }

    void refresh() {
        m_content->removeAllChildren();
        if (m_tab == 0) this->showClicks();
        else if (m_tab == 1) this->showDeaths();
        else this->showPatterns();

        m_content->setPositionX(-30.f);
        m_content->runAction(CCEaseExponentialOut::create(CCMoveTo::create(0.3f, { 0.f, 0.f })));
    }

    void open(int tab) {
        m_tab = tab;
        m_page = 0;
        this->refresh();
    }

    bool init(GJGameLevel* level) {
        if (!Popup::init(340.f, 270.f)) return false;
        m_level = level;
        this->setTitle("Analysis");

        m_content = CCNode::create();
        m_mainLayer->addChild(m_content);
        m_menu = CCMenu::create();
        m_menu->setPosition({ 0.f, 0.f });
        m_mainLayer->addChild(m_menu);

        this->button("Clicks", { 70.f, 222.f }, [this] { this->open(0); });
        this->button("Deaths", { 170.f, 222.f }, [this] { this->open(1); });
        this->button("Patterns", { 270.f, 222.f }, [this] { this->open(2); });
        this->button("Run", { 60.f, 25.f }, [this] { m_run++; this->open(0); });
        this->button("Prev", { 130.f, 25.f }, [this] { m_page--; m_tab = 0; this->refresh(); });
        this->button("Next", { 200.f, 25.f }, [this] { m_page++; m_tab = 0; this->refresh(); });
        this->button("Clear", { 280.f, 25.f }, [this] {
            tracker::clear(m_level);
            this->refresh();
        });

        this->refresh();
        return true;
    }

public:
    static ReportWindow* create(GJGameLevel* level) {
        auto ret = new ReportWindow();
        if (ret->init(level)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

class $modify(ReportLevelInfo, LevelInfoLayer) {
    bool init(GJGameLevel* level, bool challenge) {
        if (!LevelInfoLayer::init(level, challenge)) return false;

        auto sprite = ButtonSprite::create("Analysis");
        sprite->setScale(0.5f);
        auto button = CCMenuItemExt::createSpriteExtra(sprite, [level](auto) {
            if (auto window = ReportWindow::create(level)) window->show();
        });

        auto menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        button->setPosition({ 45.f, CCDirector::get()->getWinSize().height * 0.44f });
        menu->addChild(button);
        this->addChild(menu, 100);
        return true;
    }
};
