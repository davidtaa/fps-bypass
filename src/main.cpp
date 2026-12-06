// 120 FPS Bypass - a minimal Geode mod for Geometry Dash
//
// Three parts:
// 1. cocos2d-x's animation interval is set to 1/target (30-120 FPS).
// 2. On iOS that alone is not enough: cocos2d-x drives frames with a
//    CADisplayLink and converts the interval to a whole-number
//    "frameInterval" relative to 60 Hz, so anything faster than 60 is
//    rounded back to 60. We therefore also set the display link's
//    preferredFramesPerSecond directly, after cocos has (re)created it.
// 3. An optional on-screen FPS counter that measures real frame times
//    (wall clock, not the game's delta time), placed in a chosen corner.

#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/ui/OverlayManager.hpp>

#include <chrono>
#include <cmath>

#ifdef GEODE_IS_IOS
#include <objc/runtime.h>
#include <objc/message.h>
#endif

using namespace geode::prelude;

static constexpr int64_t kMinFps = 30;
static constexpr int64_t kMaxFps = 120;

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

    // iOS 15+: preferredFrameRateRange is the API ProMotion actually honours.
    // CAFrameRateRange is { float minimum, maximum, preferred }.
    struct FrameRateRange { float minimum, maximum, preferred; };
    SEL rangeSel = sel_registerName("setPreferredFrameRateRange:");
    bool hasRange = reinterpret_cast<bool (*)(id, SEL, SEL)>(objc_msgSend)(
        link, sel_registerName("respondsToSelector:"), rangeSel);
    if (hasRange) {
        float f = static_cast<float>(fps);
        FrameRateRange range{ f > 80.f ? 80.f : f, f, f };
        reinterpret_cast<void (*)(id, SEL, FrameRateRange)>(objc_msgSend)(link, rangeSel, range);
    }

    reinterpret_cast<void (*)(id, SEL, long)>(objc_msgSend)(
        link, sel_registerName("setPreferredFramesPerSecond:"), static_cast<long>(fps));

    long now = reinterpret_cast<long (*)(id, SEL)>(objc_msgSend)(
        link, sel_registerName("preferredFramesPerSecond"));

    g_linkStatus = fmt::format("display link set to {}{}", now, hasRange ? ", range" : "");
    log::info("FPS bypass: {}", g_linkStatus);
}
#endif

static bool bypassEnabled() {
    return Mod::get()->getSettingValue<bool>("enabled");
}

static int64_t targetFps() {
    auto mod = Mod::get();
    auto target = mod->getSettingValue<int64_t>("target-fps");
    if (target < kMinFps) return kMinFps;
    if (target > kMaxFps) return kMaxFps;
    return target;
}

static void applyFps() {
    // When disabled, leave the frame rate completely alone, so the launcher's
    // own 120 Hz option (or the game's defaults) can be tested on their own.
    if (!bypassEnabled()) {
        g_linkStatus = "bypass off, not touching frame rate";
        return;
    }

    auto target = targetFps();

    CCDirector::sharedDirector()->setAnimationInterval(1.0 / static_cast<double>(target));

#ifdef GEODE_IS_IOS
    // Must run after setAnimationInterval, which recreates the display link.
    setDisplayLinkFps(static_cast<int>(target));
#endif

    log::info("FPS bypass: target set to {}", target);
}

// ---------------------------------------------------------------------------
// FPS counter
// ---------------------------------------------------------------------------

class FpsCounter : public CCNode {
    using Clock = std::chrono::steady_clock;

    CCLabelBMFont* m_label = nullptr;
    Clock::time_point m_windowStart;
    int m_frames = 0;

public:
    static FpsCounter* create() {
        auto ret = new FpsCounter();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool init() override {
        if (!CCNode::init()) return false;

        m_label = CCLabelBMFont::create("FPS: --", "bigFont.fnt");
        m_label->setScale(0.4f);
        m_label->setOpacity(220);
        this->addChild(m_label);

        this->setZOrder(10000);
        this->setID("fps-counter"_spr);

        m_windowStart = Clock::now();
        this->scheduleUpdate();
        this->refreshLayout();
        return true;
    }

    // Called once per rendered frame. We count frames and divide by real
    // elapsed time, so the number reflects what is actually drawn.
    void update(float) override {
        m_frames++;

        auto now = Clock::now();
        double elapsed = std::chrono::duration<double>(now - m_windowStart).count();
        if (elapsed < 0.5) return;

        int fps = static_cast<int>(std::lround(m_frames / elapsed));
        m_label->setString(fmt::format("FPS: {}", fps).c_str());

        m_frames = 0;
        m_windowStart = now;
        this->refreshLayout();
    }

    // Applies the visibility and corner settings.
    void refreshLayout() {
        auto mod = Mod::get();
        this->setVisible(mod->getSettingValue<bool>("show-counter"));

        auto corner = mod->getSettingValue<std::string>("counter-corner");
        auto win = CCDirector::sharedDirector()->getWinSize();

        // Extra horizontal padding keeps the text clear of the notch and
        // rounded corners on iPhones held in landscape.
        const float padX = 30.f;
        const float padY = 6.f;

        bool left = corner == "Top Left" || corner == "Bottom Left";
        bool top = corner == "Top Left" || corner == "Top Right";

        m_label->setAnchorPoint({left ? 0.f : 1.f, top ? 1.f : 0.f});
        this->setPosition({
            left ? padX : win.width - padX,
            top ? win.height - padY : padY
        });
    }
};

static void ensureFpsCounter() {
    static bool created = false;
    if (created) return;
    created = true;

    if (auto counter = FpsCounter::create()) {
        // OverlayManager (Geode v6) is drawn above every scene, so the
        // counter stays on screen across menus and levels.
        OverlayManager::get()->addChild(counter);
    }
}

// ---------------------------------------------------------------------------
// Hooks
// ---------------------------------------------------------------------------

// Apply when the main menu is created (first screen after launch).
class $modify(FpsMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        applyFps();
        ensureFpsCounter();

        // Show the result once per launch so it can be checked without logs.
        static bool shown = false;
        if (!shown) {
            shown = true;
            Notification::create(
                fmt::format("FPS Bypass: {} ({})", bypassEnabled() ? targetFps() : 0, g_linkStatus),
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
