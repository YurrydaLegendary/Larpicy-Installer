#include <Geode/ui/Popup.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <sstream>
#include <algorithm>
#include <cmath>

using namespace geode::prelude;

struct Input { int frame; bool down; bool p1; };
struct SeriaNode { std::vector<int> toggles; int death; int next; };
struct SeriaSegment { std::vector<SeriaNode> nodes; int start; };

static std::vector<Input> s_inputs;
static size_t s_next = 0;
static int s_mode = 0; // 0 off, 1 record, 2 replay, 3 pathfinder
static bool s_ready = false;

// pathfinder state
static std::vector<SeriaSegment> s_segments; // one per checkpoint
static std::vector<SeriaNode> s_nodes;
static std::vector<int> s_try; // frames where the button flips
static size_t s_toggle = 0;
static int s_start = 0, s_alive = 0, s_step = 3, s_deaths = 0, s_retries = 0;
static bool s_held = false, s_counted = false;

static int frameOf(GJBaseGameLayer* game) {
    return static_cast<int>(game->m_gameState.m_levelTime * 240.0);
}
static auto pathFor(PlayLayer* play) {
    return Mod::get()->getSaveDir() / (std::to_string(play->m_level->m_levelID.value()) + ".txt");
}
static bool flag(char const* key) { return Mod::get()->getSavedValue<bool>(key, true); }
static int fpsSetting() { return Mod::get()->getSavedValue<int>("fps", 240); }
static int sizeSetting() { return Mod::get()->getSavedValue<int>("size", 1); }

static void pathReset() {
    s_segments.clear();
    s_nodes.clear();
    s_try.clear();
    s_toggle = 0;
    s_start = s_alive = s_deaths = s_retries = 0;
    s_step = 3;
    s_held = s_counted = false;
}

// Builds the next click pattern, going back further from the last death each time.
static bool pathNext() {
    static constexpr int lengths[] = {3, 12, 36, 0};
    while (true) {
        while (!s_nodes.empty()) {
            auto& node = s_nodes.back();
            int back = (node.next / 4 + 1) * s_step;
            int length = lengths[node.next % 4];
            int at = node.death - back;
            node.next++;
            if (back > 360 || at <= s_start) {
                s_nodes.pop_back();
                continue;
            }
            s_try.clear();
            for (int t : node.toggles)
                if (t < at) s_try.push_back(t);
            s_try.push_back(at);
            if (length > 0) s_try.push_back(at + length);
            return true;
        }
        if (s_segments.empty()) return false;
        s_nodes = s_segments.back().nodes;
        s_start = s_segments.back().start;
        s_segments.pop_back();
    }
}

static void pathDied() {
    s_counted = true;
    s_deaths++;
    s_retries++;
    if (s_nodes.empty() || s_alive > s_nodes.back().death + 4) {
        s_nodes.push_back({s_try, s_alive, 0});
        s_retries = 0;
    }
    if (pathNext()) return;
    if (s_step > 1) { // search again with finer timing
        s_step = 1;
        s_nodes.clear();
        s_try.clear();
        return;
    }
    s_mode = 0;
    Notification::create("No path found", NotificationIcon::Error)->show();
}

// Keeps only the pathfinder's own checkpoints (removes auto checkpoints).
static void syncCheckpoints(PlayLayer* play) {
    for (int i = 0; i < 100 && play->m_checkpointArray->count() > s_segments.size(); i++)
        play->removeCheckpoint(false);
}

// ---------- trajectory: red = no jump, green = jump ----------
static constexpr float LOOK = 150.f; // 5 blocks
struct Box { CCRect rect; bool hazard; };
static std::vector<Box> s_boxes;
static bool s_auto = false;
static int s_lastFrame = -1;
static CCPoint s_lastPos;
static double s_vx = 0, s_vy = 0;

