#define _POSIX_C_SOURCE 200809L

#include "App.h"
#include "DemoStatus.h"
#include "HostLog.h"
#include "Utils/lv_ext/LvglLog.h"
extern "C" {
#include "lv_display.h"
#include "lv_tick_posix.h"
#include "linux_button.h"
#include "linux_display.h"
}

#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <unistd.h>

static volatile sig_atomic_t stop;
static void on_signal(int) {
    stop = 1;
}

static bool number(const char* text, unsigned long max, unsigned long& value) {
    char* end;
    errno = 0;
    value = std::strtoul(text, &end, 10);
    return !errno && text[0] >= '0' && text[0] <= '9' && !*end && value && value <= max;
}

static std::uint64_t milliseconds() {
    timespec now{};
    if (clock_gettime(CLOCK_MONOTONIC, &now) < 0)
        return 0;
    return std::uint64_t(now.tv_sec) * 1000 + std::uint64_t(now.tv_nsec) / 1000000;
}

static void usage(const char* prog) {
    std::fprintf(
        stderr,
        "Usage: %s [--display-only [--page Pages/NAME]] [--dc PIN] [--rst PIN] SPI_DEVICE [GPIO_CHIP] "
        "VERIFIED_SPEED_HZ [EVDEV_DEVICE] [EVEN_CHUNK_BYTES]\n"
        "  PIN format: GPIO0_C5 | /dev/gpiochip0:21 | 0:21 (default: GPIO_CHIP with DC=21, RST=20)\n",
        prog);
}

