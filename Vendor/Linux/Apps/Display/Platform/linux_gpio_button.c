#define _POSIX_C_SOURCE 200809L
#include "linux_gpio_button.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

enum { POWER_BIT = 1u << 0, FUNCTION_BIT = 1u << 1 };

void linux_gpio_button_close(struct linux_gpio_button* button) {
    if (button->fd >= 0)
        close(button->fd);
    button->fd = -1;
}

int linux_gpio_button_open(struct linux_gpio_button* button, const struct linux_gpio_pin* power,
                           const struct linux_gpio_pin* function, int active_low) {
    *button = (struct linux_gpio_button){
        .fd = -1, .has_power = power != NULL, .power_offset = power ? power->offset : 0,
        .function_offset = function->offset};
    if (power && (strcmp(power->chip, function->chip) != 0 || power->offset == function->offset)) {
        errno = EINVAL;
        return -1;
    }
    /* Taken before the request, so no queued edge can be older than the reported initial state. */
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) < 0)
        return -1;
    button->opened_ms = (unsigned long long)now.tv_sec * 1000ULL + (unsigned long long)now.tv_nsec / 1000000ULL;

    const int chip = open(function->chip, O_RDONLY | O_CLOEXEC);
    if (chip < 0)
        return -1;
    struct gpio_v2_line_request request = {.offsets = {function->offset}, .num_lines = 1};
    if (power) {
        request.offsets[0] = power->offset;
        request.offsets[1] = function->offset;
        request.num_lines = 2;
    }
    /* With ACTIVE_LOW the kernel reports logical edges and values: rising always means pressed. */
    request.config.flags = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_EDGE_RISING | GPIO_V2_LINE_FLAG_EDGE_FALLING
                           | (active_low ? GPIO_V2_LINE_FLAG_ACTIVE_LOW : 0);
    snprintf(request.consumer, sizeof(request.consumer), "panel-keys");
    const int rc = ioctl(chip, GPIO_V2_GET_LINE_IOCTL, &request);
    int error = errno;
    close(chip);
    if (rc < 0) {
        errno = error;
        return -1;
    }
    button->fd = request.fd;
    struct gpio_v2_line_values values = {.mask = power ? POWER_BIT | FUNCTION_BIT : 1u};
    const int flags = fcntl(button->fd, F_GETFL);
    if (flags < 0 || fcntl(button->fd, F_SETFL, flags | O_NONBLOCK) < 0
        || ioctl(button->fd, GPIO_V2_LINE_GET_VALUES_IOCTL, &values) < 0) {
        error = errno;
        linux_gpio_button_close(button);
        errno = error;
        return -1;
    }
    button->held_at_open = (unsigned)(values.bits & values.mask);
    if (!power && button->held_at_open)
        button->held_at_open = FUNCTION_BIT;
    return 0;
}

int linux_gpio_button_read_timed(struct linux_gpio_button* button, unsigned long long* time_ms) {
    if (button->held_at_open) {
        const int power = (button->held_at_open & POWER_BIT) != 0;
        button->held_at_open &= ~(unsigned)(power ? POWER_BIT : FUNCTION_BIT);
        if (time_ms)
            *time_ms = button->opened_ms;
        return power ? LINUX_POWER_PRESS : LINUX_FUNCTION_PRESS;
    }
    for (;;) {
        struct gpio_v2_line_event event;
        const ssize_t size = read(button->fd, &event, sizeof(event));
        if (size < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
                return LINUX_BUTTON_NONE;
            return -1;
        }
        if (size != (ssize_t)sizeof(event)) {
            errno = EIO;
            return -1;
        }
        const int power = button->has_power && event.offset == button->power_offset;
        if (!power && event.offset != button->function_offset)
            continue;
        const int pressed = event.id == GPIO_V2_LINE_EVENT_RISING_EDGE;
        if (time_ms)
            *time_ms = event.timestamp_ns / 1000000ULL;
        if (power)
            return pressed ? LINUX_POWER_PRESS : LINUX_POWER_RELEASE;
        return pressed ? LINUX_FUNCTION_PRESS : LINUX_FUNCTION_RELEASE;
    }
}
