#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
using namespace geode::prelude;

class $modify(MyMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        auto button = CCMenuItemSpriteExtra::create(
            CCSprite::createWithSpriteFrameName("GJ_likeBtn_001.png"),
            this, menu_selector(MyMenuLayer::onLarpicy));
        if (auto menu = this->getChildByID("bottom-menu")) {
            menu->addChild(button);
            menu->updateLayout();
        }
        return true;
    }
    void onLarpicy(CCObject*) {
        FLAlertLayer::create("Larpicy", "Larpicy is loaded!", "OK")->show();
    }
};

#include <Geode/modify/GJBaseGameLayer.hpp>

class $modify(GJBaseGameLayer) {
    struct Fields { int press = 0; int release = 0; };

    int frameNow() {
        return static_cast<int>(m_gameState.m_levelTime * 240.0);
    }

    void showFrames() {
        auto label = static_cast<CCLabelBMFont*>(this->getChildByID("frame-counter"_spr));
        if (!label) {
            label = CCLabelBMFont::create("", "bigFont.fnt");
            label->setID("frame-counter"_spr);
            label->setScale(0.4f);
            label->setAnchorPoint({0.f, 1.f});
            label->setPosition({5.f, CCDirector::get()->getWinSize().height - 20.f});
            this->addChild(label, 1000);
        }
        auto text = "Frame: " + std::to_string(frameNow())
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
