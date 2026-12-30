// 面板线程的启停、失败隔离与多线程读写；屏幕与 SPI 用 --wrap 替身，不需要硬件。
#include <atomic>
#include <cassert>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <getopt.h>
#include <pthread.h>
#include <string>
#include <thread>
#include <vector>

#include "Log.h"
#include "PanelStore.h"
#include "linux_display.h"
#include "panel_link.h"

namespace {

std::atomic<int> g_writes{0}, g_opens{0}, g_closes{0}, g_open_errno{0}, g_write_errno{0};
std::atomic<bool> g_fatal{false}, g_signals_blocked{false}, g_demo_seen{false};
std::atomic<int> g_logs{0};
std::atomic<int> g_getopt_calls{0};
std::atomic<bool> g_sysfs_missing_seen{false};

template <class Predicate>
bool
wait_for(Predicate predicate) {
    for (int i = 0; i < 1000; ++i) {
        if (predicate()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

void
on_log(int, const char*, const char* message) {
    ++g_logs;
    sigset_t mask;
    pthread_sigmask(SIG_SETMASK, nullptr, &mask);
    g_signals_blocked =
        sigismember(&mask, SIGINT) == 1 && sigismember(&mask, SIGTERM) == 1 && sigismember(&mask, SIGCHLD) == 1;
    if (std::strstr(message, "DEMO")) {
        g_demo_seen = true;
    }
    if (std::strstr(message, "业务尚未导出该 GPIO")) {
        g_sysfs_missing_seen = true;
    }
    if (g_fatal && std::strstr(message, "on=1")) { // 在面板线程中模拟页面的致命错误
        app_fatal("Test", "injected");
    }
}

const panel_config_t kConfig{nullptr, "none", on_log};

void
set_phase(panel_power_phase_t phase) {
    const panel_power_t power{static_cast<uint8_t>(phase), 0};
    panel_set_power(&power);
}

void
test_start_errors() {
    const panel_config_t unknown{"no-such-board", nullptr, on_log};
    optind = 7;
    errno = 0;
    assert(panel_start(&unknown) == -1 && errno == EINVAL && optind == 7);
    const panel_config_t sysfs{nullptr, "sysfs:54,GPIO1_C7", on_log};
    const int opens = g_opens;
    errno = 0;
    assert(panel_start(&sysfs) == -1 && errno == ENOENT);
    assert(g_sysfs_missing_seen && !panel_running() && g_opens == opens);
    g_open_errno = ENOENT;
    errno = 0;
    assert(panel_start(&kConfig) == -1 && errno == ENOENT);
    assert(!panel_running());
    g_open_errno = 0;
    assert(panel_stop() == 0); // 未运行时停止无副作用
}

void
test_start_stop() {
    for (int i = 0; i < 2; ++i) { // 停止后可以再次启动
        const int closes = g_closes, writes = g_writes;
        assert(panel_start(&kConfig) == 0 && panel_running());
        errno = 0;
        assert(panel_start(&kConfig) == -1 && errno == EBUSY);
        assert(wait_for([writes] { return g_writes > writes; }));
        assert(panel_stop() == 0 && !panel_running());
        assert(g_closes == closes + 1);
    }
    assert(g_logs > 0 && g_signals_blocked && !g_demo_seen);
}

/** 屏幕出错只结束面板线程；panel_stop() 回收后可以重启。 */
void
test_device_error() {
    assert(panel_start(&kConfig) == 0);
    g_write_errno = EIO;
    const panel_battery_t battery{true, false, 50, 0, 7.4f, false, 0, false, 0};
    panel_set_battery(&battery);
    assert(wait_for([] { return !panel_running(); }));
    g_write_errno = 0;
    assert(panel_stop() == 0);
    assert(panel_start(&kConfig) == 0 && panel_stop() == 0);
}

/** 多个业务线程各写一域，面板线程同时读取：快照内不得出现写了一半的域。 */
void
test_concurrent_access() {
    assert(panel_start(&kConfig) == 0);
    std::atomic<bool> stop{false};
    std::vector<std::thread> threads;
    threads.emplace_back([&stop] {
        panel_gnss_t gnss{};
        gnss.valid = true;
        gnss.fix = 4;
        for (int i = 0; !stop; i = (i + 1) % 90) {
            gnss.latitude = gnss.longitude = gnss.altitude = i;
            panel_set_gnss(&gnss);
        }
    });
    threads.emplace_back([&stop] {
        panel_ntrip_t ntrip{};
        for (unsigned i = 0; !stop; ++i) {
            std::memset(ntrip.client_mountpoint, 'A' + static_cast<int>(i % 26), sizeof(ntrip.client_mountpoint) - 1);
            panel_set_ntrip(&ntrip);
        }
    });
    threads.emplace_back([&stop] { // 业务取请求并回复
        uint32_t handled = 0;
        while (!stop) {
            panel_request_t request;
            panel_get_request(&request);
            if (request.seq[PANEL_REQ_WIFI] != handled) {
                handled = request.seq[PANEL_REQ_WIFI];
                assert(request.wifi_on == handled % 2);
                panel_ack(PANEL_REQ_WIFI, handled, 0);
            }
        }
    });
    panel_info_t info;
    for (uint32_t i = 1; i <= 20000; ++i) {
        (void)panel::store::snapshot(info);
        assert(info.gnss.latitude == info.gnss.longitude && info.gnss.latitude == info.gnss.altitude);
        for (size_t k = 1; k + 1 < sizeof(info.ntrip.client_mountpoint); ++k) {
            assert(info.ntrip.client_mountpoint[k] == info.ntrip.client_mountpoint[0]);
        }
        panel::store::request_wifi(i % 2 != 0);
    }
    assert(wait_for([] {
        panel_info_t last;
        (void)panel::store::snapshot(last);
        return last.ack[PANEL_REQ_WIFI].seq == last.request.seq[PANEL_REQ_WIFI];
    }));
    stop = true;
    for (std::thread& thread : threads) {
        thread.join();
    }
    assert(panel_running() && panel_stop() == 0);
}

/** 业务可能正在解析自己的命令行：面板启停不得调用 getopt，也不得改动它的全局状态。 */
void
test_getopt_isolation() {
    char program[] = "business", alpha[] = "--alpha", one[] = "one", beta[] = "--beta";
    char* argv[] = {program, alpha, one, beta, nullptr};
    const struct option long_options[] = {{"alpha", required_argument, nullptr, 'a'},
                                          {"beta", no_argument, nullptr, 'b'},
                                          {nullptr, 0, nullptr, 0}};
    optind = 1;
    opterr = 0;
    assert(getopt_long(4, argv, "ab", long_options, nullptr) == 'a'); // 业务解析到一半
    const int saved_optind = optind, saved_opterr = opterr;
    char* const saved_optarg = optarg;
    const int calls = g_getopt_calls;
    assert(panel_start(&kConfig) == 0);
    assert(panel_stop() == 0);
    assert(g_getopt_calls == calls);
    assert(optind == saved_optind && opterr == saved_opterr && optarg == saved_optarg);
    assert(getopt_long(4, argv, "ab", long_options, nullptr) == 'b'); // 业务继续解析，结果不变
    assert(getopt_long(4, argv, "ab", long_options, nullptr) == -1);
    optind = 1;
    opterr = 1;
}

/** 致命错误停住面板线程，进程与接口仍可用；停止超时返回错误。放在最后：之后不能再启动。 */
void
test_fatal() {
    set_phase(PANEL_POWER_OFF);
    assert(panel_start(&kConfig) == 0);
    g_fatal = true;
    set_phase(PANEL_POWER_ON);
    assert(wait_for([] { return !panel_running(); }));
    set_phase(PANEL_POWER_OFF); // 停住的线程不持有存储锁
    panel_request_t request;
    panel_get_request(&request);
    errno = 0;
    assert(panel_stop() == -1 && errno == ETIMEDOUT);
    errno = 0;
    assert(panel_start(&kConfig) == -1 && errno == EBUSY);
}

} // namespace

extern "C" {

int __real_getopt_long(int argc, char** argv, const char* short_options, const struct option* long_options,
                       int* long_index);

int
__wrap_getopt_long(int argc, char** argv, const char* short_options, const struct option* long_options,
                   int* long_index) {
    ++g_getopt_calls;
    return __real_getopt_long(argc, argv, short_options, long_options, long_index);
}

int
__wrap_open(const char* path, int flags, ...) {
    assert(std::strcmp(path, "/sys/class/gpio/gpio54/value") == 0);
    assert(flags == (O_RDONLY | O_CLOEXEC));
    errno = ENOENT;
    return -1;
}

int __wrap_open64(const char*, int, ...) __attribute__((alias("__wrap_open")));

int
__wrap_linux_display_open_pins(struct linux_display* io, struct Rm690a0*, const char*, const struct linux_gpio_pin*,
                               const struct linux_gpio_pin*, uint32_t, size_t) {
    if (g_open_errno) {
        errno = g_open_errno;
        return -1;
    }
    ++g_opens;
    io->spi_fd = 10;
    return 0;
}

int
__wrap_linux_display_close(struct linux_display* io) {
    if (io->spi_fd >= 0) {
        io->spi_fd = -1;
        ++g_closes;
    }
    return 0;
}

int
__wrap_rm_init(struct Rm690a0* screen) {
    screen->ready = 1;
    return 0;
}

int
__wrap_rm_write(struct Rm690a0*, int, int, int, int, const void*, size_t) {
    if (g_write_errno) {
        errno = g_write_errno;
        return -1;
    }
    ++g_writes;
    return 0;
}

int
__wrap_rm_set_brightness(struct Rm690a0*, uint8_t) {
    return 0;
}

} // extern "C"

int
main() {
    test_start_errors();
    test_start_stop();
    test_getopt_isolation();
    test_device_error();
    test_concurrent_access();
    test_fatal();
    std::puts("panel_thread: OK");
    return 0;
}
