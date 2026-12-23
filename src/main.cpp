#include <Geode/Geode.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/modify/MenuLayer.hpp>
using namespace geode::prelude;

class $modify(MyMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        auto button = CCMenuItemSpriteExtra::create(
            [] { auto icon = CCSprite::create("rook.png"_spr); icon->setScale(42.f / icon->getContentSize().width); return icon; }(),
            this, menu_selector(MyMenuLayer::onLarpicy));
        if (auto menu = this->getChildByID("bottom-menu")) {
            menu->addChild(button);
            menu->updateLayout();
        }
        return true;
    }
    void onLarpicy(CCObject*) {
        if (Mod::get()->getSavedValue<bool>("installed")) {
            openSettingsPopup(Mod::get());
            return;
        }
        createQuickPopup("Larpicy Installer", "Install Larp Counter and Macro?", "Cancel", "Install",
            [](auto, bool install) {
                if (!install) return;
                Mod::get()->setSavedValue("installed", true);
                Notification::create("Installed!", NotificationIcon::Success)->show();
            });
    }
};

#include <Geode/modify/GJBaseGameLayer.hpp>

class $modify(GJBaseGameLayer) {
    struct Fields { int press = 0; int release = 0; };

    int frameNow() {
        return static_cast<int>(m_gameState.m_levelTime * 240.0);
    }

    void showFrames() {
        if (!Mod::get()->getSettingValue<bool>("counter") || !Mod::get()->getSavedValue<bool>("installed")) return;
        auto label = static_cast<CCLabelBMFont*>(this->getChildByID("frame-counter"_spr));
        if (!label) {
            label = CCLabelBMFont::create("", "bigFont.fnt");
            label->setID("frame-counter"_spr);
            label->setScale(0.4f);
            label->setAnchorPoint({0.f, 1.f});
            label->setPosition({5.f, CCDirector::get()->getWinSize().height - 20.f});
            this->addChild(label, 1000);
        }
        auto text = "Larp Counter\nFrame: " + std::to_string(frameNow())
            + "\nPress: " + std::to_string(m_fields->press)
            + "\nRelease: " + std::to_string(m_fields->release);
        label->setString(text.c_str());
    }

    void update(float dt) {
        GJBaseGameLayer::update(dt);
        showFrames();
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
        if (button != 1) return;
        if (down) m_fields->press = frameNow();
        else m_fields->release = frameNow();
        showFrames();
    }
};

#include <Geode/modify/PlayLayer.hpp>
#include <fstream>

struct Input { int frame; bool down; bool p1; };
static std::vector<Input> s_inputs;

class $modify(RecorderLayer, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
        if (button != 1 || !PlayLayer::get() || !Mod::get()->getSavedValue<bool>("installed")) return;
        int frame = static_cast<int>(m_gameState.m_levelTime * 240.0);
        s_inputs.push_back({frame, down, isPlayer1});
    }
};

class $modify(PlayLayer) {
    void resetLevel() {
        PlayLayer::resetLevel();
        int now = static_cast<int>(m_gameState.m_levelTime * 240.0);
        std::erase_if(s_inputs, [now](Input const& in) { return in.frame >= now; });
        for (bool p1 : {true, false}) {
            for (auto it = s_inputs.rbegin(); it != s_inputs.rend(); ++it) {
                if (it->p1 != p1) continue;
                if (it->down) s_inputs.push_back({now, false, p1});
                break;
            }
        }
    }

    void levelComplete() {
        PlayLayer::levelComplete();
        
        auto name = std::to_string(m_level->m_levelID.value()) + ".txt";
        std::string data;
        for (auto const& in : s_inputs) {
            data += std::to_string(in.frame) + " " + std::to_string(in.down) + " " + std::to_string(in.p1) + "\n";
        }
        if (utils::file::writeString(Mod::get()->getSaveDir() / name, data).isErr()) return;
        auto msg = "Saved " + std::to_string(s_inputs.size()) + " inputs";
        Notification::create(msg.c_str(), NotificationIcon::Success)->show();
    }
};

#include <sstream>

class $modify(ReplayLayer, GJBaseGameLayer) {
    struct Fields { std::vector<Input> macro; size_t next = 0; int last = -1; };

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        auto play = PlayLayer::get();
        if (play && play->m_isPracticeMode && Mod::get()->getSavedValue<bool>("installed") && Mod::get()->getSettingValue<bool>("replay")) {
            int frame = static_cast<int>(m_gameState.m_levelTime * 240.0);
            auto f = m_fields.self();
            if (f->last < 0 || frame < f->last) {
                f->macro.clear();
                f->next = 0;
                auto name = std::to_string(play->m_level->m_levelID.value()) + ".txt";
                std::istringstream in(utils::file::readString(Mod::get()->getSaveDir() / name).unwrapOr(""));
                Input i;
                while (in >> i.frame >> i.down >> i.p1) f->macro.push_back(i);
                Notification::create(("Loaded " + std::to_string(f->macro.size()) + " inputs").c_str())->show();
            }
            f->last = frame;
            while (f->next < f->macro.size() && f->macro[f->next].frame <= frame) {
                auto input = f->macro[f->next++];
                this->handleButton(input.down, 1, input.p1);
            }
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }
};
