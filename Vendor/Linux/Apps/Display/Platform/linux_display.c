#define _POSIX_C_SOURCE 200809L
#include "linux_display.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <linux/spi/spidev.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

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
