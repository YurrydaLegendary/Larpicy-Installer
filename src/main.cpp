#include <Geode/Geode.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <sstream>
using namespace geode::prelude;

struct Input { int frame; bool down; bool p1; };
static std::vector<Input> s_inputs;
static size_t s_next = 0;
static int s_mode = 0;
static bool s_held = false;
static int s_deaths = 0, s_retries = 0;
static size_t s_best = 0, s_reached = 0;
static std::vector<int> s_cps;
static std::vector<bool> s_plan, s_bestPlan; // 0 off, 1 record, 2 replay

static bool s_ready = false;
static bool installed() { return s_ready; }
static int frameOf(GJBaseGameLayer* game) {
    return static_cast<int>(game->m_gameState.m_levelTime * 240.0);
}
static auto pathFor(PlayLayer* play) {
    return Mod::get()->getSaveDir() / (std::to_string(play->m_level->m_levelID.value()) + ".txt");
}

static void larpSound(int fps) {
    float speed = fps == 30 ? 1.5f : fps == 60 ? 1.05f : fps == 120 ? 0.74f : fps == 480 ? 0.35f : 0.5f;
    FMODAudioEngine::sharedEngine()->playEffect("gold01.ogg", speed, 1.f, 1.f);
    Notification::create(fps >= 1000 ? std::string("1000+") : std::to_string(fps))->show();
}

static void pathDied(PlayLayer* play) {
    static int tries = 0;
    s_deaths++;
    s_retries++;
    if (s_reached + 1 > s_best && s_reached < s_plan.size()) {
        s_best = s_reached + 1;
        s_bestPlan.assign(s_plan.begin(), s_plan.begin() + s_best);
        tries = 0;
    } else tries++;
    if (tries >= 360) {
        if (!s_cps.empty()) {
            play->removeCheckpoint(false);
            s_cps.pop_back();
        }
        tries = s_retries = 0;
        s_best = 0;
        s_bestPlan.clear();
    }
    int from = s_cps.empty() ? 0 : s_cps.back();
    std::erase_if(s_inputs, [from](Input const& i) { return i.frame >= from; });
    size_t lengths[] = {2, 8, 30};
    size_t back = tries % 120 + 1;
    s_plan = s_bestPlan;
    s_plan.resize(s_plan.size() > back ? s_plan.size() - back : 0);
    if (!s_bestPlan.empty()) {
        bool last = !s_plan.empty() && s_plan.back();
        s_plan.insert(s_plan.end(), lengths[tries / 120 % 3], !last);
        s_plan.push_back(last);
    }
    s_held = false;
    s_reached = 0;
}

static void pathUpdate(GJBaseGameLayer* game) {
    auto play = PlayLayer::get();
    auto clock = CCDirector::get()->getScheduler();
    if (play && s_mode == 3) clock->setTimeScale(3.f);
    else if (clock->getTimeScale() == 3.f) clock->setTimeScale(1.f);
    auto label = static_cast<CCLabelBMFont*>(game->getChildByID("larp-path"_spr));
    if (!play || s_mode != 3) {
        if (label) label->setVisible(false);
        return;
    }
    if (!label) {
        auto size = CCDirector::get()->getWinSize();
        label = CCLabelBMFont::create("", "bigFont.fnt");
        label->setID("larp-path"_spr);
        label->setColor({40, 140, 255});
        label->setScale(0.4f);
        label->setAnchorPoint({1.f, 1.f});
        label->setPosition({size.width - 5.f, size.height - 20.f});
        game->addChild(label, 1000);
    }
    label->setVisible(true);
    int from = s_cps.empty() ? 0 : s_cps.back();
    if (!game->m_player1->m_isDead && frameOf(game) - from >= 360) {
        if (s_held) {
            game->handleButton(false, 1, true);
            if (!s_inputs.empty()) s_inputs.back().frame--;
            s_held = false;
        }
        s_cps.push_back(frameOf(game));
        play->markCheckpoint();
        s_plan.clear();
        s_bestPlan.clear();
        s_best = s_reached = 0;
        s_retries = 0;
    }
    label->setString(("Finding path\nFrames : " + std::to_string(frameOf(game)) +
        "\nCheckpoints placed : " + std::to_string(s_cps.size()) +
        "\nDeaths : " + std::to_string(s_deaths) +
        "\nRetries : " + std::to_string(s_retries)).c_str());
}