static void loadBoxes(GJBaseGameLayer* game) {
    s_boxes.clear();
    for (unsigned int i = 0; i < game->m_objects->count(); i++) {
        auto obj = static_cast<GameObject*>(game->m_objects->objectAtIndex(i));
        bool hazard = obj->m_objectType == GameObjectType::Hazard || obj->m_objectType == GameObjectType::AnimatedHazard;
        if (hazard || obj->m_objectType == GameObjectType::Solid) s_boxes.push_back({obj->getObjectRect(), hazard});
    }
}

// Returns how far the player gets (up to LOOK) with the button held or not.
static float predict(PlayerObject* player, bool hold, std::vector<Box> const& nearby, CCDrawNode* draw) {
    bool ship = player->m_isShip, wave = player->m_isDart, ufo = player->m_isBird;
    float flip = player->m_isUpsideDown ? -1.f : 1.f;
    float half = player->getObjectRect().size.width * .45f;
    CCPoint pos = player->getPosition();
    float startX = pos.x;
    float v = static_cast<float>(s_vy), vx = static_cast<float>(s_vx), dt = 1.f / 240.f;
    bool grounded = std::abs(v) < 10.f;
    if (ufo && hold) v = 420.f * flip;
    auto color = hold ? ccc4f(0.f, 1.f, 0.f, 1.f) : ccc4f(1.f, 0.f, 0.f, 1.f);
    CCPoint last = pos;
    for (int step = 0; step < 600 && pos.x - startX < LOOK; step++) {
        if (wave) v = (hold ? vx : -vx) * flip;
        else if (ship) v = std::clamp(v + (hold ? 900.f : -800.f) * flip * dt, -400.f, 400.f);
        else {
            if (!ufo && hold && grounded) v = 600.f * flip;
            v = std::clamp(v - (ufo ? 1700.f : 2800.f) * flip * dt, -900.f, 900.f);
        }
        grounded = false;
        CCPoint next = ccp(pos.x + vx * dt, pos.y + v * dt);
        if (next.y - half < 90.f) {
            next.y = 90.f + half;
            v = 0.f;
            grounded = flip > 0;
        }
        CCRect body(next.x - half, next.y - half, half * 2, half * 2);
        for (auto const& box : nearby) {
            if (!body.intersectsRect(box.rect)) continue;
            if (box.hazard || wave) return pos.x - startX;
            float top = box.rect.getMaxY(), bottom = box.rect.getMinY();
            bool fromAbove = pos.y - half >= top - 8.f;
            bool fromBelow = pos.y + half <= bottom + 8.f;
            if (fromAbove && (flip > 0 || ship)) next.y = top + half, grounded = flip > 0;
            else if (fromBelow && (flip < 0 || ship)) next.y = bottom - half, grounded = flip < 0;
            else return pos.x - startX;
            v = 0.f;
        }
        pos = next;
        if (step % 6 == 0) {
            draw->drawSegment(last, pos, 1.f, color);
            last = pos;
        }
    }
    return LOOK;
}

// Decides what the button should be from the two predicted paths.
static bool trajectoryChoice(GJBaseGameLayer* game) {
    auto draw = static_cast<CCDrawNode*>(game->m_objectLayer->getChildByID("seria-traj"_spr));
    if (!draw) {
        draw = CCDrawNode::create();
        draw->setID("seria-traj"_spr);
        game->m_objectLayer->addChild(draw, 1000);
    }
    draw->clear();
    auto player = game->m_player1;
    // ball, spider and swing are left to trial and error
    if (s_vx < 50 || player->m_isBall || player->m_isSpider || player->m_isSwing) return false;
    std::vector<Box> nearby;
    float x = player->getPositionX();
    for (auto const& box : s_boxes)
        if (box.rect.getMaxX() > x - 30.f && box.rect.getMinX() < x + LOOK + 30.f) nearby.push_back(box);
    float red = predict(player, false, nearby, draw);
    float green = predict(player, true, nearby, draw);
    if (red >= LOOK) return false;
    if (green >= LOOK && red > 70.f) return false; // not time to jump yet
    return green > red;
}

