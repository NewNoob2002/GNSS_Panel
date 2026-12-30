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
    fade_.reset();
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
    const uint32_t now = lv_tick_posix_ms();
    if (port_.frame_completed) {
        port_.frame_completed = 0;
        if (!port_.suspended) {
            fade_.on_frame_complete(now);
        }
    }
    // 所有亮度命令都在 lv_timer_handler() 之后的主线程发送，不与 flush 内 SPI 传输交叉。
    if (!port_.suspended) {
        if (const auto level = fade_.poll(now)) {
            if (rm_set_brightness(&screen_, *level) < 0) {
                fail("set brightness");
                return -1;
            }
        }
    }
    return static_cast<int>(std::clamp<uint32_t>(next, 1, kMaxWaitMs));
}

bool
DisplaySession::set_brightness(uint8_t level) {
    if (!port_.display) {
        errno = EIO;
        return fail("display not open");
    }
    if (fade_.set_target(level) && rm_set_brightness(&screen_, level) < 0) {
        return fail("set brightness");
    }
    return true;
}

bool
DisplaySession::sleep() {
    if (!port_.display) {
        errno = EIO;
        return fail("display not open");
    }
    if (port_.suspended) {
        return true;
    }
    // 先将亮度降为 0 再睡眠，避免关显示瞬间闪光。
    if (rm_set_brightness(&screen_, 0) < 0) {
        return fail("set brightness");
    }
    if (rm_sleep(&screen_) < 0) {
        return fail("display sleep");
    }
    port_.suspended = 1;
    port_.frame_completed = 0;
    fade_.sleep();
    return true;
}

bool
DisplaySession::wake() {
    if (!port_.display) {
        errno = EIO;
        return fail("display not open");
    }
    if (!port_.suspended) {
        return true;
    }
    if (rm_wake(&screen_) < 0) {
        return fail("display wake");
    }
    port_.frame_completed = 0;
    port_.suspended = 0;
    fade_.wake();
    if (lv_obj_t* active = lv_display_get_screen_active(port_.display)) {
        lv_obj_invalidate(active);
    }
    return true;
}

bool
DisplaySession::close() {
    bool ok = true;
    int first_errno = 0;
    if (port_.display && !port_.error && screen_.ready && fade_.needs_close_flush()) {
        if (rm_set_brightness(&screen_, fade_.target()) < 0) {
            first_errno = errno;
            ok = fail("set brightness");
        }
    }
    fade_.reset();
    if (port_.display) {
        lv_display_delete(port_.display);
        port_.display = nullptr;
    }
    if (linux_display_close(&io_) != 0 && ok) {
        first_errno = errno;
        ok = fail("display close");
    }
    if (!ok) {
        errno = first_errno;
    }
    return ok;
}

} // namespace display