class $modify(LarpMenu, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        static bool loaded = false;
        if (!loaded) {
            loaded = true;
            s_ready = Mod::get()->getSavedValue<bool>("counterDownloaded");
        }
        auto icon = CCSprite::create("rook.png"_spr);
        if (!icon) icon = CCSprite::createWithSpriteFrameName("GJ_likeBtn_001.png");
        icon->setScale(42.f / icon->getContentSize().width);
        auto button = CCMenuItemSpriteExtra::create(icon, this, menu_selector(LarpMenu::onLarpicy));
        if (auto menu = this->getChildByID("bottom-menu")) {
            menu->addChild(button);
            menu->updateLayout();
        }
        return true;
    }
    void onLarpBishop(CCObject*) {
        if (installed()) return openSettingsPopup(Mod::get());
        Notification::create("Install it with the rook first")->show();
    }
    void onLarpicy(CCObject*) {
        bool got = Mod::get()->getSavedValue<bool>("counterDownloaded");
        std::string state = installed() ? "READY" : got ? "restart needed" : "not downloaded";
        std::string text = "Frame Counter: " + state +
            "\nPathfinder: " + state + "\nYurri Hax: COMING SOON\nYurri Auto Layout: COMING SOON"
            "\nYurri Auto Deco: COMING SOON\nYurri Co Edit: COMING SOON";
        createQuickPopup("Larpicy Installer", text, "Close", installed() ? "OK" : got ? "Restart" : "Download",
            [got](auto, bool yes) {
                if (!yes || installed()) return;
                if (got) { utils::game::restart(true); return; }
                Mod::get()->setSavedValue("counterDownloaded", true);
                createQuickPopup("Downloaded", "Restart to enable it.", "Later", "Restart",
                    [](auto, bool go) { if (go) utils::game::restart(true); });
            });
    }
};

class $modify(LarpPause, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        if (!installed()) return;
        auto menu = CCMenu::create();
        menu->setPosition({50.f, CCDirector::get()->getWinSize().height / 2});
        auto record = CCMenuItemSpriteExtra::create(ButtonSprite::create("Record"), this, menu_selector(LarpPause::onLarpRecord));
        auto replay = CCMenuItemSpriteExtra::create(ButtonSprite::create("Replay"), this, menu_selector(LarpPause::onLarpReplay));
        record->setPosition({0.f, 20.f});
        replay->setPosition({0.f, -20.f});
        menu->addChild(record);
        menu->addChild(replay);
        auto path = CCMenuItemSpriteExtra::create(ButtonSprite::create("Pathfind", "bigFont.fnt", "GJ_button_02.png", .7f), this, menu_selector(LarpPause::onLarpPath));
        path->setPosition({0.f, 60.f});
        menu->addChild(path);
        auto counter = CCMenuItemSpriteExtra::create(ButtonSprite::create("Counter"), this, menu_selector(LarpPause::onLarpCounter));
        counter->setPosition({0.f, -100.f});
        menu->addChild(counter);
        auto test = CCMenuItemSpriteExtra::create(ButtonSprite::create("Sound"), this, menu_selector(LarpPause::onLarpSound));
        test->setPosition({0.f, -60.f});
        menu->addChild(test);
        menu->setID("larp-macro"_spr);
        menu->setVisible(false);
        this->addChild(menu, 100);
        auto toggle = CCMenu::create();
        toggle->setPosition({50.f, CCDirector::get()->getWinSize().height / 2 + 65.f});
        toggle->addChild(CCMenuItemSpriteExtra::create([] { auto b = CCSprite::create("bishop.png"_spr); b->setScale(42.f / b->getContentSize().width); return b; }(), this, menu_selector(LarpPause::onLarpToggle)));
        this->addChild(toggle, 100);
    }
    void onLarpSound(CCObject*) {
        static int next = 0;
        int windows[] = {30, 60, 120, 240, 480, 1000};
        larpSound(windows[next++ % 6]);
    }
    void onLarpCounter(CCObject*) {
        bool on = !Mod::get()->getSettingValue<bool>("counter");
        Mod::get()->setSettingValue<bool>("counter", on);
        Notification::create(on ? "Counter on" : "Counter off")->show();
    }
    void onLarpToggle(CCObject*) {
        if (auto m = this->getChildByID("larp-macro"_spr)) m->setVisible(!m->isVisible());
    }
    void larpStart(int mode) {
        auto play = PlayLayer::get();
        if (!play) return;
        s_inputs.clear();
        s_next = 0;
        if (mode == 2) {
            std::istringstream in(utils::file::readString(pathFor(play)).unwrapOr(""));
            Input i;
            while (in >> i.frame >> i.down >> i.p1) s_inputs.push_back(i);
            if (s_inputs.empty()) {
                Notification::create("Record this level first", NotificationIcon::Error)->show();
                return;
            }
        }
        s_mode = mode;
        this->onResume(nullptr);
        play->togglePracticeMode(true);
        play->resetLevelFromStart();
    }
    void onLarpPath(CCObject*) {
        createQuickPopup("Pathfinder", "<cl>Finds a path in practice mode.</c>\n<cl>Turn Auto-Checkpoint off first.</c>",
            "Close", s_mode == 3 ? "Stop" : "Start", [this](auto, bool yes) {
                if (!yes) return;
                if (s_mode == 3) { s_mode = 0; return; }
                s_cps.clear();
                s_retries = 0;
                this->larpStart(3);
                s_deaths = s_retries = 0;
                s_best = s_reached = 0;
                s_held = false;
                s_plan.clear();
                s_bestPlan.clear();
            });
    }
    void onLarpRecord(CCObject*) { larpStart(1); }
    void onLarpReplay(CCObject*) { larpStart(2); }
};

