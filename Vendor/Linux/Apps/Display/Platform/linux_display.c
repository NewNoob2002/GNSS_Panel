#define _POSIX_C_SOURCE 200809L
#include "linux_display.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <linux/spi/spidev.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

static int parse_uint(const char* text, size_t len, unsigned long max, unsigned long* out) {
    if (!text || !len || len >= 16)
        return -1;
    char buf[16];
    for (size_t i = 0; i < len; ++i) {
        if (!isdigit((unsigned char)text[i]))
            return -1;
        buf[i] = text[i];
    }
    buf[len] = '\0';
    errno = 0;
    char* end = NULL;
    unsigned long val = strtoul(buf, &end, 10);
    if (errno || !end || *end || val > max)
        return -1;
    *out = val;
    return 0;
}

int linux_display_parse_pin(const char* spec, struct linux_gpio_pin* pin) {
    if (!spec || !spec[0] || !pin) {
        errno = EINVAL;
        return -1;
    }
    memset(pin, 0, sizeof(*pin));
    /* Format 1: <chip>:<offset> or <bank>:<offset> */
    const char* colon = strrchr(spec, ':');
    if (colon) {
        if (colon == spec || colon[1] == '\0') {
            errno = EINVAL;
            return -1;
        }
        unsigned long offset = 0;
        if (parse_uint(colon + 1, strlen(colon + 1), 255, &offset) < 0) {
            errno = EINVAL;
            return -1;
        }
        size_t plen = (size_t)(colon - spec);
        unsigned long bank = 0;
        if (parse_uint(spec, plen, 99, &bank) == 0) {
            snprintf(pin->chip, sizeof(pin->chip), "/dev/gpiochip%lu", bank);
        } else {
            if (plen >= sizeof(pin->chip)) {
                errno = EINVAL;
                return -1;
            }
            memcpy(pin->chip, spec, plen);
            pin->chip[plen] = '\0';
        }
        pin->offset = (uint32_t)offset;
        return 0;
    }
    /* Format 2: GPIO<bank>_<A-D><0-7>, e.g. GPIO0_C5 / gpio1_c6 */
    if ((spec[0] == 'G' || spec[0] == 'g') && (spec[1] == 'P' || spec[1] == 'p')
        && (spec[2] == 'I' || spec[2] == 'i') && (spec[3] == 'O' || spec[3] == 'o')) {
        const char* underscore = strchr(spec + 4, '_');
        unsigned long bank = 0;
        if (!underscore || parse_uint(spec + 4, (size_t)(underscore - (spec + 4)), 99, &bank) < 0) {
            errno = EINVAL;
            return -1;
        }
        const char* p = underscore + 1;
        char group = (char)toupper((unsigned char)p[0]);
        if (group < 'A' || group > 'D' || p[1] < '0' || p[1] > '7' || p[2] != '\0') {
            errno = EINVAL;
            return -1;
        }
        snprintf(pin->chip, sizeof(pin->chip), "/dev/gpiochip%lu", bank);
        pin->offset = (uint32_t)((group - 'A') * 8 + (p[1] - '0'));
        return 0;
    }
    errno = EINVAL;
    return -1;
}

static int transfer(void* context, const uint8_t* data, size_t size, int keep) {
    struct linux_display* io = context;
    struct spi_ioc_transfer t = {.tx_buf = (uintptr_t)data,
                                 .len = (uint32_t)size,
                                 .speed_hz = io->speed,
                                 .bits_per_word = 8,
                                 .cs_change = !!keep};
    int n = ioctl(io->spi_fd, SPI_IOC_MESSAGE(1), &t);
    if (n < 0)
        return -1; /* Do not retry ambiguous/partially completed writes. */
    if ((size_t)n != size) {
        errno = EIO;
        return -1;
    }
    return 0;
}

static int gpio_set_line(int fd, int value) {
    struct gpiohandle_data values = {.values = {(uint8_t)!!value}};
    return ioctl(fd, GPIOHANDLE_SET_LINE_VALUES_IOCTL, &values);
}

static int dc(void* context, int value) {
    struct linux_display* io = context;
    return gpio_set_line(io->dc_fd, value);
}

static int reset(void* context, int value) {
    struct linux_display* io = context;
    return gpio_set_line(io->reset_fd, value);
}

static int sleep_ms(void* context, unsigned ms) {
    (void)context;
    struct timespec delay = {.tv_sec = ms / 1000, .tv_nsec = (long)(ms % 1000) * 1000000};
    while (nanosleep(&delay, &delay) < 0)
        if (errno != EINTR)
            return -1;
    return 0;
}

