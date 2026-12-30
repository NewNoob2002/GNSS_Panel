// DisplaySession 行为测试：使用 --wrap 替身覆盖亮度设置、息屏/唤醒、退出补写与首帧超时。
#include <cassert>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <vector>

#include "DisplaySession.h"
#include "Options.h"

namespace {

enum class EventKind { Brightness, Sleep, Wake, Write };

struct Event {
    EventKind kind;
    uint8_t value;
};

struct FakeHw {
    uint32_t now_ms = 1000;
    int close_calls = 0;
    int write_calls = 0;
    int fail_write_errno = 0;
    int fail_brightness_errno = 0;
    int fail_sleep_errno = 0;
    int fail_wake_errno = 0;
    std::vector<Event> events;

    void
    reset() {
        now_ms = 1000;
        close_calls = 0;
        write_calls = 0;
        fail_write_errno = 0;
        fail_brightness_errno = 0;
        fail_sleep_errno = 0;
        fail_wake_errno = 0;
        events.clear();
    }

    int
    count(EventKind kind) const {
        int n = 0;
        for (const auto& e : events) {
            if (e.kind == kind) {
                ++n;
            }
        }
        return n;
    }
};

FakeHw g_hw;

display::Options
make_options() {
    display::Options options;
    char arg0[] = "test";
    char* argv[] = {arg0, nullptr};
    assert(display::parse_options(1, argv, display::CommandLine::DisplayOnly, options) == display::ParseResult::Ok);
    return options;
}

} // namespace

extern "C" {

int
__wrap_linux_display_open_pins(struct linux_display* io, struct Rm690a0* screen, const char*,
                               const struct linux_gpio_pin*, const struct linux_gpio_pin*, uint32_t speed, size_t) {
    io->spi_fd = 10;
    io->dc_fd = 11;
    io->reset_fd = 12;
    io->speed = speed;
    screen->ready = 0;
    return 0;
}

int
__wrap_linux_display_close(struct linux_display* io) {
    if (io->spi_fd >= 0) {
        io->spi_fd = io->dc_fd = io->reset_fd = -1;
        ++g_hw.close_calls;
    }
    return 0;
}

int
__wrap_rm_init(struct Rm690a0* screen) {
    screen->ready = 1;
    return 0;
}

int
__wrap_rm_write(struct Rm690a0* screen, int, int, int, int, const void*, size_t) {
    if (g_hw.fail_write_errno) {
        screen->ready = 0;
        errno = g_hw.fail_write_errno;
        return -1;
    }
    ++g_hw.write_calls;
    g_hw.events.push_back({EventKind::Write, 0});
    return 0;
}

int
__wrap_rm_set_brightness(struct Rm690a0* screen, uint8_t level) {
    if (g_hw.fail_brightness_errno) {
        screen->ready = 0;
        errno = g_hw.fail_brightness_errno;
        return -1;
    }
    g_hw.events.push_back({EventKind::Brightness, level});
    return 0;
}

int
__wrap_rm_sleep(struct Rm690a0* screen) {
    if (g_hw.fail_sleep_errno) {
        screen->ready = 0;
        errno = g_hw.fail_sleep_errno;
        return -1;
    }
    g_hw.events.push_back({EventKind::Sleep, 0});
    return 0;
}

int
__wrap_rm_wake(struct Rm690a0* screen) {
    if (g_hw.fail_wake_errno) {
        screen->ready = 0;
        errno = g_hw.fail_wake_errno;
        return -1;
    }
    g_hw.events.push_back({EventKind::Wake, 0});
    return 0;
}

int
__wrap_clock_gettime(clockid_t, struct timespec* ts) {
    ts->tv_sec = static_cast<time_t>(g_hw.now_ms / 1000U);
    ts->tv_nsec = static_cast<long>((g_hw.now_ms % 1000U) * 1000000UL);
    return 0;
}

int __wrap___clock_gettime64(clockid_t, struct timespec*) __attribute__((alias("__wrap_clock_gettime")));

} // extern "C"

static void
test_set_brightness_behaviors() {
    g_hw.reset();
    display::DisplaySession session;
    assert(session.open(make_options()));

    // 首帧前只记录目标，不写面板。
    assert(session.set_brightness(128));
    assert(g_hw.count(EventKind::Brightness) == 0);

    // 触发首帧并推进 16 ms：按目标 128 渐亮，而不是 255。
    lv_obj_invalidate(lv_display_get_screen_active(session.handle()));
    assert(session.update() > 0);
    assert(g_hw.write_calls > 0);
    assert(g_hw.count(EventKind::Brightness) == 0);

    g_hw.now_ms += 16;
    assert(session.update() > 0);
    assert(g_hw.count(EventKind::Brightness) == 1);
    const uint8_t expected_step = static_cast<uint8_t>(128U * 16U * 584U / 90000U);
    assert(g_hw.events.back().kind == EventKind::Brightness && g_hw.events.back().value == expected_step);

    // 渐亮途中设置亮度：立即生效并结束渐亮。
    assert(session.set_brightness(64));
    assert(g_hw.count(EventKind::Brightness) == 2 && g_hw.events.back().value == 64);
    g_hw.now_ms += 400;
    assert(session.update() > 0);
    assert(g_hw.count(EventKind::Brightness) == 2);

    // 完成后设置亮度：立即生效。
    assert(session.set_brightness(200));
    assert(g_hw.count(EventKind::Brightness) == 3 && g_hw.events.back().value == 200);

    // 已完成时关闭不应补写。
    assert(session.close());
    assert(g_hw.count(EventKind::Brightness) == 3);
}