static void seriaStart(PauseLayer* pause, int mode) {
    auto play = PlayLayer::get();
    if (!play || !pause) return;
    s_mode = 0;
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
    pathReset();
    if (mode == 3) loadBoxes(play);
    pause->onResume(nullptr);
    play->togglePracticeMode(true);
    s_mode = mode;
    play->resetLevelFromStart();
}

// page 0 = installer, 1 = toolkit, 2 = pathfinder
class SeriaPopup : public geode::Popup {
    int m_page = 0;
    PauseLayer* m_pause = nullptr;

    void paint() {
        auto sky = CCLayerGradient::create(ccc4(6, 16, 58, 255), ccc4(23, 70, 201, 255));
        sky->setContentSize({284.f, 204.f});
        sky->ignoreAnchorPointForPosition(false);
        m_mainLayer->addChildAtPosition(sky, Anchor::Center);
        sky->setZOrder(1);
        float spots[5][3] = {{-115, -70, 26}, {-105, 55, 12}, {112, -50, 30}, {115, 60, 16}, {45, -85, 12}};
        for (auto& spot : spots) {
            auto square = CCLayerColor::create(ccc4(111, 211, 255, 45), spot[2], spot[2]);
            square->ignoreAnchorPointForPosition(false);
            m_mainLayer->addChildAtPosition(square, Anchor::Center, ccp(spot[0], spot[1]));
            square->setZOrder(2);
            square->runAction(CCRepeatForever::create(CCRotateBy::create(6.f, 360.f)));
        }
        m_buttonMenu->setZOrder(10);
    }

    void addText(std::string const& text, char const* font, float scale, float y) {
        auto label = CCLabelBMFont::create(text.c_str(), font);
        label->setScale(scale);
        m_mainLayer->addChildAtPosition(label, Anchor::Center, ccp(0.f, y));
        label->setZOrder(5);
    }

    void addButton(std::string const& text, char const* bg, int tag, float x, float y) {
        auto sprite = ButtonSprite::create(text.c_str(), "bigFont.fnt", bg, .8f);
        sprite->setScale(.6f);
        auto button = CCMenuItemSpriteExtra::create(sprite, this, menu_selector(SeriaPopup::onButton));
        button->setTag(tag);
        m_buttonMenu->addChildAtPosition(button, Anchor::Center, ccp(x, y));
    }

    bool build(int page, PauseLayer* pause) {
        if (!Popup::init(320.f, 240.f)) return false;
        m_page = page;
        m_pause = pause;
        paint();
        addText(page == 2 ? "Pathfinder" : "Seria Installer", "goldFont.fnt", .9f, 85.f);
        auto green = "GJ_button_01.png";
        auto blue = "GJ_button_02.png";
        if (page == 0) {
            if (s_ready) {
                addText("Everything is installed", "bigFont.fnt", .5f, 15.f);
                addText("Pause a level and tap Seria", "bigFont.fnt", .4f, -20.f);
            } else if (Mod::get()->getSavedValue<bool>("downloadedAll", false)) {
                addText("Restart to finish", "bigFont.fnt", .5f, 15.f);
                addButton("Restart", green, 2, 0.f, -40.f);
            } else {
                addText("Counter, Macro and Pathfinder", "bigFont.fnt", .45f, 15.f);
                addButton("Download All", green, 1, 0.f, -40.f);
            }
        } else if (page == 1) {
            char const* sizes[] = {"Small", "Normal", "Big"};
            addButton("Record", green, 3, -72.f, 45.f);
            addButton("Replay", green, 4, 72.f, 45.f);
            addButton(flag("counter") ? "Counter On" : "Counter Off", blue, 5, -72.f, 7.f);
            addButton(flag("sound") ? "Sound On" : "Sound Off", blue, 6, 72.f, 7.f);
            addButton("FPS " + std::to_string(fpsSetting()), blue, 7, -72.f, -31.f);
            addButton(sizes[sizeSetting() % 3], blue, 8, 72.f, -31.f);
            addButton("Pathfinder", green, 9, 0.f, -75.f);
        } else {
            addText("Practice mode, all game modes", "bigFont.fnt", .4f, 40.f);
            addText("Deaths: " + std::to_string(s_deaths) + "   Checkpoints: " + std::to_string(s_segments.size()),
                "bigFont.fnt", .4f, 12.f);
            addButton(s_mode == 3 ? "Stop" : "Start", green, 10, 0.f, -30.f);
            addButton("Back", blue, 11, 0.f, -75.f);
        }
        return true;
    }

