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
    struct Fields { int clicks = 0; };

    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
        if (!down || button != 1) return;

        auto label = static_cast<CCLabelBMFont*>(this->getChildByID("click-counter"_spr));
        if (!label) {
            label = CCLabelBMFont::create("", "bigFont.fnt");
            label->setID("click-counter"_spr);
            label->setScale(0.4f);
            label->setAnchorPoint({0.f, 1.f});
            label->setPosition({5.f, CCDirector::get()->getWinSize().height - 5.f});
            this->addChild(label, 1000);
        }
        m_fields->clicks++;
        label->setString(("Clicks: " + std::to_string(m_fields->clicks)).c_str());
    }
};
