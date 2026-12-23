// 命令行板型预设、退出信号与输入等待、显示会话的失败路径。
#include <cassert>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <initializer_list>
#include <unistd.h>
#include <vector>

#include "DisplaySession.h"
#include "EventWaiter.h"
#include "Options.h"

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
    assert(invalid({"--input", "none"}, CommandLine::DisplayOnly));
    assert(invalid({"--page", "Pages/SystemDash"}, CommandLine::DisplayOnly));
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
test_session_failure() {
    Options options;
    assert(parse(CommandLine::App, options, {"--spi", "/nonexistent/spidev"}) == ParseResult::Ok);
    display::DisplaySession session;
    assert(!session.open(options) && errno == ENOENT);
    assert(std::strcmp(session.error(), "display open") == 0 && !session.handle());
    assert(session.close() && session.close());
}

int
main() {
    test_options();
    test_waiter();
    test_session_failure();
    return 0;
}
