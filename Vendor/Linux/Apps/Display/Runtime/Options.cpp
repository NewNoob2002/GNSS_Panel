#include "Options.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <getopt.h>

namespace display {
namespace {

struct BoardProfile {
    const char* name;
    const char* description;
    const char* spi;
    const char* dc;
    const char* reset;
    uint32_t speed_hz;
    const char* input; // 写法同 --input
};

// 接线与已验证速率见 Vendor/Linux/board/rk3506j/HARDWARE.md；首项为默认板型。
constexpr BoardProfile kBoards[] = {
    {"sample", "RK3506 打样板，FPC 直连", "/dev/spidev0.0", "GPIO0_C4", "GPIO0_C5", 47000000, "gpio:GPIO1_C6,GPIO1_C7"},
    {"atk", "正点原子评估板，飞线", "/dev/spidev0.0", "GPIO0_C5", "GPIO0_C4", 32000000, "/dev/input/event0"},
};
constexpr uint32_t kMaxChunk = 32768;

enum Option : int { kBoard = 256, kSpi, kDc, kRst, kSpeed, kChunk, kInput, kPage };

const option kLongOptions[] = {
    {"board", required_argument, nullptr, kBoard}, {"spi", required_argument, nullptr, kSpi},
    {"dc", required_argument, nullptr, kDc},       {"rst", required_argument, nullptr, kRst},
    {"speed", required_argument, nullptr, kSpeed}, {"chunk", required_argument, nullptr, kChunk},
    {"input", required_argument, nullptr, kInput}, {"page", required_argument, nullptr, kPage},
    {"help", no_argument, nullptr, 'h'},           {nullptr, 0, nullptr, 0},
};

void
usage(const char* program, CommandLine kind) {
    std::printf("用法: %s [选项]\n"
                "  --board NAME   板型预设（默认 %s），其余选项覆盖预设\n",
                program, kBoards[0].name);
    for (const BoardProfile& board : kBoards) {
        std::printf("                   %-7s %s：%s DC=%s RST=%s %u Hz 按键 %s\n", board.name, board.description,
                    board.spi, board.dc, board.reset, board.speed_hz, board.input);
    }
    std::printf("  --spi DEV      spidev 设备\n"
                "  --dc PIN       DC 引脚：GPIO0_C5、/dev/gpiochip0:21 或 0:21\n"
                "  --rst PIN      复位引脚，格式同上\n"
                "  --speed HZ     SPI 请求速率；实际速率由控制器向下取整\n"
                "  --chunk BYTES  单次传输字节数，4 到 %u 的偶数（默认 4096）\n",
                kMaxChunk);
    if (kind == CommandLine::App) {
        std::printf("  --input SRC    按键来源：evdev 设备路径、gpio:POWER,FUNCTION[,high|low]\n"
                    "                 sysfs:NUMBER,FUNCTION[,high|low]（电源键须已导出）或 none\n"
                    "                 GPIO 默认按下为高\n"
                    "  --page PATH    直接打开页面（如 Pages/SystemDash），不使用按键\n");
    }
}

/** 只接受 1..max 的十进制数；strtoul 会放过空白与负号，因此先查首字符。 */
bool
parse_number(const char* text, uint32_t max, uint32_t& value) {
    char* end = nullptr;
    errno = 0;
    const unsigned long parsed = std::strtoul(text, &end, 10);
    if (errno || text[0] < '0' || text[0] > '9' || *end || parsed == 0 || parsed > max) {
        return false;
    }
    value = static_cast<uint32_t>(parsed);
    return true;
}

bool
apply_board(const char* name, Options& options) {
    for (const BoardProfile& board : kBoards) {
        if (std::strcmp(name, board.name) == 0) {
            options.board = board.name;
            options.spi = board.spi;
            options.speed_hz = board.speed_hz;
            return parse_key_config(board.input, options.input) && linux_gpio_parse_pin(board.dc, &options.dc) == 0
                   && linux_gpio_parse_pin(board.reset, &options.reset) == 0;
        }
    }
    return false;
}

bool
apply_option(int code, const char* value, Options& options) {
    switch (code) {
        case kBoard: return true; // 已在第一遍处理
        case kSpi: options.spi = value; return value[0] != '\0';
        case kDc: return linux_gpio_parse_pin(value, &options.dc) == 0;
        case kRst: return linux_gpio_parse_pin(value, &options.reset) == 0;
        case kSpeed: return parse_number(value, UINT32_MAX, options.speed_hz);
        case kChunk:
            return parse_number(value, kMaxChunk, options.chunk) && options.chunk >= 4 && options.chunk % 2 == 0;
        case kInput: return parse_key_config(value, options.input);
        case kPage: options.page = value; return value[0] != '\0';
        default: return false;
    }
}

bool
is_app_option(int code) {
    return code == kInput || code == kPage;
}

} // namespace

bool
configure_panel(const char* board, const char* input, Options& options) {
    options = Options{};
    return apply_board(board ? board : kBoards[0].name, options)
           && (!input || apply_option(kInput, input, options));
}

ParseResult
parse_options(int argc, char** argv, CommandLine kind, Options& options) {
    options = Options{};
    const char* board = kBoards[0].name;

    // 第一遍只取板型，使 --board 与其他选项的先后顺序不影响结果。
    optind = 0; // glibc：完全重置解析状态
    opterr = 0;
    int code = 0;
    while ((code = getopt_long(argc, argv, "h", kLongOptions, nullptr)) != -1) {
        if (code == 'h') {
            usage(argv[0], kind);
            return ParseResult::Help;
        }
        if (code == kBoard) {
            board = optarg;
        }
    }
    if (!configure_panel(board, nullptr, options)) {
        std::fprintf(stderr, "%s: 未知板型 %s\n", argv[0], board);
        return ParseResult::Invalid;
    }
    if (kind == CommandLine::DisplayOnly) {
        options.input = KeyConfig{};
    }

    bool input_given = false;
    optind = 0;
    opterr = 1;
    int index = 0;
    while ((code = getopt_long(argc, argv, "h", kLongOptions, &index)) != -1) {
        if (code == '?') {
            std::fprintf(stderr, "用 --help 查看用法\n");
            return ParseResult::Invalid;
        }
        if (kind == CommandLine::DisplayOnly && is_app_option(code)) {
            std::fprintf(stderr, "%s: 不支持 --%s\n", argv[0], kLongOptions[index].name);
            return ParseResult::Invalid;
        }
        if (!apply_option(code, optarg, options)) {
            std::fprintf(stderr, "%s: --%s 的值无效: %s\n", argv[0], kLongOptions[index].name, optarg);
            return ParseResult::Invalid;
        }
        input_given = input_given || code == kInput;
    }
    if (optind < argc) {
        std::fprintf(stderr, "%s: 多余的参数 %s，用 --help 查看用法\n", argv[0], argv[optind]);
        return ParseResult::Invalid;
    }
    if (options.page) {
        // 预设按键自动停用；明确指定的按键与 --page 矛盾，报错而不是忽略。
        if (input_given && options.input.source != KeyConfig::Source::None) {
            std::fprintf(stderr, "%s: --page 不能与按键来源同用\n", argv[0]);
            return ParseResult::Invalid;
        }
        options.input = KeyConfig{};
    }
    return ParseResult::Ok;
}

} // namespace display
