// KeyInput 的两种来源：以管道代替内核描述符，检查 GPIO 申请参数、初始电平、事件映射与失败清理。
#include <cassert>
#include <cerrno>
#include <cstdarg>
#include <cstring>
#include <fcntl.h>
#include <linux/gpio.h>
#include <linux/input.h>
#include <unistd.h>

#include "KeyInput.h"

using display::KeyConfig;
using display::KeyEvent;
using display::KeyInput;
using Key = KeyEvent::Key;
using Result = KeyInput::Result;

namespace {
int write_fd = -1; // 事件写入端
int line_fd = -1;  // 交给被测代码的读取端
uint64_t initial_bits = 0;
bool expect_low = false;
int fail_request = 0; // 非 0 时以该 errno 拒绝申请
bool fail_values = false;

bool
is_open(int fd) {
    return fcntl(fd, F_GETFD) >= 0;
}

void
make_pipe() {
    int fds[2];
    assert(pipe(fds) == 0);
    line_fd = fds[0];
    write_fd = fds[1];
}
} // namespace

extern "C" {
int __real_open(const char* path, int flags, ...);

int
__wrap_open(const char* path, int flags, ...) {
    assert(flags & O_CLOEXEC);
    if (std::strcmp(path, "/dev/gpiochip1") == 0) {
        return __real_open("/dev/null", O_RDONLY | O_CLOEXEC);
    }
    if (std::strcmp(path, "evdev") == 0) {
        assert(flags & O_NONBLOCK);
        make_pipe();
        assert(fcntl(line_fd, F_SETFL, O_NONBLOCK) == 0);
        return line_fd;
    }
    errno = ENOENT;
    return -1;
}

int
__wrap_ioctl(int fd, unsigned long operation, ...) {
    va_list args;
    va_start(args, operation);
    void* data = va_arg(args, void*);
    va_end(args);
    if (operation == GPIO_V2_GET_LINE_IOCTL) {
        auto* request = static_cast<gpio_v2_line_request*>(data);
        assert(request->num_lines == 2 && request->offsets[0] == 22 && request->offsets[1] == 23);
        const uint64_t base = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_EDGE_RISING | GPIO_V2_LINE_FLAG_EDGE_FALLING;
        assert(request->config.flags == (base | (expect_low ? GPIO_V2_LINE_FLAG_ACTIVE_LOW : 0)));
        if (fail_request) {
            errno = fail_request;
            return -1;
        }
        make_pipe();
        request->fd = line_fd;
        return 0;
    }
    if (operation == GPIO_V2_LINE_GET_VALUES_IOCTL) {
        assert(fd == line_fd);
        if (fail_values) {
            errno = EIO;
            return -1;
        }
        static_cast<gpio_v2_line_values*>(data)->bits = initial_bits;
        return 0;
    }
    assert(operation == EVIOCSCLOCKID && fd == line_fd);
    return 0;
}

int __wrap_open64(const char*, int, ...) __attribute__((alias("__wrap_open")));
int __wrap___ioctl_time64(int, unsigned long, ...) __attribute__((alias("__wrap_ioctl")));
}

