#pragma once
#include <cstdint>

#include "KeyInput.h"
#include "linux_gpio.h"

namespace display {

/** 打开屏幕所需的参数；字符串指向 argv 或静态存储。 */
struct Options {
    const char* board = nullptr;
    const char* spi = nullptr;
    linux_gpio_pin dc{};
    linux_gpio_pin reset{};
    uint32_t speed_hz = 0;
    uint32_t chunk = 4096;      // 单次 spidev 传输上限，与内核默认 spidev.bufsiz 一致
    KeyConfig input{};          // 按键来源
    const char* page = nullptr; // 启动后直接打开并停留的页面，仅用于显示检查；此时不使用按键
};

enum class ParseResult { Ok, Help, Invalid };

/** 是否接受只对完整应用有意义的 --input 与 --page。 */
enum class CommandLine { DisplayOnly, App };

/**
 * 以板型预设为底，用命令行逐项覆盖。
 * Invalid 时已向 stderr 说明原因；Help 时已向 stdout 打印用法。
 */
ParseResult parse_options(int argc, char** argv, CommandLine kind, Options& options);

} // namespace display
