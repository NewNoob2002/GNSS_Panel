// 命令行板型预设、退出信号与输入等待、显示会话的失败路径。
#include <cassert>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <getopt.h>
#include <initializer_list>
#include <unistd.h>
#include <vector>

#include "BrightnessFade.h"
#include "DisplaySession.h"
#include "EventWaiter.h"
#include "Options.h"

using display::BrightnessFade;

using display::CommandLine;
using display::EventWaiter;
using display::KeyConfig;
using display::Options;
using display::ParseResult;

static ParseResult
parse(CommandLine kind, Options& options, std::initializer_list<const char*> args) {
    std::vector<char*> argv{const_cast<char*>("test")};
    for (const char* arg : args) {
        argv.push_back(const_cast<char*>(arg));
    }
    argv.push_back(nullptr);
    return display::parse_options(static_cast<int>(argv.size()) - 1, argv.data(), kind, options);
}

static bool
invalid(std::initializer_list<const char*> args, CommandLine kind = CommandLine::App) {
    Options options;
    return parse(kind, options, args) == ParseResult::Invalid;
}

static bool
is_pin(const linux_gpio_pin& pin, const char* chip, uint32_t offset) {
    return std::strcmp(pin.chip, chip) == 0 && pin.offset == offset;
}

static void
test_options() {
    Options options;
    // 默认即打样板：DC/RST 与评估板相反，按键直连 GPIO1_C6/C7，按下为高。
    assert(parse(CommandLine::App, options, {}) == ParseResult::Ok);
    assert(std::strcmp(options.board, "sample") == 0 && std::strcmp(options.spi, "/dev/spidev0.0") == 0);
    assert(is_pin(options.dc, "/dev/gpiochip0", 20) && is_pin(options.reset, "/dev/gpiochip0", 21));
    assert(options.speed_hz == 47000000 && options.chunk == 4096 && !options.page);
    assert(options.input.source == KeyConfig::Source::Gpio && !options.input.active_low);
    assert(is_pin(options.input.power, "/dev/gpiochip1", 22) && is_pin(options.input.function, "/dev/gpiochip1", 23));

    assert(parse(CommandLine::App, options, {"--board", "atk"}) == ParseResult::Ok);
    assert(is_pin(options.dc, "/dev/gpiochip0", 21) && is_pin(options.reset, "/dev/gpiochip0", 20));
    assert(options.speed_hz == 32000000 && options.input.source == KeyConfig::Source::Evdev);
    assert(std::strcmp(options.input.spec, "/dev/input/event0") == 0);

    // 覆盖项与 --board 的先后无关。
    assert(parse(CommandLine::App, options,
                 {"--speed=16000000", "--dc", "GPIO1_A2", "--board", "atk", "--chunk", "2048", "--input", "none",
                  "--page", "Pages/SystemDash", "--spi", "/dev/spidev1.0"})
           == ParseResult::Ok);
    assert(options.speed_hz == 16000000 && options.chunk == 2048 && options.input.source == KeyConfig::Source::None);
    assert(is_pin(options.dc, "/dev/gpiochip1", 2) && is_pin(options.reset, "/dev/gpiochip0", 20));
    assert(std::strcmp(options.page, "Pages/SystemDash") == 0 && std::strcmp(options.spi, "/dev/spidev1.0") == 0);

    assert(parse(CommandLine::DisplayOnly, options, {"--board", "atk"}) == ParseResult::Ok);
    assert(options.input.source == KeyConfig::Source::None);
    // 按键来源可在任一板型上互换；--page 停用预设按键，但不接受明确指定的按键。
    assert(parse(CommandLine::App, options, {"--input", "/dev/input/event2"}) == ParseResult::Ok);
    assert(options.input.source == KeyConfig::Source::Evdev);
    assert(parse(CommandLine::App, options, {"--board", "atk", "--input", "gpio:1:3,1:4,low"}) == ParseResult::Ok);
    assert(options.input.source == KeyConfig::Source::Gpio && options.input.active_low);
    assert(parse(CommandLine::App, options, {"--input", "sysfs:54,GPIO1_C7"}) == ParseResult::Ok);
    assert(options.input.source == KeyConfig::Source::Sysfs && options.input.sysfs_gpio == 54);
    assert(!options.input.active_low && is_pin(options.input.function, "/dev/gpiochip1", 23));
    assert(parse(CommandLine::App, options, {"--input=sysfs:0,0:1,low"}) == ParseResult::Ok);
    assert(options.input.source == KeyConfig::Source::Sysfs && options.input.sysfs_gpio == 0);
    assert(options.input.active_low && is_pin(options.input.function, "/dev/gpiochip0", 1));
    assert(parse(CommandLine::App, options, {"--input=sysfs:54,GPIO1_C7,high"}) == ParseResult::Ok);
    assert(!options.input.active_low);
    for (const char* board : {"sample", "atk"}) {
        assert(parse(CommandLine::App, options, {"--board", board, "--page", "Pages/SystemDash"}) == ParseResult::Ok);
        assert(options.input.source == KeyConfig::Source::None);
    }
    assert(parse(CommandLine::App, options, {"--help"}) == ParseResult::Help);

    assert(invalid({"--board", "x"}) && invalid({"--unknown"}) && invalid({"--speed"}));
    assert(invalid({"/dev/spidev0.0", "32000000"}));
    for (const char* speed : {"0", "-1", " 1", "1x", "", "4294967296", "99999999999999999999999"}) {
        assert(invalid({"--speed", speed}));
    }
    for (const char* chunk : {"0", "2", "4097", "32770"}) {
        assert(invalid({"--chunk", chunk}));
    }
    assert(invalid({"--dc", "GPIO0_E1"}) && invalid({"--rst", ""}) && invalid({"--spi", ""}));
    assert(invalid({"--input", "/dev/input/event0", "--page", "Pages/SystemDash"}));
    for (const char* input : {"", "gpio:", "gpio:GPIO1_C6", "gpio:GPIO1_C6,GPIO1_C6", "gpio:GPIO0_C6,GPIO1_C7",
                              "gpio:GPIO1_C6,GPIO1_C7,", "gpio:GPIO1_C6,GPIO1_C7,up", "gpio:GPIO1_C6,GPIO1_C7,low,x"}) {
        assert(invalid({"--input", input}));
    }
    for (const char* input : {"sysfs:", "sysfs:54", "sysfs:,GPIO1_C7", "sysfs:54,", "sysfs:54,GPIO1_C7,",
                              "sysfs:54,GPIO1_C7,up", "sysfs:54,GPIO1_C7,low,x", "sysfs:54,invalid",
                              "sysfs:GPIO1_C6,GPIO1_C7", "sysfs:-1,GPIO1_C7", "sysfs:+54,GPIO1_C7",
                              "sysfs: 54,GPIO1_C7", "sysfs:0x36,GPIO1_C7", "sysfs:4294967296,GPIO1_C7"}) {
        assert(invalid({"--input", input}));
    }
    assert(invalid({"--input", "none"}, CommandLine::DisplayOnly));
    assert(invalid({"--page", "Pages/SystemDash"}, CommandLine::DisplayOnly));
}

