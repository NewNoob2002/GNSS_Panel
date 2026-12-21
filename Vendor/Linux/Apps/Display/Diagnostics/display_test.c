#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "linux_display.h"
#include "lv_display.h"
#include "lv_tick_posix.h"

static volatile sig_atomic_t stop;
static void on_signal(int signal_number) {
    (void)signal_number;
    stop = 1;
}

static int number(const char* text, unsigned long max, unsigned long* value) {
    char* end;
    errno = 0;
    *value = strtoul(text, &end, 10);
    return !errno && text[0] >= '0' && text[0] <= '9' && !*end && *value && *value <= max;
}

static uint64_t milliseconds(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) < 0)
        return 0;
    return (uint64_t)now.tv_sec * 1000 + (uint64_t)now.tv_nsec / 1000000;
}

static void usage(const char* prog) {
    fprintf(stderr,
            "Usage: %s [--dc PIN] [--rst PIN] SPI_DEVICE [GPIO_CHIP] VERIFIED_SPEED_HZ [EVEN_CHUNK_BYTES=4096]\n"
            "  PIN format: GPIO0_C5 | /dev/gpiochip0:21 | 0:21 (default: GPIO_CHIP with DC=21, RST=20)\n"
            "Requires exclusive SPI0 bus use; verify wiring, voltage and GPIO bank first.\n",
            prog);
}

int main(int argc, char** argv) {
    struct linux_gpio_pin dc_pin = {0}, reset_pin = {0};
    int has_dc = 0, has_rst = 0;
    const char* pos[4];
    int npos = 0;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--dc") == 0) {
            if (++i >= argc || linux_display_parse_pin(argv[i], &dc_pin) < 0) {
                usage(argv[0]);
                return EXIT_FAILURE;
            }
            has_dc = 1;
        } else if (strcmp(argv[i], "--rst") == 0) {
            if (++i >= argc || linux_display_parse_pin(argv[i], &reset_pin) < 0) {
                usage(argv[0]);
                return EXIT_FAILURE;
            }
            has_rst = 1;
        } else if (argv[i][0] == '-' || npos >= 4) {
            usage(argv[0]);
            return EXIT_FAILURE;
        } else {
            pos[npos++] = argv[i];
        }
    }
    const char* spi = NULL;
    const char* gpiochip = NULL;
    unsigned long speed = 0, chunk = 4096;
    if (has_dc && has_rst && (npos == 2 || npos == 3) && number(pos[1], UINT32_MAX, &speed)) {
        spi = pos[0];
        if (npos == 3 && !number(pos[2], 32768, &chunk)) {
            usage(argv[0]);
            return EXIT_FAILURE;
        }
    } else if ((npos == 3 || npos == 4) && number(pos[2], UINT32_MAX, &speed)) {
        spi = pos[0];
        gpiochip = pos[1];
        if (npos == 4 && !number(pos[3], 32768, &chunk)) {
            usage(argv[0]);
            return EXIT_FAILURE;
        }
    } else {
        usage(argv[0]);
        return EXIT_FAILURE;
    }
    if (chunk < 4 || chunk % 2) {
        usage(argv[0]);
        return EXIT_FAILURE;
    }
    if (!has_dc) {
        if (!gpiochip || strlen(gpiochip) >= sizeof(dc_pin.chip)) {
            usage(argv[0]);
            return EXIT_FAILURE;
        }
        snprintf(dc_pin.chip, sizeof(dc_pin.chip), "%s", gpiochip);
        dc_pin.offset = LINUX_DISPLAY_DEFAULT_DC_OFFSET;
    }
    if (!has_rst) {
        if (!gpiochip || strlen(gpiochip) >= sizeof(reset_pin.chip)) {
            usage(argv[0]);
            return EXIT_FAILURE;
        }
        snprintf(reset_pin.chip, sizeof(reset_pin.chip), "%s", gpiochip);
        reset_pin.offset = LINUX_DISPLAY_DEFAULT_RESET_OFFSET;
    }
    struct sigaction action = {.sa_handler = on_signal};
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, NULL) < 0 || sigaction(SIGTERM, &action, NULL) < 0) {
        perror("sigaction");
        return EXIT_FAILURE;
    }
    struct linux_display io;
    struct Rm690a0 screen;
    if (linux_display_open_pins(&io, &screen, spi, &dc_pin, &reset_pin, (uint32_t)speed, chunk) < 0) {
        perror("display open");
        return EXIT_FAILURE;
    }
    int result = EXIT_FAILURE;
    static struct panel_display port;
    if (rm_init(&screen) < 0) {
        perror("RM690A0 init");
        goto done;
    }
    if (stop) {
        goto done;
    }
    lv_init();
    lv_tick_set_cb(lv_tick_posix_ms);
    if (lv_display_register(&port, &screen) < 0) {
        perror("LVGL display");
        goto done;
    }
    lv_display_pattern();
    uint64_t last = milliseconds();
    while (!stop && !port.error) {
        uint64_t now = milliseconds();
        if (!now || now < last) {
            fprintf(stderr, "monotonic clock failed\n");
            port.error = EIO;
            break;
        }
        last = now;
        lv_timer_handler();
        struct timespec wait = {.tv_nsec = 5000000};
        nanosleep(&wait, NULL);
    }
    if (port.error) {
        errno = port.error;
        perror("display flush");
    } else {
        result = EXIT_SUCCESS;
    }
    lv_display_delete(port.display);
done:
    if (linux_display_close(&io) < 0) {
        perror("display close");
        result = EXIT_FAILURE;
    }
    return result;
}
