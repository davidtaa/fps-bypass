// 120 FPS Bypass - a minimal Geode mod for Geometry Dash
//
// Two parts:
// 1. cocos2d-x's animation interval is set to 1/target (default 1/120).
// 2. On iOS that alone is not enough: cocos2d-x drives frames with a
//    CADisplayLink and converts the interval to a whole-number
//    "frameInterval" relative to 60 Hz, so anything faster than 60 is
//    rounded back to 60. We therefore also set the display link's
//    preferredFramesPerSecond directly, after cocos has (re)created it.
//
// The values are re-applied whenever the main menu or a level opens,
// because the game can reset them itself.

#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>

#ifdef GEODE_IS_IOS
#include <objc/runtime.h>
#include <objc/message.h>
#endif

using namespace geode::prelude;

// Result of the last attempt to set the display link, shown on screen.
static std::string g_linkStatus = "not tried";

#ifdef GEODE_IS_IOS
// Finds cocos2d-x's CADisplayLink (CCDirectorCaller.displayLink) and asks
// iOS to run it at `fps` frames per second.
static void setDisplayLinkFps(int fps) {
    Class callerClass = objc_getClass("CCDirectorCaller");
    if (!callerClass) {
        g_linkStatus = "CCDirectorCaller not found";
        log::warn("FPS bypass: {}", g_linkStatus);
        return;
    }

    id caller = reinterpret_cast<id (*)(Class, SEL)>(objc_msgSend)(
        callerClass, sel_registerName("sharedDirectorCaller"));
    if (!caller) {
        g_linkStatus = "no director caller";
        log::warn("FPS bypass: {}", g_linkStatus);
        return;
    }

    Ivar linkIvar = class_getInstanceVariable(callerClass, "displayLink");
    if (!linkIvar) {
        g_linkStatus = "displayLink field not found";
        log::warn("FPS bypass: {}", g_linkStatus);
        return;
    }

    id link = object_getIvar(caller, linkIvar);
    if (!link) {
        g_linkStatus = "display link is null";
        log::warn("FPS bypass: {}", g_linkStatus);
        return;
    }

    reinterpret_cast<void (*)(id, SEL, long)>(objc_msgSend)(
        link, sel_registerName("setPreferredFramesPerSecond:"), static_cast<long>(fps));

    long now = reinterpret_cast<long (*)(id, SEL)>(objc_msgSend)(
        link, sel_registerName("preferredFramesPerSecond"));

    g_linkStatus = fmt::format("display link set to {}", now);
    log::info("FPS bypass: {}", g_linkStatus);
}
#endif

static int64_t targetFps() {
    auto mod = Mod::get();
    if (!mod->getSettingValue<bool>("enabled")) return 60;
    auto target = mod->getSettingValue<int64_t>("target-fps");
    return target < 30 ? 30 : target;
}

static void applyFps() {
    auto target = targetFps();

    CCDirector::sharedDirector()->setAnimationInterval(1.0 / static_cast<double>(target));

#ifdef GEODE_IS_IOS
    // Must run after setAnimationInterval, which recreates the display link.
    setDisplayLinkFps(static_cast<int>(target));
#endif

    log::info("FPS bypass: target set to {}", target);
}

// Apply when the main menu is created (first screen after launch).
class $modify(FpsMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        applyFps();

        // Show the result once per launch so it can be checked without logs.
        static bool shown = false;
        if (!shown) {
            shown = true;
            Notification::create(
                fmt::format("FPS Bypass: {} ({})", targetFps(), g_linkStatus),
                NotificationIcon::Info
            )->show();
        }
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