static void
test_configure_panel() {
    // 面板线程加载同一份板型预设与按键来源，但不经过 getopt，也不改动它的全局状态。
    Options options;
    optind = 5;
    opterr = 0;
    assert(display::configure_panel(nullptr, nullptr, options));
    assert(std::strcmp(options.board, "sample") == 0 && options.input.source == KeyConfig::Source::Gpio);
    assert(display::configure_panel("atk", "sysfs:54,GPIO1_C7", options));
    assert(std::strcmp(options.board, "atk") == 0 && options.speed_hz == 32000000);
    assert(options.input.source == KeyConfig::Source::Sysfs && options.input.sysfs_gpio == 54);
    assert(is_pin(options.input.function, "/dev/gpiochip1", 23) && !options.input.active_low);
    assert(!display::configure_panel("no-such-board", nullptr, options));
    assert(!display::configure_panel(nullptr, "sysfs:54", options));
    assert(optind == 5 && opterr == 0);
    optind = 1;
    opterr = 1;
}

static void
test_waiter() {
    using Event = EventWaiter::Event;
    int pipe_fd[2];
    assert(pipe(pipe_fd) == 0);
    {
        EventWaiter waiter;
        assert(waiter.open());
        assert(waiter.wait(-1, 1) == Event::Timeout && waiter.wait(pipe_fd[0], 1) == Event::Timeout);
        assert(write(pipe_fd[1], "x", 1) == 1);
        assert(waiter.wait(pipe_fd[0], 1000) == Event::Input);
        // 同时就绪时退出优先，且每个信号只报告一次。
        for (int signal : {SIGTERM, SIGINT}) {
            assert(raise(signal) == 0);
            assert(waiter.wait(pipe_fd[0], 1000) == Event::Stop);
        }
        assert(waiter.wait(-1, 1) == Event::Timeout);
        // 对端关闭（设备拔出）交给读取方处理，而不是一直超时。
        char byte;
        assert(read(pipe_fd[0], &byte, 1) == 1 && close(pipe_fd[1]) == 0);
        assert(waiter.wait(pipe_fd[0], 1000) == Event::Input);
        assert(close(pipe_fd[0]) == 0);
        errno = 0;
        assert(waiter.wait(pipe_fd[0], 1000) == Event::Error && errno == EBADF);
    }
    sigset_t mask;
    assert(sigprocmask(SIG_SETMASK, nullptr, &mask) == 0);
    assert(!sigismember(&mask, SIGTERM) && !sigismember(&mask, SIGINT));
}

