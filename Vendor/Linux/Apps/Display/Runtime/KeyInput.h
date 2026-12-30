#pragma once
#include <cstdint>

#include "linux_gpio.h"
#include "linux_gpio_button.h"

namespace display {

/** 按键来源；由 parse_key_config() 从 --input 或板型预设得到。 */
struct KeyConfig {
    enum class Source { None, Evdev, Gpio, Sysfs };

    Source source = Source::None;
    const char* spec = "none"; // 原始文本，用于日志；指向 argv 或静态存储
    linux_gpio_pin power{};    // 仅 Gpio
    linux_gpio_pin function{}; // Gpio 或 Sysfs；Gpio 时与 power 同一 gpiochip
    uint32_t sysfs_gpio = 0;   // 仅 Sysfs，电源键的旧 sysfs 编号
    bool active_low = false;   // Gpio 或 Sysfs
};

/**
 * 解析 none、evdev 路径、gpio:POWER,FUNCTION[,high|low] 或 sysfs:NUMBER,FUNCTION[,high|low]。
 * 默认按下为高。gpio 模式的两脚必须不同且位于同一 gpiochip。
 */
bool parse_key_config(const char* spec, KeyConfig& config);

struct KeyEvent {
    enum class Key { Power, Function };

    Key key;
    bool pressed;
    uint64_t time_ms; // CLOCK_MONOTONIC
};

/** 两个面板按键的统一输入：屏蔽 evdev 与 GPIO 的差别，不依赖 App。 */
class KeyInput {
  public:
    enum class Result { Event, Empty, Error };

    KeyInput() = default;
    ~KeyInput();
    KeyInput(const KeyInput&) = delete;
    KeyInput& operator=(const KeyInput&) = delete;

    /** 每个对象只打开一次；Source::None 时成功且不产生事件。失败时设置 errno。 */
    bool open(const KeyConfig& config);

    /** 取出下一个按键变化；应反复调用到 Empty。Error 时设置 errno。 */
    Result read(KeyEvent& event);

    /** 供等待使用的描述符；Sysfs 模式只等待功能键，电源键由 read() 采样。 */
    int
    fd() const {
        return source_ == KeyConfig::Source::Evdev ? evdev_fd_ : gpio_.fd;
    }

    /** open() 找不到已导出的电源键 value 时的专用诊断。 */
    const char*
    open_error() const {
        return open_error_;
    }

    static constexpr int kSysfsPollMs = 5;

  private:
    bool open_sysfs(const KeyConfig& config);
    Result read_sysfs(KeyEvent& event);

    KeyConfig::Source source_ = KeyConfig::Source::None;
    int evdev_fd_ = -1;
    linux_gpio_button gpio_{-1, 0, 0, 0, 0, 0};
    int sysfs_fd_ = -1;
    const char* open_error_ = nullptr;
    bool sysfs_active_low_ = false;
    bool sysfs_pressed_ = false;
    bool sysfs_initial_press_ = false;
    uint64_t sysfs_opened_ms_ = 0;
};

} // namespace display