    void onButton(CCObject* sender) {
        int tag = static_cast<CCNode*>(sender)->getTag();
        int page = m_page;
        auto pause = m_pause;
        auto mod = Mod::get();
        if (tag == 2) {
            utils::game::restart(true);
            return;
        }
        if (tag == 3 || tag == 4 || (tag == 10 && s_mode != 3)) {
            this->onClose(nullptr);
            seriaStart(pause, tag == 3 ? 1 : tag == 4 ? 2 : 3);
            return;
        }
        if (tag == 10) s_mode = 0;
        if (tag == 1) mod->setSavedValue("downloadedAll", true);
        if (tag == 5) mod->setSavedValue("counter", !flag("counter"));
        if (tag == 6) mod->setSavedValue("sound", !flag("sound"));
        if (tag == 7) mod->setSavedValue("fps", fpsSetting() >= 240 ? 30 : fpsSetting() * 2);
        if (tag == 8) mod->setSavedValue("size", (sizeSetting() + 1) % 3);
        if (tag == 9) page = 2;
        if (tag == 11) page = 1;
        this->onClose(nullptr);
        SeriaPopup::create(page, pause)->show();
    }

public:
    static SeriaPopup* create(int page, PauseLayer* pause) {
        auto popup = new SeriaPopup;
        if (popup->build(page, pause)) {
            popup->autorelease();
            return popup;
        }
        delete popup;
        return nullptr;
    }
};

class $modify(SeriaMenu, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        static bool loaded = false;
        if (!loaded) {
            loaded = true;
            s_ready = Mod::get()->getSavedValue<bool>("downloadedAll", false);
        }
        auto sprite = ButtonSprite::create("Seria", "goldFont.fnt", "GJ_button_02.png", .8f);
        auto button = CCMenuItemSpriteExtra::create(sprite, this, menu_selector(SeriaMenu::onSeria));
        if (auto menu = this->getChildByID("bottom-menu")) {
            menu->addChild(button);
            menu->updateLayout();
        }
        return true;
    }
    void onSeria(CCObject*) { SeriaPopup::create(0, nullptr)->show(); }
};

class $modify(SeriaPause, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        if (!s_ready) return;
        auto menu = CCMenu::create();
        menu->setPosition({70.f, CCDirector::get()->getWinSize().height * .25f});
        auto sprite = ButtonSprite::create("Seria", "goldFont.fnt", "GJ_button_02.png", .7f);
        menu->addChild(CCMenuItemSpriteExtra::create(sprite, this, menu_selector(SeriaPause::onSeria)));
        this->addChild(menu, 100);
    }
    void onSeria(CCObject*) { SeriaPopup::create(1, this)->show(); }
};

static CCLabelBMFont* hudLabel(GJBaseGameLayer* game, std::string const& id, CCPoint anchor, CCPoint position) {
    auto label = static_cast<CCLabelBMFont*>(game->getChildByID(id));
    if (!label) {
        label = CCLabelBMFont::create("", "bigFont.fnt");
        label->setID(id);
        label->setAnchorPoint(anchor);
        label->setPosition(position);
        game->addChild(label, 1000);
    }
    return label;
}

