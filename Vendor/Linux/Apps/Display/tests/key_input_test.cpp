// 以管道和临时文件模拟按键，检查 GPIO 申请参数、初始电平、事件映射与失败清理。
#include <cassert>
#include <cerrno>
#include <chrono>
#include <cstdarg>
#include <cstdlib>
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
bool expect_function_only = false;
const char* sysfs_value_path = nullptr;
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
    if (std::strncmp(path, "/sys/class/gpio/", sizeof("/sys/class/gpio/") - 1) == 0) {
        assert(std::strcmp(path, "/sys/class/gpio/gpio54/value") == 0);
        assert(flags == (O_RDONLY | O_CLOEXEC));
        if (sysfs_value_path) {
            return __real_open(sysfs_value_path, flags);
        }
        errno = ENOENT;
        return -1;
    }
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
        if (expect_function_only) {
            assert(request->num_lines == 1 && request->offsets[0] == 23);
        } else {
            assert(request->num_lines == 2 && request->offsets[0] == 22 && request->offsets[1] == 23);
        }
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
        auto* values = static_cast<gpio_v2_line_values*>(data);
        assert(values->mask == (expect_function_only ? 1u : 3u));
        values->bits = initial_bits;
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

uint64_t
monotonic_ms() {
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

uint64_t
expect_power_sample(KeyInput& keys, bool pressed, uint64_t earliest) {
    KeyEvent event;
    assert(keys.read(event) == Result::Event && event.key == Key::Power && event.pressed == pressed);
    assert(event.time_ms >= earliest && event.time_ms <= monotonic_ms());
    return event.time_ms;
}

void
test_sysfs(bool low) {
    expect_low = low;
    expect_function_only = true;
    const KeyConfig mixed = config(low ? "sysfs:54,1:23,low" : "sysfs:54,GPIO1_C7");
    {
        KeyInput keys;
        assert(!keys.open(mixed) && errno == ENOENT && keys.fd() == -1);
        assert(std::strcmp(keys.open_error(), "业务尚未导出该 GPIO") == 0);
    }

    char path[] = "/tmp/display-key-value-XXXXXX";
    const int value = mkstemp(path);
    assert(value >= 0);
    sysfs_value_path = path;
    const char* released = low ? "1\n" : "0\n";
    const char* pressed = low ? "0\n" : "1\n";
    // 高有效覆盖启动时松开，低有效覆盖两个键在启动时均已按住。
    assert(pwrite(value, low ? pressed : released, 2, 0) == 2);
    initial_bits = low ? 1 : 0;
    {
        const uint64_t before_open = monotonic_ms();
        KeyInput keys;
        assert(keys.open(mixed) && keys.fd() == line_fd);
        KeyEvent event;
        if (low) {
            const uint64_t power_time = expect_power_sample(keys, true, before_open);
            assert(keys.read(event) == Result::Event && event.key == Key::Function && event.pressed);
            assert(event.time_ms >= power_time && event.time_ms <= monotonic_ms());
        }
        assert(keys.read(event) == Result::Empty);

        if (!low) {
            assert(pwrite(value, pressed, 2, 0) == 2);
            expect_power_sample(keys, true, before_open);
            assert(keys.read(event) == Result::Empty);
        }
        const uint64_t release_time = monotonic_ms();
        assert(pwrite(value, released, 2, 0) == 2);
        send_edge(23, !low, release_time * 1000000ULL);
        expect(keys, Key::Function, !low, release_time);
        expect_power_sample(keys, false, release_time);
        assert(keys.read(event) == Result::Empty);

        char contents[2];
        assert(pread(value, contents, sizeof(contents), 0) == 2);
        assert(std::memcmp(contents, released, sizeof(contents)) == 0);
        // 清空文件模拟运行中失去 value，普通文件 unlink 后原 fd 仍可读。
        assert(ftruncate(value, 0) == 0);
        assert(keys.read(event) == Result::Error && errno == EIO);
        assert(close(write_fd) == 0);
    }
    assert(!is_open(line_fd));
    assert(close(value) == 0 && unlink(path) == 0);
    sysfs_value_path = nullptr;
    initial_bits = 0;
    expect_function_only = false;
    expect_low = false;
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
    test_sysfs(false);
    test_sysfs(true);
    test_evdev();
    return 0;
}