namespace {
void
send_edge(uint32_t offset, bool rising, uint64_t time_ns) {
    gpio_v2_line_event event{};
    event.offset = offset;
    event.id = rising ? GPIO_V2_LINE_EVENT_RISING_EDGE : GPIO_V2_LINE_EVENT_FALLING_EDGE;
    event.timestamp_ns = time_ns;
    assert(write(write_fd, &event, sizeof(event)) == static_cast<ssize_t>(sizeof(event)));
}

void
send_key(uint16_t code, int value) {
    input_event event{};
    event.type = EV_KEY;
    event.code = code;
    event.value = value;
    assert(write(write_fd, &event, sizeof(event)) == static_cast<ssize_t>(sizeof(event)));
}

void
expect(KeyInput& keys, Key key, bool pressed, uint64_t time_ms) {
    KeyEvent event;
    assert(keys.read(event) == Result::Event);
    assert(event.key == key && event.pressed == pressed && event.time_ms == time_ms);
}

KeyConfig
config(const char* spec) {
    KeyConfig result;
    assert(display::parse_key_config(spec, result));
    return result;
}

void
test_gpio(const char* spec, bool low) {
    expect_low = low;
    initial_bits = 0;
    KeyEvent event;
    {
        KeyInput keys;
        assert(keys.open(config(spec)) && keys.fd() == line_fd);
        assert(keys.read(event) == Result::Empty); // 队列空时不阻塞
        // 极性由内核换算，上升沿总是按下；两键交错时保持顺序，未知线忽略。
        send_edge(22, true, 12345999999ULL);
        send_edge(23, true, 12350000000ULL);
        send_edge(5, true, 12351000000ULL);
        send_edge(22, false, 12400000000ULL);
        send_edge(23, false, 12410000000ULL);
        expect(keys, Key::Power, true, 12345);
        expect(keys, Key::Function, true, 12350);
        expect(keys, Key::Power, false, 12400);
        expect(keys, Key::Function, false, 12410);
        assert(keys.read(event) == Result::Empty);
        assert(close(write_fd) == 0);
        errno = 0;
        assert(keys.read(event) == Result::Error && errno == EIO);
    }
    assert(!is_open(line_fd));
}

void
test_gpio_held_at_open() {
    expect_low = false;
    initial_bits = 3;
    KeyInput keys;
    assert(keys.open(config("gpio:GPIO1_C6,GPIO1_C7")));
    KeyEvent power, function, event;
    assert(keys.read(power) == Result::Event && power.key == Key::Power && power.pressed);
    assert(keys.read(function) == Result::Event && function.key == Key::Function && function.pressed);
    assert(power.time_ms > 0 && power.time_ms == function.time_ms);
    assert(keys.read(event) == Result::Empty);
    close(write_fd);
    initial_bits = 0;
}

void
test_gpio_failures() {
    expect_low = false;
    const KeyConfig gpio = config("gpio:GPIO1_C6,GPIO1_C7");
    {
        KeyInput keys;
        fail_request = EBUSY; // 引脚已被 gpio-keys 等占用
        assert(!keys.open(gpio) && errno == EBUSY && keys.fd() == -1);
        fail_request = 0;
    }
    {
        KeyInput keys;
        fail_values = true;
        assert(!keys.open(gpio) && errno == EIO && keys.fd() == -1 && !is_open(line_fd));
        fail_values = false;
        close(write_fd);
    }
    KeyInput keys;
    assert(!keys.open(config("gpio:GPIO3_C6,GPIO3_C7")) && errno == ENOENT);
}

void
test_evdev() {
    KeyEvent event;
    {
        KeyInput keys;
        assert(keys.open(config("evdev")) && keys.fd() == line_fd);
        send_key(KEY_VOLUMEUP, 1);
        send_key(KEY_VOLUMEDOWN, 1);
        send_key(KEY_VOLUMEDOWN, 0);
        send_key(KEY_VOLUMEUP, 0);
        expect(keys, Key::Power, true, 0);
        expect(keys, Key::Function, true, 0);
        expect(keys, Key::Function, false, 0);
        expect(keys, Key::Power, false, 0);
        assert(keys.read(event) == Result::Empty);
        close(write_fd);
    }
    assert(!is_open(line_fd));
    KeyInput missing;
    assert(!missing.open(config("/dev/input/event99")) && errno == ENOENT);
    KeyInput none;
    assert(none.open(config("none")) && none.fd() == -1 && none.read(event) == Result::Empty);
}
} // namespace

int
main() {
    test_gpio("gpio:GPIO1_C6,GPIO1_C7", false);
    test_gpio("gpio:GPIO1_C6,GPIO1_C7,high", false);
    test_gpio("gpio:1:22,1:23,low", true);
    test_gpio_held_at_open();
    test_gpio_failures();
    test_evdev();
    return 0;
}