static void seriaUpdate(GJBaseGameLayer* game) {
    auto play = PlayLayer::get();
    if (!play || game != play || !s_ready) return;

    if (s_mode == 3) {
        if (game->m_player1->m_isDead) {
            if (!s_counted) pathDied();
        } else {
            syncCheckpoints(play);
            // safe spot: button released and every planned click already used
            if (!s_held && s_toggle >= s_try.size() && s_alive - s_start >= 360) {
                s_nodes.push_back({s_try, s_alive, 0});
                s_segments.push_back({s_nodes, s_start});
                s_nodes.clear();
                s_try.clear();
                s_toggle = 0;
                s_retries = 0;
                s_start = s_alive;
                play->markCheckpoint();
            }
        }
    }

    auto size = CCDirector::get()->getWinSize();
    float scales[] = {.3f, .4f, .55f};
    float scale = scales[sizeSetting() % 3];

    auto left = hudLabel(game, "seria-hud"_spr, ccp(0.f, 1.f), ccp(5.f, size.height - 20.f));
    std::string text = s_mode == 1 ? "RECORDING\n" : s_mode == 2 ? "REPLAY\n30 60 120 240 480 1000+\n" : "";
    if (flag("counter"))
        text += "Frame: " + std::to_string(static_cast<int>(game->m_gameState.m_levelTime * fpsSetting()));
    left->setScale(scale);
    left->setString(text.c_str());

    auto right = hudLabel(game, "seria-path"_spr, ccp(1.f, 1.f), ccp(size.width - 5.f, size.height - 20.f));
    std::string info;
    if (s_mode == 3)
        info = "Finding path\nFrames : " + std::to_string(frameOf(game)) +
            "\nCheckpoints placed : " + std::to_string(s_segments.size()) +
            "\nDeaths : " + std::to_string(s_deaths) +
            "\nRetries : " + std::to_string(s_retries);
    right->setColor({40, 140, 255});
    right->setScale(scale);
    right->setString(info.c_str());
}

class $modify(SeriaPlay, PlayLayer) {
    void resetLevel() {
        if (s_mode == 3) syncCheckpoints(this);
        PlayLayer::resetLevel();
        int now = m_checkpointArray && m_checkpointArray->count() > 0 ? frameOf(this) : 0;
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
        if (s_mode == 3) {
            std::erase_if(s_inputs, [](Input const& i) { return i.frame > s_start; });
            s_toggle = 0;
            s_alive = s_start;
            s_held = s_counted = false;
            s_auto = false;
            s_lastFrame = -1;
            s_vx = s_vy = 0;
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
        PlayLayer::onQuit();
    }
};

class $modify(SeriaGame, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
        if (button == 1 && (s_mode == 1 || s_mode == 3) && PlayLayer::get())
            s_inputs.push_back({frameOf(this), down, isPlayer1});
    }
    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        auto play = PlayLayer::get();
        if (play && s_mode >= 2 && !play->m_isPracticeMode) s_mode = 0;
        if (play && s_mode == 2) {
            while (s_next < s_inputs.size() && s_inputs[s_next].frame <= frameOf(this)) {
                auto i = s_inputs[s_next++];
                this->handleButton(i.down, 1, i.p1);
                if (i.down && flag("sound")) {
                    int fps = fpsSetting();
                    float speed = fps == 30 ? 1.5f : fps == 60 ? 1.05f : fps == 120 ? .74f : .5f;
                    FMODAudioEngine::sharedEngine()->playEffect("gold01.ogg", speed, 1.f, 1.f);
                }
            }
        }
        if (play && s_mode == 3 && !m_player1->m_isDead) {
            int frame = frameOf(this);
            s_alive = frame;
            while (s_toggle < s_try.size() && s_try[s_toggle] <= frame) s_toggle++;
            if (frame != s_lastFrame) {
                CCPoint pos = m_player1->getPosition();
                if (s_lastFrame >= 0 && frame > s_lastFrame) {
                    s_vx = (pos.x - s_lastPos.x) * 240.0 / (frame - s_lastFrame);
                    s_vy = (pos.y - s_lastPos.y) * 240.0 / (frame - s_lastFrame);
                }
                s_lastPos = pos;
                s_lastFrame = frame;
                if (frame % 4 == 0) s_auto = trajectoryChoice(this);
            }
            bool want = s_auto != (s_toggle % 2 == 1); // search flips the trajectory's choice
            if (want != s_held) {
                s_held = want;
                this->handleButton(want, 1, true);
            }
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }
    void update(float dt) {
        GJBaseGameLayer::update(dt);
        seriaUpdate(this);
    }
};
