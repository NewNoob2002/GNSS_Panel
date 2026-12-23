#include "KeyInput.h"

#include <cstring>
#include <unistd.h>

#include "linux_button.h"

namespace display {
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
    config.source = KeyConfig::Source::Evdev;
    return true;
}

KeyInput::~KeyInput() {
    if (evdev_fd_ >= 0) {
        ::close(evdev_fd_);
    }
}

bool
KeyInput::open(const KeyConfig& config) {
    source_ = config.source;
    switch (source_) {
        case KeyConfig::Source::Evdev: evdev_fd_ = linux_button_open(config.spec); return evdev_fd_ >= 0;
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
    const int code = linux_button_read_timed(evdev_fd_, &time_ms);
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