int main(int argc, char** argv) {
    host_log_init();
    bool display_only = false;
    const char* page = nullptr;
    linux_gpio_pin dc_pin{}, reset_pin{};
    bool has_dc = false, has_rst = false;
    const char* pos[5]{};
    int npos = 0;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--display-only") == 0) {
            display_only = true;
        } else if (std::strcmp(argv[i], "--page") == 0) {
            if (++i >= argc) {
                usage(argv[0]);
                return EXIT_FAILURE;
            }
            page = argv[i];
        } else if (std::strcmp(argv[i], "--dc") == 0) {
            if (++i >= argc || linux_display_parse_pin(argv[i], &dc_pin) < 0) {
                usage(argv[0]);
                return EXIT_FAILURE;
            }
            has_dc = true;
        } else if (std::strcmp(argv[i], "--rst") == 0) {
            if (++i >= argc || linux_display_parse_pin(argv[i], &reset_pin) < 0) {
                usage(argv[0]);
                return EXIT_FAILURE;
            }
            has_rst = true;
        } else if (argv[i][0] == '-' || npos >= 5) {
            usage(argv[0]);
            return EXIT_FAILURE;
        } else {
            pos[npos++] = argv[i];
        }
    }
    if (page && !display_only) {
        usage(argv[0]);
        return EXIT_FAILURE;
    }
    const char* spi = nullptr;
    const char* gpiochip = nullptr;
    const char* event_device = "/dev/input/event0";
    unsigned long speed = 0, chunk = 4096;
    int speed_idx = -1;
    if (has_dc && has_rst && npos >= 2 && number(pos[1], UINT32_MAX, speed)) {
        spi = pos[0];
        speed_idx = 1;
    } else if (npos >= 3 && number(pos[2], UINT32_MAX, speed)) {
        spi = pos[0];
        gpiochip = pos[1];
        speed_idx = 2;
    } else {
        usage(argv[0]);
        return EXIT_FAILURE;
    }
    int extra = npos - (speed_idx + 1);
    if (display_only) {
        if (extra > 1 || (extra == 1 && !number(pos[speed_idx + 1], 32768, chunk))) {
            usage(argv[0]);
            return EXIT_FAILURE;
        }
    } else {
        if (extra > 2) {
            usage(argv[0]);
            return EXIT_FAILURE;
        }
        if (extra >= 1)
            event_device = pos[speed_idx + 1];
        if (extra == 2 && !number(pos[speed_idx + 2], 32768, chunk)) {
            usage(argv[0]);
            return EXIT_FAILURE;
        }
    }
    if (chunk < 4 || chunk % 2) {
        APP_LOG_E("Linux", "EVEN_CHUNK_BYTES must be an even value from 4 to 32768");
        return EXIT_FAILURE;
    }
    if (!has_dc) {
        if (!gpiochip || std::strlen(gpiochip) >= sizeof(dc_pin.chip)) {
            usage(argv[0]);
            return EXIT_FAILURE;
        }
        std::snprintf(dc_pin.chip, sizeof(dc_pin.chip), "%s", gpiochip);
        dc_pin.offset = LINUX_DISPLAY_DEFAULT_DC_OFFSET;
    }
    if (!has_rst) {
        if (!gpiochip || std::strlen(gpiochip) >= sizeof(reset_pin.chip)) {
            usage(argv[0]);
            return EXIT_FAILURE;
        }
        std::snprintf(reset_pin.chip, sizeof(reset_pin.chip), "%s", gpiochip);
        reset_pin.offset = LINUX_DISPLAY_DEFAULT_RESET_OFFSET;
    }
    struct sigaction action{};
    action.sa_handler = on_signal;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, nullptr) < 0 || sigaction(SIGTERM, &action, nullptr) < 0) {
        APP_LOG_E("Linux", "sigaction: %s", std::strerror(errno));
        return EXIT_FAILURE;
    }
    // 先打开 evdev，避免屏初始化后才发现输入设备不可用。
    int button_fd = display_only ? -1 : linux_button_open(event_device);
    if (!display_only && button_fd < 0) {
        APP_LOG_E("Linux", "%s: %s", event_device, std::strerror(errno));
        return EXIT_FAILURE;
    }
    linux_display io;
    Rm690a0 screen;
    if (linux_display_open_pins(&io, &screen, spi, &dc_pin, &reset_pin, speed, chunk) < 0) {
        APP_LOG_E("Linux", "display open: %s", std::strerror(errno));
        if (button_fd >= 0)
            close(button_fd);
        return EXIT_FAILURE;
    }
    APP_LOG_I("Linux", "display io opened: spi=%s dc=%s:%u rst=%s:%u speed=%lu chunk=%lu", spi, dc_pin.chip,
              dc_pin.offset, reset_pin.chip, reset_pin.offset, speed, chunk);
    int result = EXIT_FAILURE;
    if (rm_init(&screen) < 0) {
        APP_LOG_E("Linux", "RM690A0 init: %s", std::strerror(errno));
    } else if (!stop) {
        lv_init();
        app_lvgl_log_init();
        APP_LOG_I("Linux", "display and LVGL initialized");
        lv_tick_set_cb(lv_tick_posix_ms);
        panel_display port{};
        if (lv_display_register(&port, &screen) < 0) {
            APP_LOG_E("Linux", "LVGL display: %s", std::strerror(errno));
        } else {
            {
                DemoStatus::configure(lv_tick_get);
                App app;
                if (!app.init()) {
                    APP_LOG_E("Linux", "App init failed");
                } else {
                    if (page) {
                        lv_delay_ms(50);
                        lv_timer_handler();
                    }
                    if (page && !app.show_page(page)) {
                        APP_LOG_E("Linux", "Unknown or unavailable page: %s", page);
                    } else {
                        std::uint64_t last = milliseconds();
                        while (!stop && !port.error) {
                            std::uint64_t now = milliseconds();
                            if (!now || now < last) {
                                APP_LOG_E("Linux", "monotonic clock failed");
                                break;
                            }
                            last = now;
                            if (button_fd >= 0) {
                                // Drain every queued event: one key transition is several evdev records, and a
                                // slow frame must not delay or merge clicks. Each transition keeps its own stamp.
                                bool read_failed = false;
                                for (;;) {
                                    unsigned long long event_ms = 0;
                                    const int event_action = linux_button_read_timed(button_fd, &event_ms);
                                    if (event_action < 0) {
                                        read_failed = true;
                                        break;
                                    }
                                    if (event_action == LINUX_BUTTON_NONE)
                                        break; // Queue empty; the reader already skipped EV_SYN and other keys.
                                    const bool pressed =
                                        event_action == LINUX_POWER_PRESS || event_action == LINUX_FUNCTION_PRESS;
                                    const auto key =
                                        event_action == LINUX_POWER_PRESS || event_action == LINUX_POWER_RELEASE
                                            ? App::Key::Power
                                            : App::Key::Function;
                                    app.on_key_at(key, pressed, event_ms);
                                }
                                if (read_failed) {
                                    app.cancel_input();
                                    APP_LOG_E("Linux", "evdev read: %s", std::strerror(errno));
                                    break;
                                }
                                app.poll_keys(now);
                            }
                            app.update();
                            lv_timer_handler();
                            timespec wait{0, 5000000};
                            if (nanosleep(&wait, nullptr) < 0 && errno != EINTR) {
                                APP_LOG_E("Linux", "nanosleep: %s", std::strerror(errno));
                                break;
                            }
                        }
                        if (stop && !port.error)
                            result = EXIT_SUCCESS;
                    }
                }
            }
            if (port.error) {
                errno = port.error;
                APP_LOG_E("Linux", "display flush: %s", std::strerror(errno));
            }
            lv_display_delete(port.display);
        }
    }
    if (linux_display_close(&io) < 0) {
        APP_LOG_E("Linux", "display close: %s", std::strerror(errno));
        result = EXIT_FAILURE;
    }
    if (button_fd >= 0 && close(button_fd) < 0) {
        APP_LOG_E("Linux", "button close: %s", std::strerror(errno));
        result = EXIT_FAILURE;
    }
    return result;
}