static void
test_sleep_wake_and_flush_suppression() {
    g_hw.reset();
    display::DisplaySession session;
    assert(session.open(make_options()));

    // 未息屏时重复 wake 无副作用。
    assert(session.wake());
    assert(g_hw.events.empty());

    // 先完成首帧。
    lv_obj_invalidate(lv_display_get_screen_active(session.handle()));
    assert(session.update() > 0);
    g_hw.now_ms += 300;
    assert(session.update() > 0);
    assert(g_hw.events.back().kind == EventKind::Brightness && g_hw.events.back().value == 0xFF);

    g_hw.events.clear();
    // sleep() 先写亮度 0 再睡眠；重复 sleep() 无副作用。
    assert(session.sleep());
    assert(g_hw.events.size() == 2);
    assert(g_hw.events[0].kind == EventKind::Brightness && g_hw.events[0].value == 0);
    assert(g_hw.events[1].kind == EventKind::Sleep);
    assert(session.sleep());
    assert(g_hw.events.size() == 2);

    // 息屏期间改目标亮度只记录，不写入。
    assert(session.set_brightness(100));
    assert(g_hw.count(EventKind::Brightness) == 1);

    // 息屏期间 LVGL 照常运行，但 flush 不访问 SPI。
    const int writes_before = g_hw.write_calls;
    lv_obj_invalidate(lv_display_get_screen_active(session.handle()));
    g_hw.now_ms += 50;
    assert(session.update() > 0);
    assert(g_hw.write_calls == writes_before);
    assert(g_hw.count(EventKind::Brightness) == 1);

    // wake() 不写亮度，并使整屏失效；重复 wake() 无副作用。
    g_hw.events.clear();
    assert(session.wake());
    assert(g_hw.events.size() == 1 && g_hw.events[0].kind == EventKind::Wake);
    assert(session.wake());
    assert(g_hw.events.size() == 1);

    // 下一完整帧推送后以新目标 100 渐亮恢复。
    g_hw.now_ms += 50;
    assert(session.update() > 0);
    assert(g_hw.write_calls > writes_before);
    assert(g_hw.count(EventKind::Brightness) == 0);

    g_hw.now_ms += 16;
    assert(session.update() > 0);
    assert(g_hw.count(EventKind::Brightness) == 1);
    assert(g_hw.events.back().value == static_cast<uint8_t>(100U * 16U * 584U / 90000U));

    // 退出时渐亮未完成、已出画面、无错且未息屏 -> 补写目标 100。
    assert(session.close());
    assert(g_hw.count(EventKind::Brightness) == 2 && g_hw.events.back().value == 100);
    // 重复 close() 无副作用。
    assert(session.close());
    assert(g_hw.close_calls == 1 && g_hw.count(EventKind::Brightness) == 2);
}

static void
test_close_skip_cases_and_errors() {
    // 1. 首帧前退出不补写。
    {
        g_hw.reset();
        display::DisplaySession session;
        assert(session.open(make_options()));
        assert(session.close());
        assert(g_hw.count(EventKind::Brightness) == 0);
    }

    // 2. 息屏状态下退出不补写。
    {
        g_hw.reset();
        display::DisplaySession session;
        assert(session.open(make_options()));
        lv_obj_invalidate(lv_display_get_screen_active(session.handle()));
        assert(session.update() > 0);
        assert(session.sleep());
        g_hw.events.clear();
        assert(session.close());
        assert(g_hw.count(EventKind::Brightness) == 0);
    }

    // 3. flush 出错后退出不补写。
    {
        g_hw.reset();
        display::DisplaySession session;
        assert(session.open(make_options()));
        lv_obj_invalidate(lv_display_get_screen_active(session.handle()));
        assert(session.update() > 0);
        g_hw.events.clear();
        g_hw.fail_write_errno = ETIMEDOUT;
        lv_obj_invalidate(lv_display_get_screen_active(session.handle()));
        g_hw.now_ms += 50;
        assert(session.update() < 0 && errno == ETIMEDOUT);
        assert(std::strcmp(session.error(), "display flush") == 0);
        assert(session.close());
        assert(g_hw.count(EventKind::Brightness) == 0);
    }

    // 4. rm_sleep / rm_wake 失败透传 errno 与错误步骤。
    {
        g_hw.reset();
        display::DisplaySession session;
        assert(session.open(make_options()));
        g_hw.fail_sleep_errno = EIO;
        assert(!session.sleep() && errno == EIO);
        assert(std::strcmp(session.error(), "display sleep") == 0);
        assert(session.close());
    }
    {
        g_hw.reset();
        display::DisplaySession session;
        assert(session.open(make_options()));
        assert(session.sleep());
        g_hw.fail_wake_errno = ETIMEDOUT;
        assert(!session.wake() && errno == ETIMEDOUT);
        assert(std::strcmp(session.error(), "display wake") == 0);
        assert(session.close());
    }
}

int
main() {
    test_set_brightness_behaviors();
    test_sleep_wake_and_flush_suppression();
    test_close_skip_cases_and_errors();
    return 0;
}