class $modify(LarpPlay, PlayLayer) {
    void resetLevel() {
        if (s_mode == 3) pathDied(this);
        PlayLayer::resetLevel();
        int now = frameOf(this);
        if (m_checkpointArray->count() == 0) now = 0;
        if (s_mode == 1) {
            std::erase_if(s_inputs, [now](Input const& i) { return i.frame >= now; });
            for (bool p1 : {true, false}) {
                for (auto it = s_inputs.rbegin(); it != s_inputs.rend(); ++it) {
                    if (it->p1 != p1) continue;
                    if (it->down) s_inputs.push_back({now, false, p1});
                    break;
                }
            }
        }
        if (s_mode == 2) {
            s_next = 0;
            while (s_next < s_inputs.size() && s_inputs[s_next].frame < now) s_next++;
        }
    }
    void levelComplete() {
        PlayLayer::levelComplete();
        if (s_mode == 1 || s_mode == 3) {
            std::string data;
            for (auto const& i : s_inputs)
                data += std::to_string(i.frame) + " " + std::to_string(i.down) + " " + std::to_string(i.p1) + "\n";
            if (utils::file::writeString(pathFor(this), data).isOk())
                Notification::create("Macro saved", NotificationIcon::Success)->show();
        }
        s_mode = 0;
    }
    void onQuit() {
        s_mode = 0;
        CCDirector::get()->getScheduler()->setTimeScale(1.f);
        PlayLayer::onQuit();
    }
};

class $modify(LarpGame, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
        if ((s_mode == 1 || s_mode == 3) && button == 1) s_inputs.push_back({frameOf(this), down, isPlayer1});
    }
    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        auto play = PlayLayer::get();
        if (s_mode >= 2 && play && !play->m_isPracticeMode) s_mode = 0;
        if (s_mode == 3 && play && !m_player1->m_isDead) {
            int from = s_cps.empty() ? 0 : s_cps.back();
            s_reached = std::max(0, frameOf(this) - from) / 2;
            while (s_plan.size() <= s_reached) {
                bool last = !s_plan.empty() && s_plan.back();
                s_plan.push_back(std::rand() % 100 < 6 ? !last : last);
            }
            bool want = s_plan[s_reached];
            if (want != s_held) {
                s_held = want;
                this->handleButton(want, 1, true);
            }
        }
        if (s_mode == 2) {
            while (s_next < s_inputs.size() && s_inputs[s_next].frame <= frameOf(this)) {
                auto i = s_inputs[s_next++];
                this->handleButton(i.down, 1, i.p1);
                if (i.down && Mod::get()->getSettingValue<bool>("sound"))
                    FMODAudioEngine::sharedEngine()->playEffect("playSound_01.ogg");
            }
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }
    void update(float dt) {
        GJBaseGameLayer::update(dt);
        pathUpdate(this);
        if (!installed()) return;
        auto label = static_cast<CCLabelBMFont*>(this->getChildByID("larp-hud"_spr));
        if (!label) {
            label = CCLabelBMFont::create("", "bigFont.fnt");
            label->setID("larp-hud"_spr);
            label->setScale(0.4f);
            label->setAnchorPoint({0.f, 1.f});
            label->setPosition({5.f, CCDirector::get()->getWinSize().height - 20.f});
            this->addChild(label, 1000);
        }
        std::string text = s_mode == 1 ? "RECORDING\n" : s_mode == 2 ? "REPLAY\n" : "";
        if (Mod::get()->getSettingValue<bool>("counter")) text += "Frame: " + std::to_string(static_cast<int>(m_gameState.m_levelTime * Mod::get()->getSettingValue<int64_t>("fps")));
        label->setScale(static_cast<float>(Mod::get()->getSettingValue<double>("size")));
        if (s_mode == 2) text += "\n30 60 120 240 480 1000+";
        label->setString(text.c_str());
    }
};
