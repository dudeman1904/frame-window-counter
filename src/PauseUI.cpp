#include <Geode/Geode.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/file.hpp>

#include "Engine.hpp"

using namespace geode::prelude;

class $modify(ClearancePauseLayer, PauseLayer) {
    struct Fields {
        async::TaskHolder<file::PickResult> pick;
        CCLabelBMFont* statusLabel = nullptr;
    };

    void customSetup() {
        PauseLayer::customSetup();

        auto winSize = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("clearance-menu"_spr);
        menu->setPosition({0.f, 0.f});

        float x = winSize.width - 62.f;
        float y = 150.f;
        float dy = 32.f;
        int row = 0;
        auto add = [&](char const* text, SEL_MenuHandler handler) {
            auto spr = ButtonSprite::create(text, "bigFont.fnt", "GJ_button_04.png", 0.5f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, handler);
            btn->setPosition({x, y - dy * row});
            menu->addChild(btn);
            ++row;
        };
        add("Load Macro", menu_selector(ClearancePauseLayer::onClearanceLoad));
        add("Analyze", menu_selector(ClearancePauseLayer::onClearanceAnalyze));
        add("Play", menu_selector(ClearancePauseLayer::onClearancePlay));
        add("Stop", menu_selector(ClearancePauseLayer::onClearanceStop));
        this->addChild(menu, 10);

        auto label = CCLabelBMFont::create(cc::Engine::get().summary().c_str(), "chatFont.fnt");
        label->setScale(0.55f);
        label->setAnchorPoint({1.f, 0.5f});
        label->setPosition({winSize.width - 8.f, y + 28.f});
        this->addChild(label, 10);
        m_fields->statusLabel = label;
    }

    void clearanceRefresh() {
        if (m_fields->statusLabel) {
            m_fields->statusLabel->setString(cc::Engine::get().summary().c_str());
        }
    }

    void onClearanceLoad(CCObject*) {
        file::FilePickOptions opts;
        opts.filters.push_back({"GDR2 macros", {"*.gdr2"}});
        m_fields->pick.spawn(file::pick(file::PickMode::OpenFile, opts), [this](file::PickResult res) {
            if (res.isErr()) {
                FLAlertLayer::create("Load failed", res.unwrapErr().c_str(), "OK")->show();
                return;
            }
            auto picked = res.unwrap();
            if (!picked) return; // dialog cancelled
            auto err = cc::Engine::get().loadMacro(*picked);
            if (!err.empty()) {
                FLAlertLayer::create("Macro error", err.c_str(), "OK")->show();
                return;
            }
            Notification::create(cc::Engine::get().summary(), NotificationIcon::Success)->show();
            this->clearanceRefresh();
        });
    }

    void onClearanceAnalyze(CCObject*) {
        auto& eng = cc::Engine::get();
        if (!eng.hasMacro()) {
            Notification::create("Load a macro first", NotificationIcon::Warning)->show();
            return;
        }
        eng.requestAnalyze();
        this->onResume(nullptr); // close the pause menu; the analysis starts on the next frame
    }

    void onClearancePlay(CCObject*) {
        auto& eng = cc::Engine::get();
        if (!eng.hasResults()) {
            Notification::create("Run Analyze first", NotificationIcon::Warning)->show();
            return;
        }
        eng.requestPlay();
        this->onResume(nullptr);
    }

    void onClearanceStop(CCObject*) {
        cc::Engine::get().stopPlaying();
        Notification::create("Macro playback stopped", NotificationIcon::Info)->show();
    }
};
