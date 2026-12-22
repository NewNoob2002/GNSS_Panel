#include "DisplaySession.h"

#include <algorithm>
#include <cerrno>

#include "lv_tick_posix.h"

namespace display {
namespace {
// 业务与按键最长 5 ms 轮询一次；动画期间按 LVGL 给出的到期时间提前醒来，不错过刷新点。
constexpr uint32_t kMaxWaitMs = 5;
} // namespace

DisplaySession::~DisplaySession() { close(); }

bool
DisplaySession::fail(const char* step) {
    error_ = step;
    return false;
}

bool
DisplaySession::open(const Options& options, void (*after_lv_init)()) {
    if (linux_display_open_pins(&io_, &screen_, options.spi, &options.dc, &options.reset, options.speed_hz,
                                options.chunk)
        < 0) {
        return fail("display open");
    }
    if (rm_init(&screen_) < 0) {
        return fail("RM690A0 init");
    }
    lv_init();
    if (after_lv_init) {
        after_lv_init();
    }
    lv_tick_set_cb(lv_tick_posix_ms);
    if (lv_display_register(&port_, &screen_) < 0) {
        return fail("LVGL display");
    }
    return true;
}

int
DisplaySession::update() {
    const uint32_t next = lv_timer_handler();
    if (port_.error) {
        errno = port_.error;
        fail("display flush");
        return -1;
    }
    return static_cast<int>(std::clamp<uint32_t>(next, 1, kMaxWaitMs));
}

bool
DisplaySession::close() {
    if (port_.display) {
        lv_display_delete(port_.display);
        port_.display = nullptr;
    }
    return linux_display_close(&io_) == 0 || fail("display close");
}

} // namespace display
