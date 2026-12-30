#include "PanelLoop.h"

#include <cerrno>
#include <chrono>
#include <cstring>

#include "App.h"
#include "Def/HAL_Board.h"
#include "DemoStatus.h"
#include "DisplaySession.h"
#include "EventWaiter.h"
#include "HAL_Manager.h"
#include "KeyInput.h"
#include "Log.h"
#include "Options.h"
#include "PanelAdapter.h"
#include "PanelService.h"
#include "Utils/lv_ext/LvglLog.h"

using display::DisplaySession;
using display::EventWaiter;
using display::KeyEvent;
using display::KeyInput;

namespace {
bool
fail(const char* what, const char* detail = nullptr) {
    const int error = errno;
    APP_LOG_E("Linux", "%s: %s", what, detail ? detail : std::strerror(error));
    errno = error;
    return false;
}

/** 首屏完成一次刷新后才能切换到指定页面。 */
bool
open_page(App& app, const char* page) {
    lv_delay_ms(50);
    lv_timer_handler();
    if (!app.show_page(page)) {
        APP_LOG_E("Linux", "Unknown or unavailable page: %s", page);
        return false;
    }
    return true;
}

/** 与按键事件时间戳同源（libstdc++ 的 steady_clock 即 CLOCK_MONOTONIC）。 */
uint64_t
monotonic_ms() {
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

/** 分发队列中的全部按键变化并推进长按计时；设备出错返回 false 并设置 errno。 */
bool
dispatch_keys(KeyInput& keys, App& app) {
    if (keys.fd() < 0) {
        return true;
    }
    const uint64_t now = monotonic_ms();
    // 一次读空队列：慢帧不能延迟或合并单击，每个变化保留自己的时间戳。
    KeyEvent event;
    KeyInput::Result result;
    while ((result = keys.read(event)) == KeyInput::Result::Event) {
        app.on_key_at(event.key == KeyEvent::Key::Power ? App::Key::Power : App::Key::Function, event.pressed,
                      event.time_ms);
    }
    if (result == KeyInput::Result::Error) {
        const int error = errno;
        app.cancel_input();
        errno = error;
        return false;
    }
    app.poll_keys(now);
    return true;
}

/** 系统设置的亮度百分比换成面板值写到屏幕。 */
int
apply_brightness(void* context, uint8_t percent) {
    auto* session = static_cast<DisplaySession*>(context);
    if (!session->set_brightness(hal::brightness_panel_value(percent))) {
        (void)fail(session->error());
        return DeviceObject::RES_UNKNOWN;
    }
    return DeviceObject::RES_OK;
}

/** 运行到收到退出信号；任一设备出错时返回 false。App 在返回前销毁，此时显示仍有效。 */
bool
run(DisplaySession& session, KeyInput& keys, EventWaiter& waiter, const char* page, panel::PanelAdapter* adapter,
    const std::function<void()>& ready) {
    if (!adapter) {
        DemoStatus::configure(lv_tick_get);
    }
    App app;
    if (!app.init()) {
        APP_LOG_E("Linux", "App init failed");
        errno = EIO;
        return false;
    }
    if (page && !open_page(app, page)) {
        errno = EINVAL;
        return false;
    }
    if (ready) {
        ready();
    }
    for (;;) {
        if (!dispatch_keys(keys, app)) {
            return fail("key read");
        }
        if (adapter) {
            adapter->update(monotonic_ms());
        }
        app.update();
        const int wait_ms = session.update();
        if (wait_ms < 0) {
            return fail(session.error());
        }
        switch (waiter.wait(keys.fd(), wait_ms)) {
            case EventWaiter::Event::Stop: return true;
            case EventWaiter::Event::Error: return fail("event wait");
            default: break;
        }
    }
}
} // namespace

namespace panel {

bool
run_panel(const display::Options& options, EventWaiter& waiter, PanelAdapter* adapter,
          const std::function<void()>& ready) {
    (void)hal::manager(); // 静态链接时使平台设备先于 App 被取入，业务程序不必关心库的顺序
    KeyInput keys;
    DisplaySession session;
    // 先打开按键，设备缺失时不点亮屏幕。
    bool ok = keys.open(options.input) || fail(options.input.spec, keys.open_error());
    ok = ok && (session.open(options, app_lvgl_log_init) || fail(session.error()));
    int error = ok ? 0 : errno;
    if (ok) {
        APP_LOG_I("Linux", "display ready: board=%s spi=%s dc=%s:%u rst=%s:%u speed=%u chunk=%u input=%s",
                  options.board, options.spi, options.dc.chip, options.dc.offset, options.reset.chip,
                  options.reset.offset, options.speed_hz, options.chunk, options.input.spec);
        set_brightness_output(apply_brightness, &session);
        if (adapter) {
            adapter->begin(monotonic_ms());
        }
        ok = run(session, keys, waiter, options.page, adapter, ready);
        error = errno;
        if (adapter) {
            adapter->end();
        }
        set_brightness_output(nullptr, nullptr);
    }
    if (!session.close()) {
        error = ok ? errno : error;
        ok = fail(session.error());
    }
    errno = error;
    return ok;
}

} // namespace panel
