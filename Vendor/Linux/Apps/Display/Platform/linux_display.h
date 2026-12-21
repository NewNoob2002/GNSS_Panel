#ifndef LINUX_DISPLAY_H
#define LINUX_DISPLAY_H

#include "rm690a0.h"

#define LINUX_DISPLAY_DEFAULT_DC_OFFSET 21U
#define LINUX_DISPLAY_DEFAULT_RESET_OFFSET 20U

struct linux_gpio_pin {
    char chip[64];
    uint32_t offset;
};

struct linux_display {
    int spi_fd, dc_fd, reset_fd;
    uint32_t speed;
};

/* Parse pin spec: "GPIO0_C5" (case-insensitive), "/dev/gpiochip0:21", or "0:21". */
int linux_display_parse_pin(const char* spec, struct linux_gpio_pin* pin);

/* Open SPI display with independent DC and RESET GPIO pins (same or different banks). */
int linux_display_open_pins(struct linux_display* io, struct Rm690a0* screen, const char* spi,
                            const struct linux_gpio_pin* dc_pin, const struct linux_gpio_pin* reset_pin,
                            uint32_t speed, size_t chunk);

/* Convenience wrapper using a single GPIO chip with default offsets DC=21 (GPIO0_C5), RESET=20 (GPIO0_C4). */
int linux_display_open(struct linux_display* io, struct Rm690a0* screen, const char* spi, const char* gpiochip,
                       uint32_t speed, size_t chunk);
int linux_display_close(struct linux_display* io);

#endif