static int request_output_line(const char* chip_path, uint32_t offset, const char* label) {
    int chip = open(chip_path, O_RDONLY | O_CLOEXEC);
    if (chip < 0)
        return -1;
    struct gpiohandle_request request = {.lineoffsets = {offset},
                                         .flags = GPIOHANDLE_REQUEST_OUTPUT,
                                         .default_values = {1},
                                         .lines = 1};
    snprintf(request.consumer_label, sizeof(request.consumer_label), "%s", label);
    int rc = ioctl(chip, GPIO_GET_LINEHANDLE_IOCTL, &request);
    int error = errno;
    close(chip);
    errno = error;
    if (rc < 0)
        return -1;
    return request.fd;
}

int linux_display_close(struct linux_display* io) {
    int error = 0;
    if (io->spi_fd >= 0) {
        if (transfer(io, NULL, 0, 0) < 0)
            error = errno;
        if (close(io->spi_fd) < 0 && !error)
            error = errno;
        io->spi_fd = -1;
    }
    if (io->dc_fd >= 0) {
        if (close(io->dc_fd) < 0 && !error)
            error = errno;
        io->dc_fd = -1;
    }
    if (io->reset_fd >= 0) {
        if (close(io->reset_fd) < 0 && !error)
            error = errno;
        io->reset_fd = -1;
    }
    if (error) {
        errno = error;
        return -1;
    }
    return 0;
}

int linux_display_open_pins(struct linux_display* io, struct Rm690a0* screen, const char* spi,
                            const struct linux_gpio_pin* dc_pin, const struct linux_gpio_pin* reset_pin,
                            uint32_t speed, size_t chunk) {
    *io = (struct linux_display){.spi_fd = -1, .dc_fd = -1, .reset_fd = -1, .speed = speed};
    *screen = (struct Rm690a0){0};
    if (!spi || !spi[0] || !dc_pin || !reset_pin || !dc_pin->chip[0] || !reset_pin->chip[0] || !speed || chunk < 4
        || chunk > 32768 || chunk % 2
        || (strcmp(dc_pin->chip, reset_pin->chip) == 0 && dc_pin->offset == reset_pin->offset)) {
        errno = EINVAL;
        return -1;
    }
    io->spi_fd = open(spi, O_RDWR | O_CLOEXEC);
    if (io->spi_fd < 0)
        return -1;
    /* Advisory lock prevents another instance; it cannot reserve other bus devices. */
    if (flock(io->spi_fd, LOCK_EX | LOCK_NB) < 0) {
        int error = errno;
        close(io->spi_fd);
        io->spi_fd = -1;
        errno = error;
        return -1;
    }
    uint32_t mode = SPI_MODE_3;
    uint8_t bits = 8;
    if (ioctl(io->spi_fd, SPI_IOC_WR_MODE32, &mode) < 0 || ioctl(io->spi_fd, SPI_IOC_WR_BITS_PER_WORD, &bits) < 0
        || ioctl(io->spi_fd, SPI_IOC_WR_MAX_SPEED_HZ, &speed) < 0)
        goto fail;
    io->dc_fd = request_output_line(dc_pin->chip, dc_pin->offset, "rm690a0-dc");
    if (io->dc_fd < 0)
        goto fail;
    io->reset_fd = request_output_line(reset_pin->chip, reset_pin->offset, "rm690a0-rst");
    if (io->reset_fd < 0)
        goto fail;
    screen->io = (struct RmIo){io, dc, reset, sleep_ms, transfer, chunk};
    return 0;
fail: {
    int error = errno;
    linux_display_close(io);
    errno = error;
    return -1;
}
}

int linux_display_open(struct linux_display* io, struct Rm690a0* screen, const char* spi, const char* gpiochip,
                       uint32_t speed, size_t chunk) {
    if (!gpiochip || !gpiochip[0] || strlen(gpiochip) >= sizeof(((struct linux_gpio_pin*)0)->chip)) {
        errno = EINVAL;
        return -1;
    }
    struct linux_gpio_pin dc_pin = {.offset = LINUX_DISPLAY_DEFAULT_DC_OFFSET};
    struct linux_gpio_pin reset_pin = {.offset = LINUX_DISPLAY_DEFAULT_RESET_OFFSET};
    snprintf(dc_pin.chip, sizeof(dc_pin.chip), "%s", gpiochip);
    snprintf(reset_pin.chip, sizeof(reset_pin.chip), "%s", gpiochip);
    return linux_display_open_pins(io, screen, spi, &dc_pin, &reset_pin, speed, chunk);
}