static void
test_brightness_fade() {
    // 1. 起止值、16 ms 节流、单调不减与曲线精确性。
    {
        BrightnessFade fade;
        assert(fade.target() == 0xFF && !fade.needs_close_flush());
        assert(!fade.poll(0).has_value());
        assert(!fade.poll(999).has_value());
        fade.on_frame_complete(100);
        assert(fade.needs_close_flush());
        assert(!fade.poll(100).has_value());
        assert(!fade.poll(115).has_value());

        uint8_t prev = 0;
        uint32_t now = 116;
        uint32_t last_emit_t = 0;
        bool finished = false;
        while (now <= 420) {
            const auto value = fade.poll(now);
            if (value.has_value()) {
                assert(*value >= prev);
                prev = *value;
                last_emit_t = now;
                if (now - 100 >= BrightnessFade::kFadeDurationMs) {
                    assert(*value == 0xFF);
                    finished = true;
                    break;
                }
                const uint32_t elapsed = now - 100;
                const uint32_t expected = 255U * elapsed * (2U * 300U - elapsed) / (300U * 300U);
                assert(*value == expected);
                // 节流：发步后 15 ms 内不再发射。
                assert(!fade.poll(now + 15).has_value());
                now += 16;
            } else {
                ++now;
            }
        }
        assert(finished && last_emit_t >= 400 && !fade.needs_close_flush());
        assert(!fade.poll(1000).has_value());
    }

    // 2. 首帧超时兜底（从首次 poll 计时，而非 reset 时刻）。
    {
        BrightnessFade fade;
        assert(!fade.set_target(180));
        assert(!fade.poll(500).has_value());
        assert(!fade.poll(1499).has_value());
        assert(!fade.needs_close_flush());
        const auto fallback = fade.poll(1500);
        assert(fallback.has_value() && *fallback == 180);
        assert(!fade.needs_close_flush());
        assert(!fade.poll(3000).has_value());
    }

    // 3. 渐亮途中改 target 立即生效并结束渐亮；完成后再改也立即生效。
    {
        BrightnessFade fade;
        fade.on_frame_complete(0);
        const auto first = fade.poll(16);
        assert(first.has_value() && *first > 0 && *first < 255);
        assert(fade.set_target(120));
        assert(!fade.needs_close_flush());
        assert(!fade.poll(32).has_value());
        assert(!fade.poll(400).has_value());
        assert(fade.set_target(200));
        assert(fade.target() == 200);
    }

    // 4. uint32_t 时钟回绕（首帧超时与渐亮均正确）。
    {
        BrightnessFade fade;
        const uint32_t start = UINT32_MAX - 100U;
        assert(!fade.poll(start).has_value());
        assert(!fade.poll(start + 999U).has_value());
        const auto fallback = fade.poll(start + 1000U);
        assert(fallback.has_value() && *fallback == 0xFF);
    }
    {
        BrightnessFade fade;
        const uint32_t start = UINT32_MAX - 10U;
        fade.on_frame_complete(start);
        assert(!fade.poll(start + 15U).has_value());
        const auto step1 = fade.poll(start + 16U);
        assert(step1.has_value() && *step1 > 0);
        const auto done = fade.poll(start + 300U);
        assert(done.has_value() && *done == 0xFF);
    }

    // 5. 息屏与唤醒：息屏中改 target 只记录，唤醒后等完整帧重新渐亮到新 target。
    {
        BrightnessFade fade;
        fade.on_frame_complete(0);
        assert(fade.poll(16).has_value());
        assert(fade.needs_close_flush());
        fade.sleep();
        assert(!fade.needs_close_flush());
        assert(!fade.set_target(90));
        assert(!fade.poll(1000).has_value());
        fade.wake();
        assert(!fade.needs_close_flush());
        assert(!fade.poll(2000).has_value());
        fade.on_frame_complete(2050);
        assert(fade.needs_close_flush());
        const auto mid = fade.poll(2066);
        assert(mid.has_value() && *mid == 90U * 16U * 584U / 90000U);
        const auto end = fade.poll(2350);
        assert(end.has_value() && *end == 90);
        assert(!fade.needs_close_flush());
    }
}

static void
test_session_failure() {
    Options options;
    assert(parse(CommandLine::App, options, {"--spi", "/nonexistent/spidev"}) == ParseResult::Ok);
    display::DisplaySession session;
    errno = 0;
    assert(!session.set_brightness(128) && errno == EIO);
    errno = 0;
    assert(!session.sleep() && errno == EIO);
    errno = 0;
    assert(!session.wake() && errno == EIO);
    assert(!session.open(options) && errno == ENOENT);
    assert(std::strcmp(session.error(), "display open") == 0 && !session.handle());
    assert(session.close() && session.close());
}

int
main() {
    test_options();
    test_configure_panel();
    test_waiter();
    test_brightness_fade();
    test_session_failure();
    return 0;
}
