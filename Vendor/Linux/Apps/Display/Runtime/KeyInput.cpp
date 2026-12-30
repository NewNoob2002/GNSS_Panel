#include "KeyInput.h"

#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <unistd.h>

#include "linux_button.h"

namespace display {
namespace {
constexpr char kGpioPrefix[] = "gpio:";
constexpr char kSysfsPrefix[] = "sysfs:";

bool
parse_gpio_keys(const std::string& text, KeyConfig& config) {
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
    if (linux_gpio_parse_pin(function.c_str(), &config.function) != 0) {
        return false;
    }
    if (config.source == KeyConfig::Source::Sysfs) {
        const char* end = power.data() + power.size();
        const auto parsed = std::from_chars(power.data(), end, config.sysfs_gpio);
        return parsed.ec == std::errc{} && parsed.ptr == end;
    }
    return linux_gpio_parse_pin(power.c_str(), &config.power) == 0
           && std::strcmp(config.power.chip, config.function.chip) == 0
           && config.power.offset != config.function.offset;
}

uint64_t
monotonic_ms() {
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

bool
sample_sysfs(int fd, bool active_low, bool& pressed) {
    char value;
    ssize_t size;
    do {
        size = pread(fd, &value, 1, 0);
    } while (size < 0 && errno == EINTR);
    if (size < 0) {
        return false;
    }
    if (size != 1 || (value != '0' && value != '1')) {
        errno = EIO;
        return false;
    }
    pressed = (value == '1') != active_low;
    return true;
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
        return parse_gpio_keys(spec + prefix, config);
    }
    constexpr size_t sysfs_prefix = sizeof(kSysfsPrefix) - 1;
    if (std::strncmp(spec, kSysfsPrefix, sysfs_prefix) == 0) {
        config.source = KeyConfig::Source::Sysfs;
        return parse_gpio_keys(spec + sysfs_prefix, config);
    }
    config.source = KeyConfig::Source::Evdev;
    return true;
}

KeyInput::~KeyInput() {
    if (evdev_fd_ >= 0) {
        ::close(evdev_fd_);
    }
    if (sysfs_fd_ >= 0) {
        ::close(sysfs_fd_);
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
        case KeyConfig::Source::Sysfs: return open_sysfs(config);
        case KeyConfig::Source::None: break;
    }
    return true;
}

bool
KeyInput::open_sysfs(const KeyConfig& config) {
    const std::string path = "/sys/class/gpio/gpio" + std::to_string(config.sysfs_gpio) + "/value";
    sysfs_fd_ = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (sysfs_fd_ < 0) {
        if (errno == ENOENT) {
            open_error_ = "业务尚未导出该 GPIO";
        }
        return false;
    }
    sysfs_active_low_ = config.active_low;
    if (!sample_sysfs(sysfs_fd_, sysfs_active_low_, sysfs_pressed_)) {
        return false;
    }
    sysfs_initial_press_ = sysfs_pressed_;
    sysfs_opened_ms_ = monotonic_ms();
    return linux_gpio_button_open(&gpio_, nullptr, &config.function, config.active_low) == 0;
}

KeyInput::Result
KeyInput::read_sysfs(KeyEvent& event) {
    bool pressed;
    if (!sample_sysfs(sysfs_fd_, sysfs_active_low_, pressed)) {
        return Result::Error;
    }
    if (pressed == sysfs_pressed_) {
        return Result::Empty;
    }
    sysfs_pressed_ = pressed;
    event = {KeyEvent::Key::Power, pressed, monotonic_ms()};
    return Result::Event;
}

KeyInput::Result
KeyInput::read(KeyEvent& event) {
    if (source_ == KeyConfig::Source::None) {
        return Result::Empty;
    }
    if (sysfs_initial_press_) {
        sysfs_initial_press_ = false;
        event = {KeyEvent::Key::Power, true, sysfs_opened_ms_};
        return Result::Event;
    }
    unsigned long long time_ms = 0;
    const int code = source_ == KeyConfig::Source::Evdev ? linux_button_read_timed(evdev_fd_, &time_ms)
                                                         : linux_gpio_button_read_timed(&gpio_, &time_ms);
    if (code < 0) {
        return Result::Error;
    }
    if (code == LINUX_BUTTON_NONE) {
        return source_ == KeyConfig::Source::Sysfs ? read_sysfs(event) : Result::Empty;
    }
    const bool power = code == LINUX_POWER_PRESS || code == LINUX_POWER_RELEASE;
    event.key = power ? KeyEvent::Key::Power : KeyEvent::Key::Function;
    event.pressed = code == LINUX_POWER_PRESS || code == LINUX_FUNCTION_PRESS;
    event.time_ms = time_ms;
    return Result::Event;
}

} // namespace display
