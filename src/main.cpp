// 120 FPS Bypass - a minimal Geode mod for Geometry Dash
//
// Geometry Dash runs on cocos2d-x, which limits drawing to one frame per
// "animation interval" (1/60 s by default). This mod sets that interval
// to 1/target, where target comes from the mod's settings (default 120).
//
// It re-applies the value whenever the main menu or a level opens, because
// the game can reset the interval itself.

#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>

using namespace geode::prelude;

static void applyFps() {
    auto mod = Mod::get();

    if (!mod->getSettingValue<bool>("enabled")) {
        CCDirector::sharedDirector()->setAnimationInterval(1.0 / 60.0);
        return;
    }

    auto target = mod->getSettingValue<int64_t>("target-fps");
    if (target < 30) target = 30;

    CCDirector::sharedDirector()->setAnimationInterval(1.0 / static_cast<double>(target));
    log::info("FPS bypass: target set to {}", target);
}

// Apply when the main menu is created (first screen after launch).
class $modify(FpsMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        applyFps();
        return true;
    }
};

// Apply again whenever a level starts.
// In GD 2.2091, PlayLayer::init takes (level, dontCreateObjects).
class $modify(FpsPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        applyFps();
        return true;
    }
};
