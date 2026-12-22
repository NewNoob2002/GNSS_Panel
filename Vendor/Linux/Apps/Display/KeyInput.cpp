#include "KeyInput.h"

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <unistd.h>

#include "App.h"
#include "linux_button.h"

namespace {
/** 与 linux_button_open() 选定的 CLOCK_MONOTONIC 事件时间戳同源（libstdc++ 的 steady_clock）。 */
uint64_t
monotonic_ms() {
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}
} // namespace

KeyInput::~KeyInput() {
    if (fd_ >= 0) {
        ::close(fd_);
    }
}

bool
KeyInput::open(const char* device) {
    if (!device) {
        return true;
    }
    fd_ = linux_button_open(device);
    return fd_ >= 0;
}

bool
KeyInput::dispatch(App& app) {
    if (fd_ < 0) {
        return true;
    }
    const uint64_t now = monotonic_ms();
    // 一次读空队列：一次按键对应多条 evdev 记录，慢帧不能延迟或合并单击，每个变化保留自己的时间戳。
    for (;;) {
        unsigned long long event_ms = 0;
        const int event = linux_button_read_timed(fd_, &event_ms);
        if (event == LINUX_BUTTON_NONE) {
            break;
        }
        if (event < 0) {
            const int error = errno;
            app.cancel_input();
            errno = error;
            return false;
        }
        const bool pressed = event == LINUX_POWER_PRESS || event == LINUX_FUNCTION_PRESS;
        const bool power = event == LINUX_POWER_PRESS || event == LINUX_POWER_RELEASE;
        app.on_key_at(power ? App::Key::Power : App::Key::Function, pressed, event_ms);
    }
    app.poll_keys(now);
    return true;
}
