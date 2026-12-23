#include "KeyInput.h"

#include <cstring>
#include <string>
#include <unistd.h>

#include "linux_button.h"

namespace display {
namespace {
constexpr char kGpioPrefix[] = "gpio:";

bool
parse_gpio(const std::string& text, KeyConfig& config) {
    const auto first = text.find(',');
    if (first == std::string::npos) {
        return false;
    }
    const auto second = text.find(',', first + 1);
    if (second != std::string::npos) {
        const std::string level = text.substr(second + 1);
        if (level != "high" && level != "low") {
            return false;
        }
        config.active_low = level == "low";
    }
    const std::string power = text.substr(0, first);
    const std::string function = text.substr(first + 1, second == std::string::npos ? second : second - first - 1);
    return linux_gpio_parse_pin(power.c_str(), &config.power) == 0
           && linux_gpio_parse_pin(function.c_str(), &config.function) == 0
           && std::strcmp(config.power.chip, config.function.chip) == 0
           && config.power.offset != config.function.offset;
}
} // namespace

bool
parse_key_config(const char* spec, KeyConfig& config) {
    config = KeyConfig{};
    if (!spec || !spec[0]) {
        return false;
    }
    config.spec = spec;
    if (std::strcmp(spec, "none") == 0) {
        return true;
    }
    constexpr size_t prefix = sizeof(kGpioPrefix) - 1;
    if (std::strncmp(spec, kGpioPrefix, prefix) == 0) {
        config.source = KeyConfig::Source::Gpio;
        return parse_gpio(spec + prefix, config);
    }
    config.source = KeyConfig::Source::Evdev;
    return true;
}

KeyInput::~KeyInput() {
    if (evdev_fd_ >= 0) {
        ::close(evdev_fd_);
    }
    linux_gpio_button_close(&gpio_);
}

bool
KeyInput::open(const KeyConfig& config) {
    source_ = config.source;
    switch (source_) {
        case KeyConfig::Source::Evdev: evdev_fd_ = linux_button_open(config.spec); return evdev_fd_ >= 0;
        case KeyConfig::Source::Gpio:
            return linux_gpio_button_open(&gpio_, &config.power, &config.function, config.active_low) == 0;
        case KeyConfig::Source::None: break;
    }
    return true;
}

KeyInput::Result
KeyInput::read(KeyEvent& event) {
    if (source_ == KeyConfig::Source::None) {
        return Result::Empty;
    }
    unsigned long long time_ms = 0;
    const int code = source_ == KeyConfig::Source::Gpio ? linux_gpio_button_read_timed(&gpio_, &time_ms)
                                                        : linux_button_read_timed(evdev_fd_, &time_ms);
    if (code < 0) {
        return Result::Error;
    }
    if (code == LINUX_BUTTON_NONE) {
        return Result::Empty;
    }
    const bool power = code == LINUX_POWER_PRESS || code == LINUX_POWER_RELEASE;
    event.key = power ? KeyEvent::Key::Power : KeyEvent::Key::Function;
    event.pressed = code == LINUX_POWER_PRESS || code == LINUX_FUNCTION_PRESS;
    event.time_ms = time_ms;
    return Result::Event;
}

} // namespace display
